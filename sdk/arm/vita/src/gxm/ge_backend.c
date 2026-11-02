#include <vitamips/arm/vita/ge_gxm.h>
#include <vitamips/ge.h>
#include <vitamips/ge_patch.h>
#include <vitamips/ge_primitive.h>
#include <vitamips/ge_texture_codec.h>
#include <vitamips/ge_transform.h>
#include <vitamips/ge_vertex.h>
#include <vitamips/rpc.h>

#include <stdint.h>
#include <string.h>

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));

/* FBP, ZBP and transfers may be bare offsets as libpspgu passes them, or the GE's
   own eDRAM addresses with any mirror bits. Anything higher is a full address. */
static uint32_t edram_relative(uint32_t address)
{
  uint32_t physical = address & 0x1fffffffu;
  if (physical < VITAMIPS_GE_EDRAM_WINDOW_END)
    return VITAMIPS_GE_EDRAM_PSP_ADDR + (physical & (VITAMIPS_GE_EDRAM_SIZE - 1u));
  return address;
}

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
  address = edram_relative(address);
  bytes = stride * vitamips_vita_gxm_ge_target_height(raster) *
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
  uint32_t height = vitamips_vita_gxm_ge_target_height(raster);
  uint32_t bytes;
  if (stride == 0u || stride > 1024u)
    return NULL;
  address = edram_relative(address);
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
/* One antialiased line, longest across a 1024-wide surface. */
#define GE_AA_LINE_POINTS 1025u
#define GE_AA_DRAW_POINTS 512u
static VitaMipsGeVertex g_aa_points[GE_AA_LINE_POINTS];

/* The GE's palette cache: what CLOAD last read. */
static uint8_t g_clut_shadow[1024];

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

static int draw_primitive(VitaMipsVitaGeGxm *backend,
                          const VitaMipsGeState *state,
                          const VitaMipsGePrimitive *primitive)
{
  VitaMipsGeVertex expanded[VITAMIPS_GE_MAX_PRIMITIVE_VERTICES];
  VitaMipsGeVertex projected[VITAMIPS_GE_MAX_PROJECTED_VERTICES];
  VitaMipsGeVertex lowered[VITAMIPS_GE_MAX_LOWERED_VERTICES];
  VitaMipsGeState draw_state;
  const VitaMipsGeVertex *lower_input;
  const VitaMipsGeState *render_state;
  int flat_lit;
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
  int clear_project;

  /* A PSP PRIM count is a 16-bit field (see VITAMIPS_GE_CMD_PRIM decoding in
     sdk/common/src/ge.c); primitives above VITAMIPS_GE_MAX_PRIMITIVE_VERTICES
     are no longer rejected here - the chunk loop below decodes/lowers/draws
     them in bounded windows of at most VITAMIPS_GE_MAX_PRIMITIVE_VERTICES,
     so every actual GXM draw still obeys the 96/576 caps as an invariant;
     see ARCHITECTURE_PERFORMANCE_REVIEW.md P2. */
  if (primitive->count == 0u || primitive->count > 0xffffu)
    return -1;
  if (state->raster.clear_enabled && !primitive->canonical &&
      primitive->vertex_type == VITAMIPS_GE_VTYPE_CLEAR_2D &&
      primitive->type == VITAMIPS_GE_PRIMITIVE_SPRITES) {
    VitaMipsGeVertexClear2D *clear_vertices;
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
      (state->raster.stencil_test_enabled &&
       (state->raster.stencil_fail > 5u ||
        state->raster.stencil_zfail > 5u ||
        state->raster.stencil_zpass > 5u)) ||
      (index_format != 0u && index_format != VITAMIPS_GE_VTYPE_INDEX_U8 &&
       index_format != VITAMIPS_GE_VTYPE_INDEX_U16) ||
      (index_format != 0u && primitive->index_address == 0u))
    return reject_draw(state, primitive, __LINE__);
  if (state->raster.texture_enabled &&
      (       state->texture.address[0] == 0u ||
       state->texture.buffer_width[0] == 0u ||
       state->texture.width[0] == 0u || state->texture.width[0] > 1024u ||
       state->texture.height[0] == 0u || state->texture.height[0] > 1024u ||
       state->texture.pixel_format > 10u ||
       state->texture.mag_filter > 1u ||
       state->texture.wrap_u > 1u || state->texture.wrap_v > 1u))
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
  vertices = NULL;
  if (!primitive->canonical) {
    if (maximum_index > UINT32_MAX / layout.stride - 1u)
      return reject_draw(state, primitive, __LINE__);
    size = (maximum_index + 1u) * layout.stride;
    vertices = vitamips_vita_map_mips(
        backend->platform, primitive->vertex_address, size);
    if (!vertices)
      return reject_draw(state, primitive, __LINE__);
    vitamips_vita_cache_invalidate(vertices, size);
  }
  memset(texture_pixels, 0, sizeof(texture_pixels));
  /* No ARM CPU cache invalidation here: whether these mapped ranges are
   * actually read by the CPU (restage/miss) or never touched at all (cache
   * hit, or a direct GPU-only CDRAM texture) is a decision only
   * vitamips_vita_gxm_ge_stage_texture() can make once it has consulted the
   * TFLUSH-generation cache key. Invalidating unconditionally here is
   * exactly the per-draw full-source cost the texture cache exists to
   * avoid; see ge_texture.c and ARCHITECTURE_PERFORMANCE_REVIEW.md P2. */
  render_state = state;
  if (state->raster.texture_enabled) {
    uint32_t level;
    /* min filters below 4 never use the chain, and a level that does not halve
       the one before it ends it: GXM has no such chain. */
    uint32_t last = state->texture.min_filter < 4u ? 0u :
                    state->texture.max_mip_level;
    for (level = 0u; level <= last; level++) {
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
          state->texture.height[level] != expected_height) {
        if (level == 0u)
          return reject_draw(state, primitive, __LINE__);
        last = level - 1u;
        break;
      }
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
    if (last != state->texture.max_mip_level) {
      draw_state = *state;
      draw_state.texture.max_mip_level = (uint8_t)last;
      render_state = &draw_state;
    }
  }
  clut_pixels = NULL;
  if (state->raster.texture_enabled && state->texture.pixel_format >= 4u &&
      state->texture.pixel_format <= 7u) {
    uint32_t clut_size = state->texture.clut_blocks * 32u;
    if (state->texture.clut_format > 3u)
      return reject_draw(state, primitive, __LINE__);
    (void)clut_size;
    clut_pixels = g_clut_shadow;
  }
  screen_primitive = primitive->type <= VITAMIPS_GE_PRIMITIVE_LINE_STRIP ||
                     primitive->type == VITAMIPS_GE_PRIMITIVE_SPRITES;
  projected_to_screen = screen_primitive && !layout.transformed_2d;
  flat_lit = 0;
  if (!screen_primitive && !layout.transformed_2d &&
      !state->raster.shade_smooth && state->raster.lighting_enabled &&
      !state->raster.clear_enabled) {
    uint32_t light;
    for (light = 0u; light < 4u; light++)
      if (state->lighting.light[light].enabled &&
          state->lighting.light[light].type != 0u)
        flat_lit = 1;
    if (flat_lit) {
      if (render_state != &draw_state)
        draw_state = *state;
      draw_state.raster.lighting_enabled = 0u;
      render_state = &draw_state;
    }
  }
  render_vertex_type = primitive->vertex_type;
  if (projected_to_screen)
    render_vertex_type |= VITAMIPS_GE_VTYPE_TRANSFORM_2D;
  /* Clear mode draws its colour straight, through any primitive. Its programs
     are 2D, so 3D triangles project here too. */
  clear_project = state->raster.clear_enabled && !layout.transformed_2d &&
      !screen_primitive;
  if (state->raster.clear_enabled) {
    if (render_state == state)
      draw_state = *state;
    draw_state.raster.texture_enabled = 0u;
    draw_state.raster.alpha_test_enabled = 0u;
    draw_state.raster.blend_enabled = 0u;
    draw_state.raster.lighting_enabled = 0u;
    draw_state.raster.fog_enabled = 0u;
    draw_state.raster.color_test_enabled = 0u;
    draw_state.raster.logic_enabled = 0u;
    draw_state.raster.dither_enabled = 0u;
    /* The pixel mask stays for a clear that writes colour. */
    if ((state->raster.clear_flags & VITAMIPS_GE_CLEAR_COLOR) == 0u)
      draw_state.raster.mask_rgb = 0u;
    draw_state.raster.cull_enabled = 0u;
    render_state = &draw_state;
    render_vertex_type |= VITAMIPS_GE_VTYPE_TRANSFORM_2D;
  }
  if (screen_primitive) {
    if (render_state == state)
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
      int already_lowered = 0;

      backend->chunk_count++;
      if (chunk.has_hub) {
        uint32_t value = indices ?
            read_index(indices, index_format, chunk.hub_source_index) :
            chunk.hub_source_index;
        if (primitive->canonical)
          expanded[local_count++] = primitive->canonical[value];
        else if (vitamips_ge_vertex_decode_state(
                     &layout, state, vertices + value * layout.stride,
                     &expanded[local_count++]) < 0)
          return reject_draw(state, primitive, __LINE__);
      }
      for (local = 0u; local < chunk.source_count; local++) {
        uint32_t source = chunk.source_start + local;
        uint32_t value =
            indices ? read_index(indices, index_format, source) : source;
        if (primitive->canonical)
          expanded[local_count++] = primitive->canonical[value];
        else if (vitamips_ge_vertex_decode_state(
                     &layout, state, vertices + value * layout.stride,
                     &expanded[local_count++]) < 0)
          return reject_draw(state, primitive, __LINE__);
      }
      lower_input = expanded;
      if (flat_lit) {
        uint32_t lit;
        for (lit = 0u; lit < local_count; lit++)
          vitamips_ge_light_vertex_color(state, &expanded[lit]);
      }
      if (clear_project) {
        if (vitamips_ge_project_to_screen(state, expanded, local_count,
                                          projected) < 0)
          return reject_draw(state, primitive, __LINE__);
        lower_input = projected;
      } else if (projected_to_screen) {
        uint32_t projected_count;
        uint32_t shade;
        if (!state->raster.clear_enabled)
          for (shade = 0u; shade < local_count; shade++)
            vitamips_ge_shade_screen_vertex(state, &expanded[shade]);
        if (vitamips_ge_clip_project_to_screen(
                state, primitive->type, expanded, local_count,
                projected, VITAMIPS_GE_MAX_PROJECTED_VERTICES,
                &local_primitive_type, &projected_count) < 0)
          return reject_draw(state, primitive, __LINE__);
        if (projected_count == 0u)
          continue;
        lower_input = projected;
        local_count = projected_count;
      } else if (!screen_primitive && !layout.transformed_2d &&
                 !state->raster.depth_clamp_enabled) {
        if (vitamips_ge_keep_triangles_in_range(
                state, primitive->type, expanded, local_count, lowered,
                VITAMIPS_GE_MAX_LOWERED_VERTICES, &lowered_count) < 0)
          return reject_draw(state, primitive, __LINE__);
        if (lowered_count == 0u)
          continue;
        lowered_type = VITAMIPS_GE_PRIMITIVE_TRIANGLES;
        already_lowered = 1;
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
      if (state->raster.antialias_enabled && !state->raster.clear_enabled &&
          (local_primitive_type == VITAMIPS_GE_PRIMITIVE_LINES ||
           local_primitive_type == VITAMIPS_GE_PRIMITIVE_LINE_STRIP)) {
        uint32_t segment;
        uint32_t advance =
            local_primitive_type == VITAMIPS_GE_PRIMITIVE_LINES ? 2u : 1u;
        for (segment = 0u; segment + 1u < local_count; segment += advance) {
          uint32_t points = vitamips_ge_antialias_line(
              &lower_input[segment], &lower_input[segment + 1u], g_aa_points,
              GE_AA_LINE_POINTS);
          uint32_t first;
          for (first = 0u; first < points; first += GE_AA_DRAW_POINTS) {
            uint32_t left = points - first;
            if (vitamips_ge_primitive_lower(
                    VITAMIPS_GE_PRIMITIVE_POINTS, 1, &g_aa_points[first],
                    left < GE_AA_DRAW_POINTS ? left : GE_AA_DRAW_POINTS, lowered,
                    VITAMIPS_GE_MAX_LOWERED_VERTICES, &lowered_type,
                    &lowered_count) < 0 ||
                vitamips_vita_gxm_ge_draw(
                    backend->gxm, lowered, lowered_count, render_vertex_type,
                    lowered_type, render_state, texture_pixels, clut_pixels,
                    frame_pixels, depth_pixels) < 0)
              return reject_draw(state, primitive, __LINE__);
          }
        }
        continue;
      }
      if (!already_lowered &&
          vitamips_ge_primitive_lower(
              local_primitive_type,
              screen_primitive || clear_project ? 1 : layout.transformed_2d,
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

/* CLOAD copies the palette into the GE's cache there and then; later writes to
   the source do nothing until the next CLOAD. */
static int load_clut(VitaMipsVitaGeGxm *backend, const VitaMipsGeState *state,
                     uint32_t blocks)
{
  uint32_t bytes = blocks * 32u;
  void *source = vitamips_vita_map_mips(backend->platform,
                                        state->texture.clut_address, bytes);
  if (!source)
    return -1;
  /* The palette may come from a surface the GPU is still drawing. */
  vitamips_vita_gxm_ge_flush_for_read(backend->gxm, source, bytes);
  vitamips_vita_cache_invalidate(source, bytes);
  memcpy(g_clut_shadow, source, bytes);
  return 0;
}

static uint32_t transfer_address(uint32_t low, uint32_t width)
{
  uint32_t address = ((width & 0x00ff0000u) << 8) | (low & 0x00ffffffu);
  /* libpspgu passes eDRAM relative to its window, as for FBP. */
  address = edram_relative(address);
  return address;
}

/* The bytes of one transfer row that runs past the end of eDRAM continue at its
   start, so a copy cannot walk into the guest RAM after it. */
static void wrapped_row(uint8_t *edram, uint32_t offset, uint8_t *row,
                        uint32_t bytes, int write)
{
  uint32_t first;
  offset &= VITAMIPS_GE_EDRAM_SIZE - 1u;
  first = VITAMIPS_GE_EDRAM_SIZE - offset;
  if (first > bytes)
    first = bytes;
  if (write) {
    memcpy(edram + offset, row, first);
    memcpy(edram, row + first, bytes - first);
  } else {
    memcpy(row, edram + offset, first);
    memcpy(row + first, edram, bytes - first);
  }
}

static int edram_overrun(uint32_t address, uint32_t bytes)
{
  uint32_t physical = address & 0x1fffffffu;
  return physical >= VITAMIPS_GE_EDRAM_PSP_ADDR &&
      physical < VITAMIPS_GE_EDRAM_PSP_ADDR + VITAMIPS_GE_EDRAM_SIZE &&
      bytes > VITAMIPS_GE_EDRAM_PSP_ADDR + VITAMIPS_GE_EDRAM_SIZE - physical;
}

static int run_transfer_wrapped(VitaMipsVitaGeGxm *backend, uint32_t src_address,
                                uint32_t src_stride, uint32_t src_x,
                                uint32_t src_y, uint32_t dst_address,
                                uint32_t dst_stride, uint32_t dst_x,
                                uint32_t dst_y, uint32_t width, uint32_t height,
                                uint32_t bpp)
{
  static uint8_t row[1024u * 4u];
  uint32_t bytes = width * bpp;
  uint32_t src_bytes = (src_y + height) * src_stride;
  uint32_t dst_bytes = (dst_y + height) * dst_stride;
  int src_wraps = edram_overrun(src_address, src_bytes);
  int dst_wraps = edram_overrun(dst_address, dst_bytes);
  uint8_t *edram = vitamips_vita_map_mips_uncached(
      backend->platform, VITAMIPS_GE_EDRAM_PSP_ADDR, VITAMIPS_GE_EDRAM_SIZE);
  uint8_t *source = src_wraps ? NULL : vitamips_vita_map_mips_uncached(
      backend->platform, src_address, src_bytes);
  uint8_t *destination = dst_wraps ? NULL : vitamips_vita_map_mips_uncached(
      backend->platform, dst_address, dst_bytes);
  uint32_t y;
  if (!edram || (!src_wraps && !source) || (!dst_wraps && !destination))
    return -1;
  vitamips_vita_gxm_ge_transfer_begin(backend->gxm);
  for (y = 0u; y < height; y++) {
    uint32_t in = (src_y + y) * src_stride + src_x * bpp;
    uint32_t out = (dst_y + y) * dst_stride + dst_x * bpp;
    if (src_wraps)
      wrapped_row(edram, (src_address & 0x1fffffffu) + in, row, bytes, 0);
    else
      memcpy(row, source + in, bytes);
    if (dst_wraps)
      wrapped_row(edram, (dst_address & 0x1fffffffu) + out, row, bytes, 1);
    else
      memcpy(destination + out, row, bytes);
  }
  return 0;
}

static int run_transfer(VitaMipsVitaGeGxm *backend,
                        const VitaMipsGeState *state,
                        const VitaMipsGePrimitive *primitive)
{
  const VitaMipsGeTransferState *t = &state->transfer;
  uint32_t bpp = primitive->transfer_32bit ? 4u : 2u;
  uint32_t src_stride = (t->src_width & 0x7f8u) * bpp;
  uint32_t dst_stride = (t->dst_width & 0x7f8u) * bpp;
  uint32_t src_x = t->src_pos & 0x3ffu;
  uint32_t src_y = (t->src_pos >> 10) & 0x3ffu;
  uint32_t dst_x = t->dst_pos & 0x3ffu;
  uint32_t dst_y = (t->dst_pos >> 10) & 0x3ffu;
  uint32_t width = (t->size & 0x3ffu) + 1u;
  uint32_t height = ((t->size >> 10) & 0x3ffu) + 1u;
  uint32_t src_bytes;
  uint32_t dst_bytes;
  uint32_t src_address = transfer_address(t->src, t->src_width);
  uint32_t dst_address = transfer_address(t->dst, t->dst_width);
  uint8_t *source;
  uint8_t *destination;

  if (src_stride == 0u || dst_stride == 0u)
    return reject_draw(state, primitive, __LINE__);
  src_bytes = (src_y + height) * src_stride;
  dst_bytes = (dst_y + height) * dst_stride;
  if (edram_overrun(src_address, src_bytes) ||
      edram_overrun(dst_address, dst_bytes)) {
    if (run_transfer_wrapped(backend, src_address, src_stride, src_x, src_y,
                             dst_address, dst_stride, dst_x, dst_y, width, height,
                             bpp) < 0)
      return reject_draw(state, primitive, __LINE__);
    return 0;
  }
  source = vitamips_vita_map_mips_uncached(backend->platform, src_address,
                                           src_bytes);
  destination = vitamips_vita_map_mips_uncached(backend->platform, dst_address,
                                                dst_bytes);
  if (!source || !destination)
    return reject_draw(state, primitive, __LINE__);
  return vitamips_vita_gxm_ge_transfer(
      backend->gxm,
      vitamips_vita_map_mips(backend->platform, src_address, src_bytes), source,
      src_stride, src_x, src_y,
      vitamips_vita_map_mips(backend->platform, dst_address, dst_bytes),
      destination, dst_stride, dst_x, dst_y, width, height, bpp);
}

static int test_bounding_box(VitaMipsVitaGeGxm *backend,
                             const VitaMipsGeState *state,
                             const VitaMipsGePrimitive *primitive)
{
  VitaMipsGeVertexLayout layout;
  const uint8_t *vertices;
  uint32_t index;
  uint32_t size;
  /* An unreadable box draws, as the safe side of a culling hint. */
  if (vitamips_ge_vertex_layout(primitive->vertex_type, &layout) < 0)
    return 1;
  size = primitive->count * layout.stride;
  vertices = vitamips_vita_map_mips(backend->platform,
                                    primitive->vertex_address, size);
  if (!vertices)
    return 1;
  vitamips_vita_cache_invalidate((void *)vertices, size);
  /* Boxes are eight points in practice; a bigger one just tests its start. */
  {
    VitaMipsGeVertex decoded[64];
    uint32_t count = primitive->count < 64u ? primitive->count : 64u;
    for (index = 0u; index < count; index++)
      if (vitamips_ge_vertex_decode_state(
              &layout, state, vertices + index * layout.stride,
              &decoded[index]) < 0)
        return 1;
    return vitamips_ge_bounding_box_visible(state, decoded, count);
  }
}

/* Grid storage for one curve; only the GE thread draws. */
#define PATCH_GRID_VERTICES 32768u
#define PATCH_CONTROL_POINTS (256u * 256u)
static VitaMipsGeVertex g_patch_grid[PATCH_GRID_VERTICES];
static VitaMipsGeVertex g_patch_row[2u * 1024u];

static int draw_patch(VitaMipsVitaGeGxm *backend, const VitaMipsGeState *state,
                      const VitaMipsGePrimitive *primitive)
{
  static VitaMipsGeVertex control[PATCH_CONTROL_POINTS];
  VitaMipsGeVertexLayout layout;
  VitaMipsGePrimitive emit;
  const uint8_t *vertices;
  const uint8_t *indices = NULL;
  uint32_t index_format = primitive->vertex_type & VITAMIPS_GE_VTYPE_INDEX_MASK;
  uint32_t total = (uint32_t)primitive->patch_u * primitive->patch_v;
  uint32_t maximum = total == 0u ? 0u : total - 1u;
  uint32_t nu;
  uint32_t nv;
  uint32_t row;
  uint32_t index;
  uint32_t size;
  int spline = primitive->type == VITAMIPS_GE_DRAW_SPLINE;

  if (total == 0u || total > PATCH_CONTROL_POINTS ||
      vitamips_ge_vertex_layout(primitive->vertex_type, &layout) < 0 ||
      layout.transformed_2d)
    return reject_draw(state, primitive, __LINE__);
  if (index_format != 0u) {
    size = total * (index_format == VITAMIPS_GE_VTYPE_INDEX_U8 ? 1u : 2u);
    indices = vitamips_vita_map_mips(backend->platform,
                                     primitive->index_address, size);
    if (!indices)
      return reject_draw(state, primitive, __LINE__);
    vitamips_vita_cache_invalidate((void *)indices, size);
    maximum = 0u;
    for (index = 0u; index < total; index++) {
      uint32_t value = read_index(indices, index_format, index);
      if (value > maximum)
        maximum = value;
    }
  }
  size = (maximum + 1u) * layout.stride;
  vertices = vitamips_vita_map_mips(backend->platform,
                                    primitive->vertex_address, size);
  if (!vertices)
    return reject_draw(state, primitive, __LINE__);
  vitamips_vita_cache_invalidate((void *)vertices, size);
  for (index = 0u; index < total; index++) {
    uint32_t value = indices ? read_index(indices, index_format, index) : index;
    if (vitamips_ge_vertex_decode_state(&layout, state,
                                        vertices + value * layout.stride,
                                        &control[index]) < 0)
      return reject_draw(state, primitive, __LINE__);
  }
  if (vitamips_ge_patch_grid(control, primitive->patch_u, primitive->patch_v,
                             spline, primitive->patch_utype,
                             primitive->patch_vtype, state->patch.division_u,
                             state->patch.division_v, layout.texture_size != 0u,
                             state->patch.facing, g_patch_grid,
                             PATCH_GRID_VERTICES, &nu, &nv) < 0)
    return reject_draw(state, primitive, __LINE__);

  memset(&emit, 0, sizeof(emit));
  /* The grid is canonical now: morph, weights and indices are spent. */
  emit.vertex_type = VITAMIPS_GE_VTYPE_TEXTURE_MASK |
      VITAMIPS_GE_VTYPE_COLOR_8888 | VITAMIPS_GE_VTYPE_NORMAL_MASK |
      VITAMIPS_GE_VTYPE_VERTEX_F32;
  if (state->patch.primitive == 2u) {
    /* Points: every grid vertex once. */
    emit.type = VITAMIPS_GE_PRIMITIVE_POINTS;
    emit.count = nu * nv;
    emit.canonical = g_patch_grid;
    return draw_primitive(backend, state, &emit);
  }
  if (nu > 1024u)
    return reject_draw(state, primitive, __LINE__);
  for (row = 0u; row + 1u < nv; row++) {
    uint32_t column;
    int result;
    if (state->patch.primitive == 1u) {
      /* Lines: the same edges a triangle grid would show. */
      emit.type = VITAMIPS_GE_PRIMITIVE_LINE_STRIP;
      emit.count = 0u;
      for (column = 0u; column < nu; column++) {
        g_patch_row[emit.count++] = g_patch_grid[row * nu + column];
        g_patch_row[emit.count++] = g_patch_grid[(row + 1u) * nu + column];
      }
    } else {
      emit.type = VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP;
      emit.count = 0u;
      for (column = 0u; column < nu; column++) {
        g_patch_row[emit.count++] = g_patch_grid[row * nu + column];
        g_patch_row[emit.count++] = g_patch_grid[(row + 1u) * nu + column];
      }
    }
    emit.canonical = g_patch_row;
    if ((result = draw_primitive(backend, state, &emit)) < 0)
      return result;
  }
  return 0;
}

int vitamips_vita_ge_gxm_draw(void *context, const VitaMipsGeState *state,
                              const VitaMipsGePrimitive *primitive)
{
  VitaMipsVitaGeGxm *backend = context;
  if (!backend || !backend->platform || !backend->gxm || !state || !primitive)
    return -1;
  switch (primitive->type) {
  case VITAMIPS_GE_DRAW_BEZIER:
  case VITAMIPS_GE_DRAW_SPLINE:
    return draw_patch(backend, state, primitive);
  case VITAMIPS_GE_DRAW_TRANSFER:
    return run_transfer(backend, state, primitive);
  case VITAMIPS_GE_DRAW_BOUNDING_BOX:
    return test_bounding_box(backend, state, primitive);
  case VITAMIPS_GE_DRAW_CLUT_LOAD:
    return load_clut(backend, state, primitive->count);
  default:
    return draw_primitive(backend, state, primitive);
  }
}
