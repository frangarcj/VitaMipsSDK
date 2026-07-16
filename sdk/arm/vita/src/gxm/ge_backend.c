#include <vitamips/arm/vita/ge_gxm.h>

#include <stdint.h>

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));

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
  VitaMipsGeVertexBasic2D expanded[96];
  VitaMipsGeVertexBasic2D *vertices;
  const void *indices;
  uint32_t index_format;
  uint32_t maximum_index;
  uint32_t index;
  uint32_t size;
  int result;

  if (!backend || !backend->platform || !backend->gxm || !state ||
      !primitive || primitive->count == 0u || primitive->count > 96u)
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
  if (((primitive->vertex_type & ~VITAMIPS_GE_VTYPE_INDEX_MASK) !=
           VITAMIPS_GE_VTYPE_BASIC_2D &&
       (primitive->vertex_type & ~VITAMIPS_GE_VTYPE_INDEX_MASK) !=
           VITAMIPS_GE_VTYPE_BASIC_3D) ||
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
      uint32_t value = index_format == VITAMIPS_GE_VTYPE_INDEX_U8 ?
          ((const uint8_t *)indices)[index] :
          ((const uint16_t *)indices)[index];
      if (value > maximum_index)
        maximum_index = value;
    }
  }
  if (maximum_index > UINT32_MAX / sizeof(*vertices) - 1u)
    return -1;
  size = (maximum_index + 1u) * (uint32_t)sizeof(*vertices);
  vertices = vitamips_vita_map_mips(
      backend->platform, primitive->vertex_address, size);
  if (!vertices)
    return -1;
  vitamips_vita_cache_invalidate(vertices, size);
  if (indices) {
    for (index = 0; index < primitive->count; index++) {
      uint32_t value = index_format == VITAMIPS_GE_VTYPE_INDEX_U8 ?
          ((const uint8_t *)indices)[index] :
          ((const uint16_t *)indices)[index];
      expanded[index] = vertices[value];
    }
    vertices = expanded;
  }
  result = vitamips_vita_gxm_ge_draw(
      backend->gxm, vertices, primitive->count, primitive->vertex_type,
      primitive->type, state);
  sceClibPrintf("[VitaMips] GE draw: count=%u type=%u result=%d stage=%s\n",
                primitive->count, primitive->type, result,
                vitamips_vita_gxm_last_stage(backend->gxm));
  return result;
}
