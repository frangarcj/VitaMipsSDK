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
  VitaMipsGeVertexBasic2D *vertices;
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
  if (primitive->vertex_type != VITAMIPS_GE_VTYPE_BASIC_2D ||
      primitive->count > UINT32_MAX / sizeof(*vertices))
    return -1;
  size = primitive->count * (uint32_t)sizeof(*vertices);
  vertices = vitamips_vita_map_mips(
      backend->platform, primitive->vertex_address, size);
  if (!vertices)
    return -1;
  vitamips_vita_cache_invalidate(vertices, size);
  result = vitamips_vita_gxm_ge_draw(
      backend->gxm, vertices, primitive->count, primitive->vertex_type,
      primitive->type, &state->raster);
  sceClibPrintf("[VitaMips] GE draw: count=%u type=%u result=%d stage=%s\n",
                primitive->count, primitive->type, result,
                vitamips_vita_gxm_last_stage(backend->gxm));
  return result;
}
