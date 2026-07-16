#include <vitamips/arm/vita/ge_gxm.h>
#include <vitamips/ge_primitive.h>
#include <vitamips/ge_transform.h>
#include <vitamips/ge_vertex.h>

#include <stdint.h>
#include <string.h>

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));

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

static uint32_t texture_row_bytes(uint32_t pixels, uint32_t format)
{
  if (format <= 2u)
    return pixels <= UINT32_MAX / 2u ? pixels * 2u : 0u;
  if (format == 3u)
    return pixels <= UINT32_MAX / 4u ? pixels * 4u : 0u;
  if (format == 4u)
    return pixels <= UINT32_MAX - 1u ? (pixels + 1u) / 2u : 0u;
  if (format == 5u)
    return pixels;
  return 0u;
}

void vitamips_vita_ge_gxm_init(VitaMipsVitaGeGxm *backend,
                                VitaMipsVitaPlatform *platform,
                                VitaMipsVitaGxm *gxm)
{
  if (!backend)
    return;
  backend->platform = platform;
  backend->gxm = gxm;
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

int vitamips_vita_ge_gxm_draw(void *context,
                              const VitaMipsGeState *state,
                              const VitaMipsGePrimitive *primitive)
{
  VitaMipsVitaGeGxm *backend = context;
  VitaMipsGeVertex expanded[VITAMIPS_GE_MAX_PRIMITIVE_VERTICES];
  VitaMipsGeVertex projected[VITAMIPS_GE_MAX_PRIMITIVE_VERTICES];
  VitaMipsGeVertex lowered[VITAMIPS_GE_MAX_LOWERED_VERTICES];
  VitaMipsGeState draw_state;
  const VitaMipsGeVertex *lower_input;
  const VitaMipsGeState *render_state;
  VitaMipsGeVertexLayout layout;
  uint8_t *vertices;
  const void *indices;
  const void *texture_pixels;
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
  int result;

  if (!backend || !backend->platform || !backend->gxm || !state ||
      !primitive || primitive->count == 0u ||
      primitive->count > VITAMIPS_GE_MAX_PRIMITIVE_VERTICES)
    return -1;
  if (state->raster.clear_enabled) {
    VitaMipsGeVertexClear2D *clear_vertices;
    if (primitive->vertex_type != VITAMIPS_GE_VTYPE_CLEAR_2D ||
        primitive->type != 6u ||
        primitive->count > UINT32_MAX / sizeof(*clear_vertices))
      return -1;
    size = primitive->count * (uint32_t)sizeof(*clear_vertices);
    clear_vertices = vitamips_vita_map_mips(
        backend->platform, primitive->vertex_address, size);
    if (!clear_vertices)
      return -1;
    vitamips_vita_cache_invalidate(clear_vertices, size);
    result = vitamips_vita_gxm_ge_clear(
        backend->gxm, clear_vertices, primitive->count, &state->raster);
    sceClibPrintf("[VitaMips] GE clear: flags=%u count=%u result=%d "
                  "stage=%s\n", state->raster.clear_flags,
                  primitive->count, result,
                  vitamips_vita_gxm_last_stage(backend->gxm));
    return result;
  }
  index_format = primitive->vertex_type & VITAMIPS_GE_VTYPE_INDEX_MASK;
  if (vitamips_ge_vertex_layout(primitive->vertex_type, &layout) < 0 ||
      state->raster.lighting_enabled ||
      (state->raster.texture_enabled &&
       (layout.texture_size == 0u || !layout.transformed_2d ||
        state->texture.address[0] == 0u ||
        state->texture.buffer_width[0] == 0u ||
        state->texture.width[0] == 0u || state->texture.width[0] > 512u ||
        state->texture.height[0] == 0u || state->texture.height[0] > 512u ||
        state->texture.pixel_format > 5u ||
        state->texture.max_mip_level != 0u || state->texture.swizzled ||
        state->texture.min_filter > 1u || state->texture.mag_filter > 1u ||
        state->texture.wrap_u > 1u || state->texture.wrap_v > 1u ||
        (state->texture.function != 0u && state->texture.function != 3u))) ||
      (index_format != 0u && index_format != VITAMIPS_GE_VTYPE_INDEX_U8 &&
       index_format != VITAMIPS_GE_VTYPE_INDEX_U16) ||
      (index_format != 0u && primitive->index_address == 0u))
    return -1;

  maximum_index = primitive->count - 1u;
  indices = NULL;
  if (index_format != 0u) {
    size = primitive->count *
        (index_format == VITAMIPS_GE_VTYPE_INDEX_U8 ? 1u : 2u);
    indices = vitamips_vita_map_mips(
        backend->platform, primitive->index_address, size);
    if (!indices)
      return -1;
    vitamips_vita_cache_invalidate((void *)indices, size);
    maximum_index = 0u;
    for (index = 0; index < primitive->count; index++) {
      uint32_t value = read_index(indices, index_format, index);
      if (value > maximum_index)
        maximum_index = value;
    }
  }
  if (maximum_index > UINT32_MAX / layout.stride - 1u)
    return -1;
  size = (maximum_index + 1u) * layout.stride;
  vertices = vitamips_vita_map_mips(
      backend->platform, primitive->vertex_address, size);
  if (!vertices)
    return -1;
  vitamips_vita_cache_invalidate(vertices, size);
  texture_pixels = NULL;
  if (state->raster.texture_enabled) {
    uint32_t row_bytes = texture_row_bytes(
        state->texture.buffer_width[0], state->texture.pixel_format);
    uint32_t texture_size;
    if (row_bytes == 0u ||
        row_bytes > UINT32_MAX / state->texture.height[0])
      return -1;
    texture_size = row_bytes * state->texture.height[0];
    texture_pixels = vitamips_vita_map_mips(
        backend->platform, state->texture.address[0], texture_size);
    if (!texture_pixels)
      return -1;
    vitamips_vita_cache_invalidate((void *)texture_pixels, texture_size);
  }
  clut_pixels = NULL;
  if (state->raster.texture_enabled && state->texture.pixel_format >= 4u) {
    uint32_t entry_size = state->texture.clut_format == 3u ? 4u : 2u;
    uint32_t clut_size = state->texture.clut_blocks * 8u * entry_size;
    if (state->texture.clut_address == 0u ||
        state->texture.clut_blocks == 0u ||
        state->texture.clut_format > 3u || clut_size == 0u)
      return -1;
    clut_pixels = vitamips_vita_map_mips(
        backend->platform, state->texture.clut_address, clut_size);
    if (!clut_pixels)
      return -1;
    vitamips_vita_cache_invalidate((void *)clut_pixels, clut_size);
  }
  for (index = 0; index < primitive->count; index++) {
    uint32_t value = indices ? read_index(indices, index_format, index) : index;
    if (vitamips_ge_vertex_decode(
            &layout, vertices + value * layout.stride,
            &expanded[index]) < 0)
      return -1;
  }
  screen_primitive = primitive->type <= VITAMIPS_GE_PRIMITIVE_LINE_STRIP ||
                     primitive->type == VITAMIPS_GE_PRIMITIVE_SPRITES;
  projected_to_screen = screen_primitive && !layout.transformed_2d;
  lower_input = expanded;
  render_vertex_type = primitive->vertex_type;
  render_state = state;
  if (projected_to_screen) {
    if (vitamips_ge_project_to_screen(state, expanded, primitive->count,
                                      projected) < 0)
      return -1;
    lower_input = projected;
    render_vertex_type |= VITAMIPS_GE_VTYPE_TRANSFORM_2D;
  }
  if (screen_primitive) {
    draw_state = *state;
    draw_state.raster.cull_enabled = 0u;
    render_state = &draw_state;
  }
  if (vitamips_ge_primitive_lower(
          primitive->type, screen_primitive ? 1 : layout.transformed_2d,
          lower_input,
          primitive->count, lowered, VITAMIPS_GE_MAX_LOWERED_VERTICES,
          &lowered_type, &lowered_count) < 0)
    return -1;
  result = vitamips_vita_gxm_ge_draw(
      backend->gxm, lowered, lowered_count, render_vertex_type,
      lowered_type, render_state, texture_pixels, clut_pixels);
  sceClibPrintf("[VitaMips] GE draw: count=%u/%u type=%u/%u project=%d "
                "result=%d stage=%s\n", primitive->count, lowered_count,
                primitive->type, lowered_type, projected_to_screen, result,
                vitamips_vita_gxm_last_stage(backend->gxm));
  return result;
}
