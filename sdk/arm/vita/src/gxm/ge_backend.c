#include <vitamips/arm/vita/ge_gxm.h>
#include <vitamips/ge.h>
#include <vitamips/ge_primitive.h>
#include <vitamips/ge_texture_codec.h>
#include <vitamips/ge_transform.h>
#include <vitamips/ge_vertex.h>
#include <vitamips/rpc.h>

#include <stdint.h>
#include <string.h>

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));

/* Resolve the draw-target framebuffer published by FBP/FBW: eDRAM offsets
   (libpspgu passes them relative to sceGeEdramGetAddr's window) rebase onto
   the emulated eDRAM; full PSP addresses map directly. */
static void *map_frame_target(VitaMipsVitaGeGxm *backend,
                              const VitaMipsGeRasterState *raster)
{
  uint32_t address = raster->frame_address;
  uint32_t stride = raster->frame_stride;
  uint32_t bytes;
  void *pixels;
  if (stride == 0u || stride > 1024u || raster->frame_format > 3u)
    return NULL;
  if (address < 0x04200000u)
    address = VITAMIPS_GE_EDRAM_PSP_ADDR +
              (address & (VITAMIPS_GE_EDRAM_SIZE - 1u));
  bytes = stride * vitamips_vita_gxm_ge_target_height(stride) *
          (raster->frame_format == 3u ? 4u : 2u);
  /* GPU-write/GPU-read target: the ARM CPU never touches these bytes, so
     no cache maintenance - a full-framebuffer invalidate per draw cost
     ~60MB/s of cache ops at 960x544. */
  pixels = vitamips_vita_map_mips(backend->platform, address, bytes);
  return pixels;
}

/* A PSP depth target is native 16-bit linear memory. GXM can consume that
   exact layout through D16, so ZBP/ZBW can remain the single source of truth
   instead of being mirrored into a private D24 allocation. Invalid or absent
   depth descriptors return NULL and keep the legacy private fallback for
   draws that do not use an explicit depth buffer (notably stencil-only
   samples). */
static void *map_depth_target(VitaMipsVitaGeGxm *backend,
                              const VitaMipsGeRasterState *raster)
{
  uint32_t address = raster->depth_address;
  uint32_t stride = raster->depth_stride;
  uint32_t height = vitamips_vita_gxm_ge_target_height(raster->frame_stride);
  uint32_t bytes;
  if (stride == 0u || stride > 1024u)
    return NULL;
  if (address < 0x04200000u)
    address = VITAMIPS_GE_EDRAM_PSP_ADDR +
              (address & (VITAMIPS_GE_EDRAM_SIZE - 1u));
  bytes = stride * height * 2u;
  return vitamips_vita_map_mips(backend->platform, address, bytes);
}

static uint32_t read_index(const void *indices, uint32_t format,
                           uint32_t index)
{
  if (format == VITAMIPS_GE_VTYPE_INDEX_U8)
    return ((const uint8_t *)indices)[index];
  else {
    uint16_t value;
    memcpy(&value, (const uint8_t *)indices + index * 2u, sizeof(value));
    return value;
  }
}

void vitamips_vita_ge_gxm_init(VitaMipsVitaGeGxm *backend,
                                VitaMipsVitaPlatform *platform,
                                VitaMipsVitaGxm *gxm)
{
  if (!backend)
    return;
  backend->platform = platform;
  backend->gxm = gxm;
  backend->chunk_count = 0u;
}

uint32_t vitamips_vita_ge_gxm_chunk_count(const VitaMipsVitaGeGxm *backend)
{
  return backend ? backend->chunk_count : 0u;
}

int vitamips_vita_ge_gxm_begin_list(void *context)
{
  VitaMipsVitaGeGxm *backend = context;
  return backend && backend->gxm ?
      vitamips_vita_gxm_ge_begin_list(backend->gxm) : -1;
}

int vitamips_vita_ge_gxm_end_list(void *context)
{
  VitaMipsVitaGeGxm *backend = context;
  return backend && backend->gxm ?
      vitamips_vita_gxm_ge_end_list(backend->gxm) : -1;
}

int vitamips_vita_ge_gxm_suspend_list(void *context)
{
  VitaMipsVitaGeGxm *backend = context;
  return backend && backend->gxm ?
      vitamips_vita_gxm_ge_suspend_list(backend->gxm) : -1;
}

int vitamips_vita_ge_gxm_resume_list(void *context)
{
  VitaMipsVitaGeGxm *backend = context;
  return backend && backend->gxm ?
      vitamips_vita_gxm_ge_resume_list(backend->gxm) : -1;
}

int vitamips_vita_ge_gxm_wait_idle(void *context)
{
  VitaMipsVitaGeGxm *backend = context;
  return backend && backend->gxm ?
      vitamips_vita_gxm_ge_wait_idle(backend->gxm) : -1;
}

uint32_t vitamips_vita_ge_gxm_last_fence(void *context)
{
  VitaMipsVitaGeGxm *backend = context;
  return backend && backend->gxm ?
      vitamips_vita_gxm_ge_last_fence(backend->gxm) : 0u;
}

void vitamips_vita_ge_gxm_publish_retired(VitaMipsVitaGeGxm *backend)
{
  if (!backend || !backend->gxm || !backend->platform ||
      !backend->platform->shared)
    return;
  *(volatile uint32_t *)((volatile uint8_t *)backend->platform->shared +
                         VITAMIPS_GE_RETIRED_OFFSET) =
      vitamips_vita_gxm_ge_completed_fence(backend->gxm);
}

/* Flat shading output, too big for the stack; only the GE thread draws. */
static VitaMipsGeVertex g_flat_lines[VITAMIPS_GE_MAX_PROJECTED_VERTICES];
static VitaMipsGeVertex g_flat_triangles[VITAMIPS_GE_MAX_LOWERED_VERTICES];

static int reject_draw(const VitaMipsGeState *state,
                       const VitaMipsGePrimitive *primitive, int line)
{
  /* Capped diagnostic: an unsupported draw no longer wedges the list FIFO,
     so log the first few loudly - each is a backend feature gap. */
  static uint32_t logged;
  if (logged < 12u) {
    logged++;
    sceClibPrintf("[VitaMips] GE draw reject L%d vtype=%08x prim=%u/%u "
                  "light=%u fog=%u stencil=%u blend=%u/%u/%u tex=%u fmt=%u\n",
                  line, (unsigned)primitive->vertex_type,
                  (unsigned)primitive->type, (unsigned)primitive->count,
                  state->raster.lighting_enabled, state->raster.fog_enabled,
                  state->raster.stencil_test_enabled,
                  state->raster.blend_enabled ? state->raster.blend_op : 99u,
                  state->raster.blend_src, state->raster.blend_dst,
                  state->raster.texture_enabled,
                  state->texture.pixel_format);
  }
  return -1;
}

static int invertible_matrix(const float matrix[12])
{
  float normalized[9];
  float maximum = 0.0f;
  float determinant;
  uint32_t index;
  for (index = 0u; index < 9u; index++) {
    float magnitude = matrix[index] < 0.0f ? -matrix[index] : matrix[index];
    if (magnitude > maximum)
      maximum = magnitude;
  }
  if (!(maximum > 1.0e-20f && maximum < 1.0e20f))
    return 0;
  for (index = 0u; index < 9u; index++)
    normalized[index] = matrix[index] / maximum;
  determinant =
      normalized[0] * (normalized[4] * normalized[8] -
                       normalized[7] * normalized[5]) -
      normalized[3] * (normalized[1] * normalized[8] -
                       normalized[7] * normalized[2]) +
      normalized[6] * (normalized[1] * normalized[5] -
                       normalized[4] * normalized[2]);
  return determinant > 1.0e-8f || determinant < -1.0e-8f;
}

static int valid_light_attenuation(const float attenuation[3])
{
  return attenuation[0] >= 0.0f && attenuation[0] < 1.0e20f &&
      attenuation[1] >= 0.0f && attenuation[1] < 1.0e20f &&
      attenuation[2] >= 0.0f && attenuation[2] < 1.0e20f &&
      attenuation[0] + attenuation[1] + attenuation[2] > 0.0f;
}

static int valid_spot_light(const VitaMipsGeLightState *light)
{
  float length = light->spot_direction[0] * light->spot_direction[0] +
      light->spot_direction[1] * light->spot_direction[1] +
      light->spot_direction[2] * light->spot_direction[2];
  return length > 1.0e-8f && length < 1.0e20f &&
      light->spot_exponent >= 0.0f && light->spot_exponent < 1.0e20f &&
      light->spot_cutoff >= 0.0f && light->spot_cutoff <= 1.0f;
}

static int lighting_supported(const VitaMipsGeState *state,
                              const VitaMipsGeVertexLayout *layout,
                              const VitaMipsGePrimitive *primitive)
{
  const VitaMipsGeLightingState *lighting = &state->lighting;
  uint32_t light;
  if (!state->raster.lighting_enabled)
    return 1;
  /* Hardware-backed subset: transformed geometry with up to four directional,
     point or spot ambient/diffuse/specular lights. Unsupported fixed-function
     lighting keeps failing loudly rather than being approximated. */
  if (layout->transformed_2d || layout->normal_size == 0u ||
      state->raster.frame_format != 0u ||
      primitive->type < VITAMIPS_GE_PRIMITIVE_TRIANGLES ||
      primitive->type == VITAMIPS_GE_PRIMITIVE_SPRITES ||
      !invertible_matrix(state->model_matrix) ||
      !invertible_matrix(state->view_matrix) ||
      !(lighting->material_specular_power >= 0.0f &&
        lighting->material_specular_power < 1.0e20f))
    return 0;
  for (light = 0u; light < 4u; light++) {
    if (lighting->light[light].enabled &&
        (lighting->light[light].type > 2u ||
         lighting->light[light].kind > 2u ||
         (lighting->light[light].type != 0u &&
          !valid_light_attenuation(
              lighting->light[light].attenuation)) ||
         (lighting->light[light].type == 2u &&
          !valid_spot_light(&lighting->light[light]))))
      return 0;
  }
  return 1;
}

int vitamips_vita_ge_gxm_draw(void *context,

                              const VitaMipsGeState *state,
                              const VitaMipsGePrimitive *primitive)
{
  VitaMipsVitaGeGxm *backend = context;
  VitaMipsGeVertex expanded[VITAMIPS_GE_MAX_PRIMITIVE_VERTICES];
  VitaMipsGeVertex projected[VITAMIPS_GE_MAX_PROJECTED_VERTICES];
  VitaMipsGeVertex lowered[VITAMIPS_GE_MAX_LOWERED_VERTICES];
  VitaMipsGeState draw_state;
  const VitaMipsGeVertex *lower_input;
  const VitaMipsGeState *render_state;
  VitaMipsGeVertexLayout layout;
  uint8_t *vertices;
  const void *indices;
  const void *texture_pixels[8];
  const void *clut_pixels;
  uint32_t index_format;
  uint32_t maximum_index;
  uint32_t lowered_type;
  uint32_t lowered_count;
  uint32_t index;
  uint32_t size;
  uint32_t render_vertex_type;
  int screen_primitive;
  int projected_to_screen;
  int texture_needs_uv;

  /* A PSP PRIM count is a 16-bit field (see VITAMIPS_GE_CMD_PRIM decoding in
     sdk/common/src/ge.c); primitives above VITAMIPS_GE_MAX_PRIMITIVE_VERTICES
     are no longer rejected here - the chunk loop below decodes/lowers/draws
     them in bounded windows of at most VITAMIPS_GE_MAX_PRIMITIVE_VERTICES,
     so every actual GXM draw still obeys the 96/576 caps as an invariant;
     see ARCHITECTURE_PERFORMANCE_REVIEW.md P2. */
  if (!backend || !backend->platform || !backend->gxm || !state ||
      !primitive || primitive->count == 0u || primitive->count > 0xffffu)
    return -1;
  /* An unsupported command left the state in a configuration this
     pipeline cannot honor (see VITAMIPS_GE_UNSUPPORTED_*): rendering
     would be wrong, so fail loudly instead. The taint clears when the
     guest turns the feature back off. */
  if (state->unsupported_flags)
    return reject_draw(state, primitive, __LINE__);
  if (state->raster.clear_enabled) {
    VitaMipsGeVertexClear2D *clear_vertices;
    if (primitive->vertex_type != VITAMIPS_GE_VTYPE_CLEAR_2D ||
        primitive->type != 6u ||
        primitive->count > UINT32_MAX / sizeof(*clear_vertices))
      return reject_draw(state, primitive, __LINE__);
    size = primitive->count * (uint32_t)sizeof(*clear_vertices);
    clear_vertices = vitamips_vita_map_mips(
        backend->platform, primitive->vertex_address, size);
    if (!clear_vertices)
      return reject_draw(state, primitive, __LINE__);
    vitamips_vita_cache_invalidate(clear_vertices, size);
    {
      void *frame_pixels = map_frame_target(backend, &state->raster);
      void *depth_pixels = map_depth_target(backend, &state->raster);
      if (!frame_pixels)
        return reject_draw(state, primitive, __LINE__);
      return vitamips_vita_gxm_ge_clear(
          backend->gxm, clear_vertices, primitive->count, &state->raster,
          frame_pixels, depth_pixels);
    }
  }
  index_format = primitive->vertex_type & VITAMIPS_GE_VTYPE_INDEX_MASK;
  if (vitamips_ge_vertex_layout(primitive->vertex_type, &layout) < 0 ||
      !lighting_supported(state, &layout, primitive) ||
      (state->raster.stencil_test_enabled &&
       (state->raster.stencil_fail > 5u ||
        state->raster.stencil_zfail > 5u ||
        state->raster.stencil_zpass > 5u)) ||
      (state->raster.blend_enabled &&
       (state->raster.blend_op > 4u ||
        (state->raster.blend_src > 5u &&
         state->raster.blend_src != 10u) ||
        (state->raster.blend_dst > 5u &&
         state->raster.blend_dst != 10u))) ||
      (index_format != 0u && index_format != VITAMIPS_GE_VTYPE_INDEX_U8 &&
       index_format != VITAMIPS_GE_VTYPE_INDEX_U16) ||
      (index_format != 0u && primitive->index_address == 0u))
    return reject_draw(state, primitive, __LINE__);
  texture_needs_uv = layout.transformed_2d || state->texture.map_mode == 0u ||
      (state->texture.map_mode == 1u &&
       state->texture.projection_mode == 1u);
  if (state->raster.texture_enabled &&
      ((texture_needs_uv && layout.texture_size == 0u) ||
       (!layout.transformed_2d &&
        (state->texture.map_mode > 1u ||
         (state->texture.map_mode == 1u &&
          state->texture.projection_mode > 1u))) ||
       state->texture.address[0] == 0u ||
       state->texture.buffer_width[0] == 0u ||
       state->texture.width[0] == 0u || state->texture.width[0] > 512u ||
       state->texture.height[0] == 0u || state->texture.height[0] > 512u ||
       state->texture.pixel_format > 10u ||
       (state->texture.max_mip_level == 0u ?
            state->texture.min_filter > 1u :
            (state->texture.pixel_format > 3u ||
             state->texture.swizzled || state->texture.level_mode != 0u ||
             state->texture.level_bias_16 != 0 ||
             state->texture.min_filter < 4u ||
             state->texture.min_filter > 7u)) ||
       state->texture.mag_filter > 1u ||
       state->texture.wrap_u > 1u || state->texture.wrap_v > 1u ||
       (state->texture.function != 0u && state->texture.function != 3u)))
    return reject_draw(state, primitive, __LINE__);

  maximum_index = primitive->count - 1u;
  indices = NULL;
  if (index_format != 0u) {
    size = primitive->count *
        (index_format == VITAMIPS_GE_VTYPE_INDEX_U8 ? 1u : 2u);
    indices = vitamips_vita_map_mips(
        backend->platform, primitive->index_address, size);
    if (!indices)
      return reject_draw(state, primitive, __LINE__);
    vitamips_vita_cache_invalidate((void *)indices, size);
    maximum_index = 0u;
    for (index = 0; index < primitive->count; index++) {
      uint32_t value = read_index(indices, index_format, index);
      if (value > maximum_index)
        maximum_index = value;
    }
  }
  if (maximum_index > UINT32_MAX / layout.stride - 1u)
    return reject_draw(state, primitive, __LINE__);
  size = (maximum_index + 1u) * layout.stride;
  vertices = vitamips_vita_map_mips(
      backend->platform, primitive->vertex_address, size);
  if (!vertices)
    return reject_draw(state, primitive, __LINE__);
  vitamips_vita_cache_invalidate(vertices, size);
  memset(texture_pixels, 0, sizeof(texture_pixels));
  /* No ARM CPU cache invalidation here: whether these mapped ranges are
   * actually read by the CPU (restage/miss) or never touched at all (cache
   * hit, or a direct GPU-only CDRAM texture) is a decision only
   * vitamips_vita_gxm_ge_stage_texture() can make once it has consulted the
   * TFLUSH-generation cache key. Invalidating unconditionally here is
   * exactly the per-draw full-source cost the texture cache exists to
   * avoid; see ge_texture.c and ARCHITECTURE_PERFORMANCE_REVIEW.md P2. */
  if (state->raster.texture_enabled) {
    uint32_t level;
    for (level = 0u; level <= state->texture.max_mip_level; level++) {
      uint32_t expected_width = state->texture.width[0] >> level;
      uint32_t expected_height = state->texture.height[0] >> level;
      uint32_t row_bytes;
      uint32_t texture_rows;
      uint32_t texture_size;
      if (expected_width == 0u)
        expected_width = 1u;
      if (expected_height == 0u)
        expected_height = 1u;
      if (state->texture.address[level] == 0u ||
          state->texture.buffer_width[level] == 0u ||
          state->texture.width[level] != expected_width ||
          state->texture.height[level] != expected_height)
        return reject_draw(state, primitive, __LINE__);
      row_bytes = vitamips_ge_texture_row_bytes(
          state->texture.buffer_width[level], state->texture.pixel_format);
      texture_rows = vitamips_ge_texture_rows(
          state->texture.height[level], state->texture.pixel_format);
      if (row_bytes == 0u || texture_rows == 0u ||
          row_bytes > UINT32_MAX / texture_rows)
        return reject_draw(state, primitive, __LINE__);
      texture_size = row_bytes * texture_rows;
      texture_pixels[level] = vitamips_vita_map_mips(
          backend->platform, state->texture.address[level], texture_size);
      if (!texture_pixels[level])
        return reject_draw(state, primitive, __LINE__);
    }
  }
  clut_pixels = NULL;
  if (state->raster.texture_enabled && state->texture.pixel_format >= 4u &&
      state->texture.pixel_format <= 7u) {
    uint32_t clut_size = state->texture.clut_blocks * 32u;
    if (state->texture.clut_address == 0u ||
        state->texture.clut_blocks == 0u ||
        state->texture.clut_format > 3u || clut_size == 0u)
      return reject_draw(state, primitive, __LINE__);
    clut_pixels = vitamips_vita_map_mips(
        backend->platform, state->texture.clut_address, clut_size);
    if (!clut_pixels)
      return reject_draw(state, primitive, __LINE__);
  }
  screen_primitive = primitive->type <= VITAMIPS_GE_PRIMITIVE_LINE_STRIP ||
                     primitive->type == VITAMIPS_GE_PRIMITIVE_SPRITES;
  projected_to_screen = screen_primitive && !layout.transformed_2d;
  if (projected_to_screen && state->raster.texture_enabled)
    return reject_draw(state, primitive, __LINE__);
  render_vertex_type = primitive->vertex_type;
  if (projected_to_screen)
    render_vertex_type |= VITAMIPS_GE_VTYPE_TRANSFORM_2D;
  render_state = state;
  if (screen_primitive) {
    draw_state = *state;
    draw_state.raster.cull_enabled = 0u;
    render_state = &draw_state;
  }
  /* Primitives above VITAMIPS_GE_MAX_PRIMITIVE_VERTICES are decoded and
     drawn in bounded chunks: vitamips_ge_primitive_chunk_*() carries the
     per-topology overlap/hub rules (see ge_primitive.h), and every chunk
     still goes through the unmodified vitamips_ge_primitive_lower() and
     vitamips_vita_gxm_ge_draw() with at most VITAMIPS_GE_MAX_PRIMITIVE_
     VERTICES input / VITAMIPS_GE_MAX_LOWERED_VERTICES output, exactly as a
     single small primitive would. The vertex/index buffers mapped above
     already span the primitive's full range, so a chunk's hub/overlap
     vertices are simply re-read from them - no extra memory required. */
  {
    VitaMipsGePrimitiveChunker chunker;
    VitaMipsGePrimitiveChunk chunk;
    void *frame_pixels;
    void *depth_pixels;
    int rc;

    if (vitamips_ge_primitive_chunk_begin(
            &chunker, primitive->type, primitive->count,
            VITAMIPS_GE_MAX_PRIMITIVE_VERTICES) < 0)
      return reject_draw(state, primitive, __LINE__);
    frame_pixels = map_frame_target(backend, &state->raster);
    depth_pixels = map_depth_target(backend, &state->raster);
    if (!frame_pixels)
      return reject_draw(state, primitive, __LINE__);
    while ((rc = vitamips_ge_primitive_chunk_next(&chunker, &chunk)) == 1) {
      uint32_t local_count = 0u;
      uint32_t local_primitive_type = primitive->type;
      uint32_t local;
      const VitaMipsGeVertex *render_vertices;

      backend->chunk_count++;
      if (chunk.has_hub) {
        uint32_t value = indices ?
            read_index(indices, index_format, chunk.hub_source_index) :
            chunk.hub_source_index;
        if (vitamips_ge_vertex_decode(
                &layout, vertices + value * layout.stride,
                &expanded[local_count++]) < 0)
          return reject_draw(state, primitive, __LINE__);
      }
      for (local = 0u; local < chunk.source_count; local++) {
        uint32_t source = chunk.source_start + local;
        uint32_t value =
            indices ? read_index(indices, index_format, source) : source;
        if (vitamips_ge_vertex_decode(
                &layout, vertices + value * layout.stride,
                &expanded[local_count++]) < 0)
          return reject_draw(state, primitive, __LINE__);
      }
      lower_input = expanded;
      if (projected_to_screen) {
        uint32_t projected_count;
        if (vitamips_ge_clip_project_to_screen(
                state, primitive->type, expanded, local_count,
                projected, VITAMIPS_GE_MAX_PROJECTED_VERTICES,
                &local_primitive_type, &projected_count) < 0)
          return reject_draw(state, primitive, __LINE__);
        if (projected_count == 0u)
          continue;
        lower_input = projected;
        local_count = projected_count;
      }
      /* Lines are expanded to quads below, so they flatten before that;
         triangles flatten after, where the output fits. */
      if (!state->raster.shade_smooth &&
          local_primitive_type <= VITAMIPS_GE_PRIMITIVE_LINE_STRIP) {
        uint32_t flat_count;
        uint32_t flat_type;
        if (vitamips_ge_primitive_flatten(
                local_primitive_type, lower_input, local_count, g_flat_lines,
                VITAMIPS_GE_MAX_PROJECTED_VERTICES, &flat_type,
                &flat_count) < 0)
          return reject_draw(state, primitive, __LINE__);
        if (flat_count != 0u) {
          lower_input = g_flat_lines;
          local_count = flat_count;
          local_primitive_type = flat_type;
        }
      }
      if (vitamips_ge_primitive_lower(
              local_primitive_type,
              screen_primitive ? 1 : layout.transformed_2d,
              lower_input, local_count, lowered,
              VITAMIPS_GE_MAX_LOWERED_VERTICES, &lowered_type,
              &lowered_count) < 0)
        return reject_draw(state, primitive, __LINE__);
      render_vertices = lowered;
      if (!state->raster.shade_smooth &&
          primitive->type >= VITAMIPS_GE_PRIMITIVE_TRIANGLES &&
          primitive->type != VITAMIPS_GE_PRIMITIVE_SPRITES) {
        uint32_t flat_count;
        uint32_t flat_type;
        if (vitamips_ge_primitive_flatten(
                lowered_type, lowered, lowered_count, g_flat_triangles,
                VITAMIPS_GE_MAX_LOWERED_VERTICES, &flat_type,
                &flat_count) < 0)
          return reject_draw(state, primitive, __LINE__);
        if (flat_count != 0u) {
          render_vertices = g_flat_triangles;
          lowered_count = flat_count;
          lowered_type = flat_type;
        }
      }
      {
        int draw_result = vitamips_vita_gxm_ge_draw(
            backend->gxm, render_vertices, lowered_count, render_vertex_type,
            lowered_type, render_state, texture_pixels, clut_pixels,
            frame_pixels, depth_pixels);
        if (draw_result < 0) {
          /* The GXM failure itself (code and stage) is the actionable
             part; the state line below says which draw hit it. */
          static uint32_t logged;
          if (logged < 12u) {
            logged++;
            sceClibPrintf("[VitaMips] GE GXM draw failed: %08x stage=%s "
                          "stride=%u\n", (unsigned)draw_result,
                          vitamips_vita_gxm_last_stage(backend->gxm),
                          (unsigned)state->raster.frame_stride);
          }
          return reject_draw(state, primitive, __LINE__);
        }
      }
    }
    if (rc < 0)
      return reject_draw(state, primitive, __LINE__);
    return 0;
  }
}
