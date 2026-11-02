#include <vitamips/ge.h>

#include <string.h>

static int resolve_address(const VitaMipsGeState *state, uint32_t argument,
                           uint32_t *address)
{
  uint32_t value = ((state->base & 0x00ff0000u) << 8) |
                   (argument & 0x00ffffffu);
  if (value > UINT32_MAX - state->offset)
    return VITAMIPS_GE_DECODE_ADDRESS_OVERFLOW;
  *address = value + state->offset;
  return VITAMIPS_GE_DECODE_OK;
}

static float decode_float24(uint32_t argument)
{
  uint32_t bits = (argument & 0x00ffffffu) << 8;
  float value;
  memcpy(&value, &bits, sizeof(value));
  return value;
}

static void decode_xy(uint32_t argument, uint16_t *x, uint16_t *y)
{
  *x = (uint16_t)(argument & 0x3ffu);
  *y = (uint16_t)((argument >> 10) & 0x3ffu);
}

static void affine_identity(float *matrix)
{
  memset(matrix, 0, 12u * sizeof(*matrix));
  matrix[0] = matrix[4] = matrix[8] = 1.0f;
}

static void projection_identity(float *matrix)
{
  memset(matrix, 0, 16u * sizeof(*matrix));
  matrix[0] = matrix[5] = matrix[10] = matrix[15] = 1.0f;
}

static void matrix_number(VitaMipsGeState *state, uint32_t mode,
                          uint32_t argument)
{
  state->matrix_cursor[mode] = (uint8_t)(argument & 0x0fu);
}

static void matrix_data(VitaMipsGeState *state, uint32_t mode,
                        uint32_t argument)
{
  float *matrix;
  uint32_t limit;
  uint32_t cursor = state->matrix_cursor[mode];

  if (mode == 0u) {
    matrix = state->projection_matrix;
    limit = 16u;
  } else {
    matrix = mode == 1u ? state->view_matrix :
             mode == 2u ? state->model_matrix : state->texture_matrix;
    limit = 12u;
  }
  if (cursor < limit) {
    matrix[cursor] = decode_float24(argument);
    state->matrix_cursor[mode] = (uint8_t)(cursor + 1u);
  }
}

static void light_type(VitaMipsGeState *state, uint32_t index,
                       uint32_t argument)
{
  state->lighting.light[index].type = (uint8_t)((argument >> 8) & 3u);
  state->lighting.light[index].kind = (uint8_t)(argument & 3u);
}

static void light_position(VitaMipsGeState *state, uint32_t index,
                           uint32_t component, uint32_t argument)
{
  state->lighting.light[index].position[component] = decode_float24(argument);
}

static void light_attenuation(VitaMipsGeState *state, uint32_t index,
                              uint32_t component, uint32_t argument)
{
  state->lighting.light[index].attenuation[component] =
      decode_float24(argument);
}

static void light_spot_direction(VitaMipsGeState *state, uint32_t index,
                                 uint32_t component, uint32_t argument)
{
  state->lighting.light[index].spot_direction[component] =
      decode_float24(argument);
}

/* The exponent of the lighting pow keeps 5 significant bits, truncated, and from 512
   up, infinity and NaN included, acts as 496. */
static float light_exponent(float value)
{
  union { float f; uint32_t u; } bits;
  bits.f = value;
  if (value != value)
    return (bits.u >> 31) ? 0.0f : 496.0f;
  if (value >= 512.0f)
    return 496.0f;
  bits.u &= 0xfff80000u;
  return bits.f;
}

static void light_spot_parameter(VitaMipsGeState *state, uint32_t index,
                                 int cutoff, uint32_t argument)
{
  float value = decode_float24(argument);
  if (cutoff)
    state->lighting.light[index].spot_cutoff = value;
  else
    state->lighting.light[index].spot_exponent = light_exponent(value);
}

static void light_color(VitaMipsGeState *state, uint32_t index,
                        uint32_t component, uint32_t argument)
{
  uint32_t *color = component == 0u ?
      &state->lighting.light[index].ambient_color :
      component == 1u ? &state->lighting.light[index].diffuse_color :
                        &state->lighting.light[index].specular_color;
  *color = argument;
}

/* A word reached the decoder's default arm: a command with no effect on this
   pipeline. Record it (mask + count) instead of pretending it never arrived. */
static void record_unsupported(VitaMipsGeState *state, uint32_t command)
{
  state->unsupported_mask[command >> 5] |= 1u << (command & 31u);
  state->unsupported_words++;
}

static void init_special_primitive(VitaMipsGeState *state, uint32_t type,
                                   uint32_t count,
                                   VitaMipsGePrimitive *primitive)
{
  memset(primitive, 0, sizeof(*primitive));
  primitive->type = type;
  primitive->count = count;
  primitive->vertex_address = state->vertex_address;
  primitive->index_address = state->index_address;
  primitive->vertex_type = state->vertex_type;
}

static void flush_immediate(VitaMipsGeState *state, VitaMipsGeDrawCallback draw,
                            void *draw_context)
{
  /* Vertices one primitive of each type needs: POINTS to SPRITES. */
  static const uint8_t needed[7] = {1u, 2u, 2u, 3u, 3u, 3u, 2u};
  VitaMipsGePrimitive primitive;
  if (state->immediate.count == 0u)
    return;
  /* A primitive never completed draws nothing, as on Sony's path. */
  if (state->immediate.count < needed[state->immediate.primitive]) {
    state->immediate.count = 0u;
    return;
  }
  init_special_primitive(state, state->immediate.primitive,
                         state->immediate.count, &primitive);
  primitive.vertex_type = VITAMIPS_GE_VTYPE_TRANSFORM_2D |
      VITAMIPS_GE_VTYPE_COLOR_8888 | VITAMIPS_GE_VTYPE_VERTEX_F32 |
      VITAMIPS_GE_VTYPE_TEXTURE_MASK;
  primitive.canonical = state->immediate_vertices;
  if (draw && draw(draw_context, state, &primitive) < 0)
    state->rejected_draws++;
  state->immediate.count = 0u;
}

/* Registers set the coordinates; the write of alpha and primitive emits. In
   through mode x and y carry 0x8000 as origin, otherwise the screen offset. */
static void emit_immediate(VitaMipsGeState *state, uint32_t argument,
                           VitaMipsGeDrawCallback draw, void *draw_context)
{
  VitaMipsGeImmediateState *imm = &state->immediate;
  VitaMipsGeVertex *vertex;
  uint32_t primitive = (argument >> 8) & 7u;
  int through = (state->vertex_type & VITAMIPS_GE_VTYPE_TRANSFORM_2D) != 0u;
  float q = decode_float24(imm->q);
  /* Only prim 7 continues a primitive: any other starts a new one, even of the same type. */
  if (primitive != 7u) {
    flush_immediate(state, draw, draw_context);
    imm->primitive = primitive;
  }
  if (imm->count == VITAMIPS_GE_MAX_IMMEDIATE)
    flush_immediate(state, draw, draw_context);
  vertex = &state->immediate_vertices[imm->count++];
  memset(vertex, 0, sizeof(*vertex));
  vertex->x = ((float)(imm->x & 0xffffu) -
               (through ? 32768.0f : (float)state->raster.offset_x)) / 16.0f;
  vertex->y = ((float)(imm->y & 0xffffu) -
               (through ? 32768.0f : (float)state->raster.offset_y)) / 16.0f;
  vertex->z = (float)(imm->z & 0xffffu);
  vertex->u = decode_float24(imm->s);
  vertex->v = decode_float24(imm->t);
  if (q != 0.0f && q != 1.0f) {
    vertex->u /= q;
    vertex->v /= q;
  }
  vertex->color = (imm->color & 0x00ffffffu) | ((argument & 0xffu) << 24);
  vertex->nz = 1.0f;
  vertex->fog = 1.0f;
  vertex->w = 1.0f;
}

void vitamips_ge_state_init(VitaMipsGeState *state)
{
  uint32_t bone;
  if (state) {
    memset(state, 0, sizeof(*state));
    affine_identity(state->model_matrix);
    affine_identity(state->view_matrix);
    projection_identity(state->projection_matrix);
    affine_identity(state->texture_matrix);
    state->raster.viewport_x_scale = 240.0f;
    state->raster.viewport_y_scale = -136.0f;
    state->raster.viewport_z_scale = 32767.5f;
    state->raster.viewport_x_center = 2048.0f;
    state->raster.viewport_y_center = 2048.0f;
    state->raster.viewport_z_center = 32767.5f;
    state->raster.offset_x = 1808u << 4;
    state->raster.offset_y = 1912u << 4;
    state->raster.region_x2 = state->raster.scissor_x2 = 479u;
    state->raster.region_y2 = state->raster.scissor_y2 = 271u;
    state->raster.max_depth = 65535u;
    state->raster.depth_func = 1u;
    state->raster.depth_write_enabled = 1u;
    state->raster.color_mask = 0x00ffffffu;
    state->texture.scale_u = 1.0f;
    state->texture.scale_v = 1.0f;
    state->lighting.material_ambient = 0x00ffffffu;
    state->lighting.material_diffuse = 0x00ffffffu;
    state->lighting.material_specular_power = 1.0f;
    state->lighting.material_alpha = 0xffu;
    state->lighting.ambient_alpha = 0xffu;
    state->lighting.light[0].diffuse_color = 0x00ffffffu;
    state->lighting.light[1].diffuse_color = 0x00ffffffu;
    state->lighting.light[2].diffuse_color = 0x00ffffffu;
    state->lighting.light[3].diffuse_color = 0x00ffffffu;
    state->lighting.light[0].attenuation[0] = 1.0f;
    state->lighting.light[1].attenuation[0] = 1.0f;
    state->lighting.light[2].attenuation[0] = 1.0f;
    state->lighting.light[3].attenuation[0] = 1.0f;
    state->morph_weight[0] = 1.0f;
    state->patch.division_u = state->patch.division_v = 1u;
    state->immediate.q = 0x3f8000u; /* float24 1.0 */
    for (bone = 0u; bone < 8u; bone++)
      affine_identity(&state->bone_matrix[bone * 12u]);
  }
}

void vitamips_ge_state_begin_list(VitaMipsGeState *state)
{
  if (!state)
    return;
  state->list_address = 0;
  /* ORIGIN and OFFSET belong to the list that set them. */
  state->offset = 0;
  state->words_consumed = 0;
  state->primitive_count = 0;
  state->finish_id = 0;
  state->saw_finish = 0;
  state->saw_end = 0;
  state->pause_pending = 0;
  state->call_depth = 0;
  state->soft_depth = 0;
  state->signal_count = 0;
  state->stall_pc = 0;
}

void vitamips_ge_state_begin_segment(VitaMipsGeState *state)
{
  if (!state)
    return;
  state->words_consumed = 0;
  state->signal_count = 0;
}

void vitamips_ge_alpha_mask_weights(uint8_t mask, float weights[8])
{
  uint32_t index;
  if (!weights)
    return;
  for (index = 0u; index < 8u; index++)
    weights[index] = (mask & (1u << index)) != 0u ?
        (float)(1u << index) : 0.0f;
}

uint8_t vitamips_ge_alpha_mask_reference(uint8_t reference, uint8_t mask)
{
  return reference & mask;
}

static uint32_t context_matrices(const VitaMipsGeState *state, float **out)
{
  out[0] = (float *)state->bone_matrix;
  out[1] = (float *)state->model_matrix;
  out[2] = (float *)state->view_matrix;
  out[3] = (float *)state->projection_matrix;
  out[4] = (float *)state->texture_matrix;
  return 5u;
}

void vitamips_ge_state_save(const VitaMipsGeState *state, uint32_t *context)
{
  static const uint32_t sizes[5] = {96u, 12u, 12u, 16u, 12u};
  float *matrices[5];
  uint32_t *cursor = context + 256u;
  uint32_t index;
  memcpy(context, state->command, 256u * sizeof(*context));
  context_matrices(state, matrices);
  for (index = 0u; index < 5u; index++) {
    memcpy(cursor, matrices[index], sizes[index] * sizeof(*cursor));
    cursor += sizes[index];
  }
}

/* Replays every register word through the decoder, so each decoded field follows
   the same rules as a list. Commands that act instead of setting state are out. */
void vitamips_ge_state_restore(VitaMipsGeState *state, const uint32_t *context)
{
  static const uint32_t sizes[5] = {96u, 12u, 12u, 16u, 12u};
  static uint32_t words[257];
  float *matrices[5];
  const uint32_t *cursor = context + 256u;
  uint32_t count = 0u;
  uint32_t list_address = state->list_address;
  uint32_t index;
  for (index = 0u; index < 256u; index++) {
    uint32_t word = context[index];
    if (word >> 24 != index)
      continue;
    switch (index) {
    case VITAMIPS_GE_CMD_PRIM:
    case VITAMIPS_GE_CMD_BEZIER:
    case VITAMIPS_GE_CMD_SPLINE:
    case VITAMIPS_GE_CMD_BOUNDING_BOX:
    case VITAMIPS_GE_CMD_JUMP:
    case VITAMIPS_GE_CMD_BJUMP:
    case VITAMIPS_GE_CMD_CALL:
    case VITAMIPS_GE_CMD_RET:
    case VITAMIPS_GE_CMD_END:
    case VITAMIPS_GE_CMD_SIGNAL:
    case VITAMIPS_GE_CMD_FINISH:
    case VITAMIPS_GE_CMD_ORIGIN:
    case VITAMIPS_GE_CMD_TRANSFER_START:
    case VITAMIPS_GE_CMD_IMM_ALPHA_PRIM:
    case VITAMIPS_GE_CMD_CLUT_LOAD:
    case VITAMIPS_GE_CMD_TEXTURE_FLUSH:
    case VITAMIPS_GE_CMD_BONE_MATRIX_DATA:
    case VITAMIPS_GE_CMD_MODEL_MATRIX_DATA:
    case VITAMIPS_GE_CMD_VIEW_MATRIX_DATA:
    case VITAMIPS_GE_CMD_PROJECTION_MATRIX_DATA:
    case VITAMIPS_GE_CMD_TEXTURE_MATRIX_DATA:
      continue;
    default:
      words[count++] = word;
      break;
    }
  }
  words[count++] = (uint32_t)VITAMIPS_GE_CMD_END << 24;
  vitamips_ge_decode(state, words, count, 0, 0);
  state->list_address = list_address;
  context_matrices(state, matrices);
  for (index = 0u; index < 5u; index++) {
    memcpy(matrices[index], cursor, sizes[index] * sizeof(*cursor));
    cursor += sizes[index];
  }
}

uint32_t vitamips_ge_state_matrix(const VitaMipsGeState *state, uint32_t selector,
                                  float *output)
{
  const float *source;
  uint32_t count = 12u;
  if (selector < 8u)
    source = &state->bone_matrix[selector * 12u];
  else if (selector == 8u)
    source = state->model_matrix;
  else if (selector == 9u)
    source = state->view_matrix;
  else if (selector == 10u) {
    source = state->projection_matrix;
    count = 16u;
  } else if (selector == 11u)
    source = state->texture_matrix;
  else
    return 0u;
  memcpy(output, source, count * sizeof(*output));
  return count;
}

typedef struct VitaMipsGeSegment {
  const uint32_t *words;
  uint32_t address;
  uint32_t limit;
} VitaMipsGeSegment;

/* Route a flow-control target either back into the submitted root range or,
   through the resolver, to any other executable GE address. */
static int flow_switch(VitaMipsGeState *state, const VitaMipsGeSegment *root,
                       const VitaMipsGeExec *exec, uint32_t target,
                       VitaMipsGeSegment *segment, uint32_t *pc, int *in_root)
{
  target &= 0x0fffffffu;
  if ((target & 3u) != 0u)
    return VITAMIPS_GE_DECODE_BAD_FLOW_TARGET;
  if (root->address != 0u && target >= root->address &&
      target - root->address < root->limit * 4u) {
    *segment = *root;
    *pc = (target - root->address) / 4u;
    *in_root = 1;
    return VITAMIPS_GE_DECODE_OK;
  }
  /* A flow target exactly one-past the granted root range is the producer's
     stall address: sceGuGetMemory records BASE+JUMP over its inline block
     and moves the stall to the jump target, so the hardware GE lands on the
     stall and pauses until more of the list is granted. Resolving it as
     foreign memory instead would run the decoder ahead of the producer into
     whatever CDRAM happened to hold there (the previous sample's list). */
  if (root->address != 0u && target == root->address + root->limit * 4u) {
    state->stall_pc = target;
    return VITAMIPS_GE_DECODE_STALLED;
  }
  if (exec && exec->resolve) {
    uint32_t limit = 0;
    const uint32_t *words =
        exec->resolve(exec->resolve_context, target, &limit);
    if (!words || limit == 0u)
      return VITAMIPS_GE_DECODE_BAD_FLOW_TARGET;
    segment->words = words;
    segment->address = target;
    segment->limit = limit;
    *pc = 0;
    *in_root = 0;
    return VITAMIPS_GE_DECODE_OK;
  }
  return VITAMIPS_GE_DECODE_BAD_FLOW_TARGET;
}

/* A resolved window may end before the running list does; continue it with a
   fresh window at the first unconsumed word. */
static int segment_refresh(const VitaMipsGeExec *exec,
                           VitaMipsGeSegment *segment, uint32_t *pc)
{
  uint32_t address = segment->address + *pc * 4u;
  uint32_t limit = 0;
  const uint32_t *words;
  if (!exec || !exec->resolve)
    return VITAMIPS_GE_DECODE_BAD_FLOW_TARGET;
  words = exec->resolve(exec->resolve_context, address, &limit);
  if (!words || limit == 0u)
    return VITAMIPS_GE_DECODE_BAD_FLOW_TARGET;
  segment->words = words;
  segment->address = address;
  segment->limit = limit;
  *pc = 0;
  return VITAMIPS_GE_DECODE_OK;
}

int vitamips_ge_decode(VitaMipsGeState *state, const uint32_t *words,
                       uint32_t word_count, VitaMipsGeDrawCallback draw,
                       void *draw_context)
{
  return vitamips_ge_decode_exec(state, words, word_count, draw,
                                 draw_context, 0);
}

int vitamips_ge_decode_exec(VitaMipsGeState *state, const uint32_t *words,
                            uint32_t word_count, VitaMipsGeDrawCallback draw,
                            void *draw_context, const VitaMipsGeExec *exec)
{
  VitaMipsGeSegment root;
  VitaMipsGeSegment segment;
  uint32_t pc = 0;
  uint32_t steps = 0;
  uint32_t budget;
  int in_root = 1;
  if (!state || !words || word_count == 0u ||
      word_count > VITAMIPS_GE_MAX_LIST_WORDS)
    return VITAMIPS_GE_DECODE_INVALID;

  /* The stall bounds only the root list; called lists add words, so the
     runaway budget widens to the global list-size contract. */
  budget = exec && exec->resolve ? VITAMIPS_GE_MAX_LIST_WORDS * 2u
                                 : word_count * 2u;
  root.words = words;
  root.address = state->list_address;
  root.limit = word_count;
  segment = root;
  if (exec && exec->resume_pc != 0u) {
    int result;
    /* Resuming exactly at the stall boundary means no new words: report
       the stall instead of resolving one-past-the-end as foreign memory. */
    if (root.address != 0u &&
        exec->resume_pc == root.address + word_count * 4u) {
      state->stall_pc = exec->resume_pc;
      return VITAMIPS_GE_DECODE_STALLED;
    }
    result = flow_switch(state, &root, exec, exec->resume_pc, &segment,
                         &pc, &in_root);
    if (result != VITAMIPS_GE_DECODE_OK)
      return result;
  }

  while (steps < budget) {
    VitaMipsGePrimitive primitive;
    uint32_t word;
    uint32_t command;
    uint32_t argument;
    int result;

    if (pc >= segment.limit) {
      if (in_root) {
        state->stall_pc = segment.address + pc * 4u;
        return VITAMIPS_GE_DECODE_STALLED;
      }
      result = segment_refresh(exec, &segment, &pc);
      if (result != VITAMIPS_GE_DECODE_OK)
        return result;
    }
    word = segment.words[pc];
    command = word >> 24;
    argument = word & 0x00ffffffu;
    steps++;

    state->command[command] = word;
    state->words_consumed++;
    if (state->immediate.count != 0u &&
        (command < VITAMIPS_GE_CMD_IMM_X || command > VITAMIPS_GE_CMD_IMM_SPECULAR))
      flush_immediate(state, draw, draw_context);
    if (command >= VITAMIPS_GE_CMD_TEXTURE_ADDRESS_0 &&
        command < VITAMIPS_GE_CMD_TEXTURE_ADDRESS_0 + 8u) {
      uint32_t level = command - VITAMIPS_GE_CMD_TEXTURE_ADDRESS_0;
      state->texture.address[level] =
          (state->texture.address[level] & 0x0f000000u) | argument;
      pc++;
      continue;
    }
    if (command >= VITAMIPS_GE_CMD_TEXTURE_BUFFER_WIDTH_0 &&
        command < VITAMIPS_GE_CMD_TEXTURE_BUFFER_WIDTH_0 + 8u) {
      uint32_t level = command - VITAMIPS_GE_CMD_TEXTURE_BUFFER_WIDTH_0;
      state->texture.address[level] =
          (state->texture.address[level] & 0x00ffffffu) |
          ((argument & 0x000f0000u) << 8);
      state->texture.buffer_width[level] = (uint16_t)(argument & 0xffffu);
      pc++;
      continue;
    }
    if (command >= VITAMIPS_GE_CMD_TEXTURE_SIZE_0 &&
        command < VITAMIPS_GE_CMD_TEXTURE_SIZE_0 + 8u) {
      uint32_t level = command - VITAMIPS_GE_CMD_TEXTURE_SIZE_0;
      uint32_t width_log2 = argument & 0x0fu;
      uint32_t height_log2 = (argument >> 8) & 0x0fu;
      state->texture.width[level] = (uint16_t)(1u << width_log2);
      state->texture.height[level] = (uint16_t)(1u << height_log2);
      pc++;
      continue;
    }
    if (command >= VITAMIPS_GE_CMD_DITHER_0 &&
        command < VITAMIPS_GE_CMD_DITHER_0 + 4u) {
      state->raster.dither_rows[command - VITAMIPS_GE_CMD_DITHER_0] =
          (uint16_t)argument;
      pc++;
      continue;
    }
    if (command >= VITAMIPS_GE_CMD_MORPH_WEIGHT_0 &&
        command < VITAMIPS_GE_CMD_MORPH_WEIGHT_0 + 8u) {
      state->morph_weight[command - VITAMIPS_GE_CMD_MORPH_WEIGHT_0] =
          decode_float24(argument);
      pc++;
      continue;
    }
    switch (command) {
    case VITAMIPS_GE_CMD_BASE:
      state->base = argument;
      break;
    case VITAMIPS_GE_CMD_OFFSET:
      state->offset = argument << 8;
      break;
    case VITAMIPS_GE_CMD_VADDR:
      result = resolve_address(state, argument, &state->vertex_address);
      if (result != VITAMIPS_GE_DECODE_OK)
        return result;
      break;
    case VITAMIPS_GE_CMD_IADDR:
      result = resolve_address(state, argument, &state->index_address);
      if (result != VITAMIPS_GE_DECODE_OK)
        return result;
      break;
    case VITAMIPS_GE_CMD_VTYPE:
      state->vertex_type = argument;
      break;
    case VITAMIPS_GE_CMD_REGION1:
      decode_xy(argument, &state->raster.region_x1,
                &state->raster.region_y1);
      break;
    case VITAMIPS_GE_CMD_REGION2:
      decode_xy(argument, &state->raster.region_x2,
                &state->raster.region_y2);
      break;
    case VITAMIPS_GE_CMD_FRAMEBUFFER_POINTER:
      state->raster.frame_address =
          (state->raster.frame_address & 0xff000000u) | argument;
      break;
    case VITAMIPS_GE_CMD_FRAMEBUFFER_WIDTH:
      state->raster.frame_address =
          (state->raster.frame_address & 0x00ffffffu) |
          ((argument & 0x00ff0000u) << 8);
      state->raster.frame_stride = (uint16_t)(argument & 0xffffu);
      break;
    case VITAMIPS_GE_CMD_FRAMEBUFFER_FORMAT:
      state->raster.frame_format = (uint8_t)(argument & 3u);
      break;
    case VITAMIPS_GE_CMD_DEPTHBUFFER_POINTER:
      state->raster.depth_address =
          (state->raster.depth_address & 0xff000000u) | argument;
      break;
    case VITAMIPS_GE_CMD_DEPTHBUFFER_WIDTH:
      state->raster.depth_address =
          (state->raster.depth_address & 0x00ffffffu) |
          ((argument & 0x00ff0000u) << 8);
      state->raster.depth_stride = (uint16_t)(argument & 0xffffu);
      break;
    case VITAMIPS_GE_CMD_SCISSOR1:
      decode_xy(argument, &state->raster.scissor_x1,
                &state->raster.scissor_y1);
      break;
    case VITAMIPS_GE_CMD_SCISSOR2:
      decode_xy(argument, &state->raster.scissor_x2,
                &state->raster.scissor_y2);
      break;
    case VITAMIPS_GE_CMD_VIEWPORT_X_SCALE:
      state->raster.viewport_x_scale = decode_float24(argument);
      break;
    case VITAMIPS_GE_CMD_VIEWPORT_Y_SCALE:
      state->raster.viewport_y_scale = decode_float24(argument);
      break;
    case VITAMIPS_GE_CMD_VIEWPORT_Z_SCALE:
      state->raster.viewport_z_scale = decode_float24(argument);
      break;
    case VITAMIPS_GE_CMD_VIEWPORT_X_CENTER:
      state->raster.viewport_x_center = decode_float24(argument);
      break;
    case VITAMIPS_GE_CMD_VIEWPORT_Y_CENTER:
      state->raster.viewport_y_center = decode_float24(argument);
      break;
    case VITAMIPS_GE_CMD_VIEWPORT_Z_CENTER:
      state->raster.viewport_z_center = decode_float24(argument);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_U_SCALE:
      state->texture.scale_u = decode_float24(argument);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_V_SCALE:
      state->texture.scale_v = decode_float24(argument);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_U_OFFSET:
      state->texture.offset_u = decode_float24(argument);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_V_OFFSET:
      state->texture.offset_v = decode_float24(argument);
      break;
    case VITAMIPS_GE_CMD_OFFSET_X:
      state->raster.offset_x = (uint16_t)argument;
      break;
    case VITAMIPS_GE_CMD_OFFSET_Y:
      state->raster.offset_y = (uint16_t)argument;
      break;
    case VITAMIPS_GE_CMD_BONE_MATRIX_NUMBER:
      state->bone_cursor = (uint8_t)(argument & 0x7fu);
      break;
    case VITAMIPS_GE_CMD_BONE_MATRIX_DATA:
      if (state->bone_cursor < 96u)
        state->bone_matrix[state->bone_cursor++] = decode_float24(argument);
      break;
    case VITAMIPS_GE_CMD_REVERSE_NORMAL:
      state->reverse_normal = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_DEPTH_CLAMP_ENABLE:
      state->raster.depth_clamp_enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_DITHER_ENABLE:
      state->raster.dither_enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_COLOR_TEST_ENABLE:
      state->raster.color_test_enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_LOGIC_OP_ENABLE:
      state->raster.logic_enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_COLOR_TEST:
      state->raster.color_func = (uint8_t)(argument & 3u);
      break;
    case VITAMIPS_GE_CMD_COLOR_REF:
      state->raster.color_ref = argument;
      break;
    case VITAMIPS_GE_CMD_COLOR_MASK:
      state->raster.color_mask = argument;
      break;
    case VITAMIPS_GE_CMD_LOGIC_OP:
      state->raster.logic_op = (uint8_t)(argument & 15u);
      break;
    case VITAMIPS_GE_CMD_MASK_RGB:
      state->raster.mask_rgb = argument;
      break;
    case VITAMIPS_GE_CMD_MASK_ALPHA:
      state->raster.mask_alpha = argument & 0xffu;
      break;
    case VITAMIPS_GE_CMD_TEXTURE_ENV_COLOR:
      state->raster.texture_env = argument;
      break;
    case VITAMIPS_GE_CMD_ORIGIN:
      /* OFFSET takes the address of this very command. */
      state->offset = segment.address + pc * 4u;
      break;
    case VITAMIPS_GE_CMD_PATCH_DIVISION:
      state->patch.division_u = (uint16_t)(argument & 0xffu);
      state->patch.division_v = (uint16_t)((argument >> 8) & 0xffu);
      break;
    case VITAMIPS_GE_CMD_PATCH_PRIMITIVE:
      state->patch.primitive = (uint8_t)(argument & 3u);
      break;
    case VITAMIPS_GE_CMD_PATCH_FACING:
      state->patch.facing = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_BEZIER:
    case VITAMIPS_GE_CMD_SPLINE:
      init_special_primitive(state,
                             command == VITAMIPS_GE_CMD_BEZIER ?
                                 VITAMIPS_GE_DRAW_BEZIER : VITAMIPS_GE_DRAW_SPLINE,
                             0u, &primitive);
      primitive.patch_u = (uint16_t)(argument & 0xffu);
      primitive.patch_v = (uint16_t)((argument >> 8) & 0xffu);
      primitive.patch_utype = (uint8_t)((argument >> 16) & 3u);
      primitive.patch_vtype = (uint8_t)((argument >> 18) & 3u);
      if (draw && draw(draw_context, state, &primitive) < 0)
        state->rejected_draws++;
      break;
    case VITAMIPS_GE_CMD_BOUNDING_BOX:
      init_special_primitive(state, VITAMIPS_GE_DRAW_BOUNDING_BOX,
                             argument & 0xffffu, &primitive);
      /* A count of zero only resets the flag. */
      state->bbox_result = primitive.count != 0u &&
          (!draw || draw(draw_context, state, &primitive) > 0);
      break;
    case VITAMIPS_GE_CMD_BJUMP:
      if (!state->bbox_result) {
        uint32_t target;
        result = resolve_address(state, argument & 0x00fffffcu, &target);
        if (result != VITAMIPS_GE_DECODE_OK)
          return result;
        result = flow_switch(state, &root, exec, target, &segment, &pc,
                             &in_root);
        if (result != VITAMIPS_GE_DECODE_OK)
          return result;
        continue;
      }
      break;
    case VITAMIPS_GE_CMD_TRANSFER_SRC:
      state->transfer.src = argument;
      break;
    case VITAMIPS_GE_CMD_TRANSFER_SRC_WIDTH:
      state->transfer.src_width = argument;
      break;
    case VITAMIPS_GE_CMD_TRANSFER_DST:
      state->transfer.dst = argument;
      break;
    case VITAMIPS_GE_CMD_TRANSFER_DST_WIDTH:
      state->transfer.dst_width = argument;
      break;
    case VITAMIPS_GE_CMD_TRANSFER_SRC_POS:
      state->transfer.src_pos = argument;
      break;
    case VITAMIPS_GE_CMD_TRANSFER_DST_POS:
      state->transfer.dst_pos = argument;
      break;
    case VITAMIPS_GE_CMD_TRANSFER_SIZE:
      state->transfer.size = argument;
      break;
    case VITAMIPS_GE_CMD_TRANSFER_START:
      init_special_primitive(state, VITAMIPS_GE_DRAW_TRANSFER, 0u, &primitive);
      primitive.transfer_32bit = (uint8_t)(argument & 1u);
      if (draw && draw(draw_context, state, &primitive) < 0)
        state->rejected_draws++;
      break;
    case VITAMIPS_GE_CMD_IMM_X:
      state->immediate.x = argument;
      break;
    case VITAMIPS_GE_CMD_IMM_Y:
      state->immediate.y = argument;
      break;
    case VITAMIPS_GE_CMD_IMM_Z:
      state->immediate.z = argument;
      break;
    case VITAMIPS_GE_CMD_IMM_S:
      state->immediate.s = argument;
      break;
    case VITAMIPS_GE_CMD_IMM_T:
      state->immediate.t = argument;
      break;
    case VITAMIPS_GE_CMD_IMM_Q:
      state->immediate.q = argument;
      break;
    case VITAMIPS_GE_CMD_IMM_COLOR:
      state->immediate.color = argument;
      break;
    case VITAMIPS_GE_CMD_IMM_ALPHA_PRIM:
      emit_immediate(state, argument, draw, draw_context);
      break;
    case VITAMIPS_GE_CMD_IMM_FOG:
      state->immediate.fog = argument;
      break;
    case VITAMIPS_GE_CMD_IMM_SPECULAR:
      state->immediate.specular = argument;
      break;
    case VITAMIPS_GE_CMD_SHADE_MODE:
      state->raster.shade_smooth = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_COLOR_MATERIAL:
      state->lighting.color_material = (uint8_t)(argument & 7u);
      break;
    case VITAMIPS_GE_CMD_MATERIAL_EMISSIVE:
      state->lighting.material_emissive = argument;
      break;
    case VITAMIPS_GE_CMD_MATERIAL_AMBIENT:
      state->lighting.material_ambient = argument;
      break;
    case VITAMIPS_GE_CMD_MATERIAL_DIFFUSE:
      state->lighting.material_diffuse = argument;
      break;
    case VITAMIPS_GE_CMD_MATERIAL_SPECULAR:
      state->lighting.material_specular = argument;
      break;
    case VITAMIPS_GE_CMD_MATERIAL_ALPHA:
      state->lighting.material_alpha = (uint8_t)argument;
      break;
    case VITAMIPS_GE_CMD_MATERIAL_SPECULAR_POWER:
      state->lighting.material_specular_power =
          light_exponent(decode_float24(argument));
      break;
    case VITAMIPS_GE_CMD_AMBIENT_COLOR:
      state->lighting.ambient_color = argument;
      break;
    case VITAMIPS_GE_CMD_AMBIENT_ALPHA:
      state->lighting.ambient_alpha = (uint8_t)argument;
      break;
    case VITAMIPS_GE_CMD_LIGHT_MODE:
      state->lighting.mode = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_TYPE:
      light_type(state, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_TYPE:
      light_type(state, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_TYPE:
      light_type(state, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_TYPE:
      light_type(state, 3u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_X:
      light_position(state, 0u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_Y:
      light_position(state, 0u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_Z:
      light_position(state, 0u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_X:
      light_position(state, 1u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_Y:
      light_position(state, 1u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_Z:
      light_position(state, 1u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_X:
      light_position(state, 2u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_Y:
      light_position(state, 2u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_Z:
      light_position(state, 2u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_X:
      light_position(state, 3u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_Y:
      light_position(state, 3u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_Z:
      light_position(state, 3u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_SPOT_X:
      light_spot_direction(state, 0u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_SPOT_Y:
      light_spot_direction(state, 0u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_SPOT_Z:
      light_spot_direction(state, 0u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_SPOT_X:
      light_spot_direction(state, 1u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_SPOT_Y:
      light_spot_direction(state, 1u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_SPOT_Z:
      light_spot_direction(state, 1u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_SPOT_X:
      light_spot_direction(state, 2u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_SPOT_Y:
      light_spot_direction(state, 2u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_SPOT_Z:
      light_spot_direction(state, 2u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_SPOT_X:
      light_spot_direction(state, 3u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_SPOT_Y:
      light_spot_direction(state, 3u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_SPOT_Z:
      light_spot_direction(state, 3u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_ATTENUATION_0:
      light_attenuation(state, 0u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_ATTENUATION_1:
      light_attenuation(state, 0u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_ATTENUATION_2:
      light_attenuation(state, 0u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_ATTENUATION_0:
      light_attenuation(state, 1u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_ATTENUATION_1:
      light_attenuation(state, 1u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_ATTENUATION_2:
      light_attenuation(state, 1u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_ATTENUATION_0:
      light_attenuation(state, 2u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_ATTENUATION_1:
      light_attenuation(state, 2u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_ATTENUATION_2:
      light_attenuation(state, 2u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_ATTENUATION_0:
      light_attenuation(state, 3u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_ATTENUATION_1:
      light_attenuation(state, 3u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_ATTENUATION_2:
      light_attenuation(state, 3u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_SPOT_EXPONENT:
      light_spot_parameter(state, 0u, 0, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_SPOT_EXPONENT:
      light_spot_parameter(state, 1u, 0, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_SPOT_EXPONENT:
      light_spot_parameter(state, 2u, 0, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_SPOT_EXPONENT:
      light_spot_parameter(state, 3u, 0, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_SPOT_CUTOFF:
      light_spot_parameter(state, 0u, 1, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_SPOT_CUTOFF:
      light_spot_parameter(state, 1u, 1, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_SPOT_CUTOFF:
      light_spot_parameter(state, 2u, 1, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_SPOT_CUTOFF:
      light_spot_parameter(state, 3u, 1, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_AMBIENT:
      light_color(state, 0u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_DIFFUSE:
      light_color(state, 0u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_SPECULAR:
      light_color(state, 0u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_AMBIENT:
      light_color(state, 1u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_DIFFUSE:
      light_color(state, 1u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_SPECULAR:
      light_color(state, 1u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_AMBIENT:
      light_color(state, 2u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_DIFFUSE:
      light_color(state, 2u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_SPECULAR:
      light_color(state, 2u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_AMBIENT:
      light_color(state, 3u, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_DIFFUSE:
      light_color(state, 3u, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_SPECULAR:
      light_color(state, 3u, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_CULL_ENABLE:
      state->raster.cull_enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_ANTIALIAS_ENABLE:
      state->raster.antialias_enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_PATCH_CULL_ENABLE:
      /* Nothing is known to read it: PPSSPP stores it too, and its probes found
         no effect on curves. */
      state->patch.cull_enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_ENABLE:
      state->raster.texture_enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_BLEND_ENABLE:
      state->raster.blend_enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_ALPHA_TEST_ENABLE:
      state->raster.alpha_test_enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_STENCIL_TEST_ENABLE:
      state->raster.stencil_test_enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_LIGHTING_ENABLE:
      state->raster.lighting_enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_LIGHT0_ENABLE:
      state->lighting.light[0].enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_LIGHT1_ENABLE:
      state->lighting.light[1].enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_LIGHT2_ENABLE:
      state->lighting.light[2].enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_LIGHT3_ENABLE:
      state->lighting.light[3].enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_FOG_ENABLE:
      state->raster.fog_enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_FOG_FAR:
      state->raster.fog_far = decode_float24(argument);
      break;
    case VITAMIPS_GE_CMD_FOG_SLOPE:
      state->raster.fog_slope = decode_float24(argument);
      break;
    case VITAMIPS_GE_CMD_FOG_COLOR:
      state->raster.fog_color = argument;
      break;
    case VITAMIPS_GE_CMD_CULL_DIRECTION:
      state->raster.cull_direction = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_DEPTH_TEST_ENABLE:
      state->raster.depth_test_enabled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_MODEL_MATRIX_NUMBER:
      matrix_number(state, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_MODEL_MATRIX_DATA:
      matrix_data(state, 2u, argument);
      break;
    case VITAMIPS_GE_CMD_VIEW_MATRIX_NUMBER:
      matrix_number(state, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_VIEW_MATRIX_DATA:
      matrix_data(state, 1u, argument);
      break;
    case VITAMIPS_GE_CMD_PROJECTION_MATRIX_NUMBER:
      matrix_number(state, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_PROJECTION_MATRIX_DATA:
      matrix_data(state, 0u, argument);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_MATRIX_NUMBER:
      matrix_number(state, 3u, argument);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_MATRIX_DATA:
      matrix_data(state, 3u, argument);
      break;
    case VITAMIPS_GE_CMD_DEPTH_FUNC:
      state->raster.depth_func = (uint8_t)(argument & 7u);
      break;
    case VITAMIPS_GE_CMD_DEPTH_MASK:
      state->raster.depth_write_enabled = (uint8_t)((argument & 1u) == 0u);
      break;
    case VITAMIPS_GE_CMD_MIN_DEPTH:
      state->raster.min_depth = (uint16_t)argument;
      break;
    case VITAMIPS_GE_CMD_MAX_DEPTH:
      state->raster.max_depth = (uint16_t)argument;
      break;
    case VITAMIPS_GE_CMD_ALPHA_TEST:
      state->raster.alpha_func = (uint8_t)(argument & 7u);
      state->raster.alpha_ref = (uint8_t)(argument >> 8);
      state->raster.alpha_mask = (uint8_t)(argument >> 16);
      break;
    case VITAMIPS_GE_CMD_STENCIL_TEST:
      state->raster.stencil_func = (uint8_t)(argument & 7u);
      state->raster.stencil_ref = (uint8_t)(argument >> 8);
      state->raster.stencil_mask = (uint8_t)(argument >> 16);
      break;
    case VITAMIPS_GE_CMD_STENCIL_OP:
      state->raster.stencil_fail = (uint8_t)(argument & 7u);
      state->raster.stencil_zfail = (uint8_t)((argument >> 8) & 7u);
      state->raster.stencil_zpass = (uint8_t)((argument >> 16) & 7u);
      break;
    case VITAMIPS_GE_CMD_BLEND_MODE:
      state->raster.blend_src = (uint8_t)(argument & 0x0fu);
      state->raster.blend_dst = (uint8_t)((argument >> 4) & 0x0fu);
      state->raster.blend_op = (uint8_t)((argument >> 8) & 7u);
      break;
    case VITAMIPS_GE_CMD_BLEND_FIXED_SRC:
      state->raster.blend_fixed_src = argument;
      break;
    case VITAMIPS_GE_CMD_BLEND_FIXED_DST:
      state->raster.blend_fixed_dst = argument;
      break;
    case VITAMIPS_GE_CMD_TEXTURE_MAP_MODE:
      state->texture.map_mode = (uint8_t)(argument & 3u);
      state->texture.projection_mode = (uint8_t)((argument >> 8) & 3u);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_SHADE:
      state->texture.shade_u_light = (uint8_t)((argument >> 8) & 3u);
      state->texture.shade_v_light = (uint8_t)(argument & 3u);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_MODE:
      state->texture.max_mip_level = (uint8_t)((argument >> 16) & 7u);
      state->texture.shared_clut = (uint8_t)((argument >> 8) & 1u);
      state->texture.swizzled = (uint8_t)(argument & 1u);
      break;
    case VITAMIPS_GE_CMD_CLUT_ADDRESS:
      state->texture.clut_address =
          (state->texture.clut_address & 0x0f000000u) | argument;
      break;
    case VITAMIPS_GE_CMD_CLUT_ADDRESS_HIGH:
      state->texture.clut_address =
          (state->texture.clut_address & 0x00ffffffu) |
          ((argument & 0x000f0000u) << 8);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_FORMAT:
      state->texture.pixel_format = (uint8_t)(argument & 0x0fu);
      break;
    case VITAMIPS_GE_CMD_CLUT_LOAD:
      /* GE CLOAD is a six-bit count of 32-byte transfer blocks. */
      state->texture.clut_blocks = (uint8_t)(argument & 0x3fu);
      init_special_primitive(state, VITAMIPS_GE_DRAW_CLUT_LOAD,
                             argument & 0x3fu, &primitive);
      if (draw && primitive.count != 0u &&
          draw(draw_context, state, &primitive) < 0)
        state->rejected_draws++;
      break;
    case VITAMIPS_GE_CMD_CLUT_MODE:
      state->texture.clut_format = (uint8_t)(argument & 3u);
      state->texture.clut_shift = (uint8_t)((argument >> 2) & 0x1fu);
      state->texture.clut_mask = (uint8_t)((argument >> 8) & 0xffu);
      state->texture.clut_start = (uint8_t)((argument >> 16) & 0x1fu);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_FILTER:
      state->texture.min_filter = (uint8_t)(argument & 7u);
      state->texture.mag_filter = (uint8_t)((argument >> 8) & 1u);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_WRAP:
      state->texture.wrap_u = (uint8_t)(argument & 1u);
      state->texture.wrap_v = (uint8_t)((argument >> 8) & 1u);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_LEVEL:
      state->texture.level_mode = (uint8_t)(argument & 3u);
      state->texture.level_bias_16 = (int8_t)(argument >> 16);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_FUNCTION:
      state->texture.function = (uint8_t)(argument & 7u);
      state->texture.component = (uint8_t)((argument >> 8) & 1u);
      state->texture.color_doubling = (uint8_t)((argument >> 16) & 1u);
      break;
    case VITAMIPS_GE_CMD_TEXTURE_FLUSH:
      state->texture.flush_sequence++;
      break;
    case VITAMIPS_GE_CMD_TEXTURE_SLOPE:
      state->texture.level_slope = decode_float24(argument);
      break;
    case VITAMIPS_GE_CMD_CLEAR_MODE:
      state->raster.clear_enabled = (uint8_t)(argument & 1u);
      state->raster.clear_flags =
          state->raster.clear_enabled ? (uint8_t)((argument >> 8) & 7u) : 0u;
      break;
    case VITAMIPS_GE_CMD_PRIM:
      init_special_primitive(state, (argument >> 16) & 7u, argument & 0xffffu,
                             &primitive);
      /* One draw the backend cannot honour costs that draw, not the rest of
         the list; the backend logs it and the heartbeat counts it. */
      if (primitive.count != 0u && draw &&
          draw(draw_context, state, &primitive) < 0)
        state->rejected_draws++;
      state->primitive_count++;
      break;
    case VITAMIPS_GE_CMD_FINISH:
      flush_immediate(state, draw, draw_context);
      state->finish_id = argument;
      state->saw_finish = 1;
      break;
    case VITAMIPS_GE_CMD_END:
      /* A PAUSE takes effect at the next FINISH: its handler runs there and the list waits
         for sceGeContinue, then carries on to the FINISH after (measured on Sony's path). */
      if (state->pause_pending && state->saw_finish) {
        if (state->signal_count >= VITAMIPS_GE_MAX_SIGNALS) {
          state->words_consumed--;
          state->stall_pc = segment.address + pc * 4u;
          return VITAMIPS_GE_DECODE_SUSPENDED;
        }
        state->pause_pending = 0;
        state->saw_finish = 0;
        state->signal_events[state->signal_count++] = state->pause_argument;
        state->stall_pc = segment.address + (pc + 1u) * 4u;
        return VITAMIPS_GE_DECODE_SUSPENDED;
      }
      state->saw_end = 1;
      return VITAMIPS_GE_DECODE_OK;
    case VITAMIPS_GE_CMD_JUMP:
      {
        uint32_t target;
        result = resolve_address(state, argument, &target);
        if (result != VITAMIPS_GE_DECODE_OK)
          return result;
        result = flow_switch(state, &root, exec, target, &segment, &pc,
                             &in_root);
        if (result != VITAMIPS_GE_DECODE_OK)
          return result;
        continue;
      }
    case VITAMIPS_GE_CMD_CALL:
      {
        uint32_t target;
        result = resolve_address(state, argument, &target);
        if (result != VITAMIPS_GE_DECODE_OK)
          return result;
        /* Two return registers: a CALL beyond them does nothing and the list
           carries on after it. Soul Calibur: Broken Destiny relies on this. */
        if (state->call_depth >= VITAMIPS_GE_CALL_STACK_DEPTH)
          break;
        state->call_return[state->call_depth] =
            segment.address + (pc + 1u) * 4u;
        state->call_offset[state->call_depth] = state->offset;
        state->call_depth++;
        result = flow_switch(state, &root, exec, target, &segment, &pc,
                             &in_root);
        if (result != VITAMIPS_GE_DECODE_OK)
          return result;
        continue;
      }
    case VITAMIPS_GE_CMD_RET:
      {
        if (state->call_depth == 0u)
          break;
        state->call_depth--;
        /* Hardware RET restores the origin register pair with the return
           address, so a callee OFFSET does not leak into the caller. */
        state->offset = state->call_offset[state->call_depth];
        result = flow_switch(state, &root, exec,
                             state->call_return[state->call_depth],
                             &segment, &pc, &in_root);
        if (result != VITAMIPS_GE_DECODE_OK)
          return result;
        continue;
      }
    case VITAMIPS_GE_CMD_SIGNAL:
      {
        uint32_t behavior = (argument >> 16) & 0xffu;
        uint32_t end_word;
        if (pc + 1u >= segment.limit) {
          if (in_root) {
            /* The END half of the pair is beyond the stall; the SIGNAL has
               not executed yet. */
            state->words_consumed--;
            state->stall_pc = segment.address + pc * 4u;
            return VITAMIPS_GE_DECODE_STALLED;
          }
          result = segment_refresh(exec, &segment, &pc);
          if (result != VITAMIPS_GE_DECODE_OK)
            return result;
          if (segment.limit < 2u)
            return VITAMIPS_GE_DECODE_BAD_SIGNAL;
        }
        end_word = segment.words[pc + 1u];
        if (end_word >> 24 != VITAMIPS_GE_CMD_END)
          return VITAMIPS_GE_DECODE_BAD_SIGNAL;
        state->command[VITAMIPS_GE_CMD_END] = end_word;
        state->words_consumed++;
        steps++;
        {
          /* Sony's interrupt handler reads these out of the SIGNAL/END pair. */
          uint32_t pair_address = segment.address + pc * 4u;
          uint32_t operand = (argument << 16) | (end_word & 0xffffu);
          uint32_t target;
          int kind = behavior & 0xf8u;
          if (behavior == VITAMIPS_GE_SIGNAL_JUMP ||
              behavior == VITAMIPS_GE_SIGNAL_RJUMP ||
              behavior == VITAMIPS_GE_SIGNAL_OJUMP ||
              behavior == VITAMIPS_GE_SIGNAL_CALL ||
              behavior == VITAMIPS_GE_SIGNAL_RCALL ||
              behavior == VITAMIPS_GE_SIGNAL_OCALL) {
            int call = behavior == VITAMIPS_GE_SIGNAL_CALL ||
                behavior == VITAMIPS_GE_SIGNAL_RCALL ||
                behavior == VITAMIPS_GE_SIGNAL_OCALL;
            target = behavior == VITAMIPS_GE_SIGNAL_JUMP ||
                behavior == VITAMIPS_GE_SIGNAL_CALL ? operand :
                behavior == VITAMIPS_GE_SIGNAL_RJUMP ||
                behavior == VITAMIPS_GE_SIGNAL_RCALL ?
                    pair_address + operand : state->offset + operand;
            if (call) {
              VitaMipsGeSoftFrame *frame;
              if (state->soft_depth >= VITAMIPS_GE_SOFT_STACK_DEPTH)
                return VITAMIPS_GE_DECODE_SOFT_STACK;
              frame = &state->soft_stack[state->soft_depth++];
              frame->return_address = pair_address + 8u;
              frame->offset = state->offset;
              frame->base = state->base;
              frame->call_depth = state->call_depth;
              memcpy(frame->call_return, state->call_return,
                     sizeof(frame->call_return));
              memcpy(frame->call_offset, state->call_offset,
                     sizeof(frame->call_offset));
              state->call_depth = 0u;
            }
            result = flow_switch(state, &root, exec, target & 0x0fffffffu,
                                 &segment, &pc, &in_root);
            if (result != VITAMIPS_GE_DECODE_OK)
              return result;
            continue;
          }
          if (behavior == VITAMIPS_GE_SIGNAL_RET) {
            const VitaMipsGeSoftFrame *frame;
            if (state->soft_depth == 0u)
              return VITAMIPS_GE_DECODE_SOFT_STACK;
            frame = &state->soft_stack[--state->soft_depth];
            state->offset = frame->offset;
            state->base = frame->base;
            state->call_depth = frame->call_depth;
            memcpy(state->call_return, frame->call_return,
                   sizeof(frame->call_return));
            memcpy(state->call_offset, frame->call_offset,
                   sizeof(frame->call_offset));
            result = flow_switch(state, &root, exec, frame->return_address,
                                 &segment, &pc, &in_root);
            if (result != VITAMIPS_GE_DECODE_OK)
              return result;
            continue;
          }
          if (kind == VITAMIPS_GE_SIGNAL_RTBP0 ||
              kind == VITAMIPS_GE_SIGNAL_OTBP0) {
            target = kind == VITAMIPS_GE_SIGNAL_RTBP0 ?
                pair_address + operand : state->offset + operand;
            state->texture.address[behavior & 7u] = target & 0x0fffffffu;
            pc += 2u;
            continue;
          }
          if (behavior == VITAMIPS_GE_SIGNAL_RCBP ||
              behavior == VITAMIPS_GE_SIGNAL_OCBP) {
            target = behavior == VITAMIPS_GE_SIGNAL_RCBP ?
                pair_address + operand : state->offset + operand;
            state->texture.clut_address = target & 0x0fffffffu;
            pc += 2u;
            continue;
          }
          if (behavior != VITAMIPS_GE_SIGNAL_SUSPEND &&
              behavior != VITAMIPS_GE_SIGNAL_CONTINUE &&
              behavior != VITAMIPS_GE_SIGNAL_PAUSE) {
            /* SYNC and the debug breaks have nothing left to do here. */
            pc += 2u;
            continue;
          }
        }
        if (behavior == VITAMIPS_GE_SIGNAL_PAUSE && exec && exec->break_on_suspend) {
          state->pause_pending = 1;
          state->pause_argument = argument;
          pc += 2u;
          continue;
        }
        if (state->signal_count >= VITAMIPS_GE_MAX_SIGNALS) {
          /* The report is full. Deliver it and come back to this same pair. */
          if (!exec || !exec->break_on_suspend)
            return VITAMIPS_GE_DECODE_BAD_SIGNAL;
          state->words_consumed -= 2u;
          state->stall_pc = segment.address + pc * 4u;
          return VITAMIPS_GE_DECODE_SUSPENDED;
        }
        state->signal_events[state->signal_count++] = argument;
        pc += 2u;
        /* Sony runs a SUSPEND handler before execution resumes, so a resumable caller
           stops right after the pair. */
        if (behavior == VITAMIPS_GE_SIGNAL_SUSPEND && exec && exec->break_on_suspend) {
          state->stall_pc = segment.address + pc * 4u;
          return VITAMIPS_GE_DECODE_SUSPENDED;
        }
        continue;
      }
    default:
      /* NOP and TEXSYNC are genuine no-ops for this pipeline; anything
         else reaching here is a feature gap and gets recorded. */
      if (command != VITAMIPS_GE_CMD_NOP &&
          command != VITAMIPS_GE_CMD_TEXTURE_SYNC)
        record_unsupported(state, command);
      break;
    }
    pc++;
  }
  state->stall_pc = segment.address + pc * 4u;
  return VITAMIPS_GE_DECODE_STALLED;
}
