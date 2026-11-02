#include "gxm_internal.h"
#include "shader_disk_cache.h"

#include <stdlib.h>
#include <string.h>
#include <vitashark.h>

/* Scanout: the single 60Hz presenter for CPU-drawn PSP framebuffers. The
   real PSP display controller shows whatever sceDisplaySetFrameBuf points
   at, every vblank; this emulates that with one GPU quad sampling the
   framebuffer bytes zero-copy from shared CDRAM (strided linear texture,
   stride >= width - the direction GXM supports). Replaces the old CPU
   conversion blit, whose per-pixel cost forced 10Hz. */

static const char scanout_vertex_cg[] =
    "void main(float2 aPosition, float2 aTexCoord, "
    "float4 out vPosition : POSITION, float2 out vTexCoord : TEXCOORD0) { "
    "vPosition = float4(aPosition, 0.5f, 1.0f); "
    "vTexCoord = aTexCoord; }";

/* Framebuffer alpha is meaningless on scanout; force opaque. */
static const char scanout_fragment_cg[] =
    "float4 main(float2 vTexCoord : TEXCOORD0, "
    "uniform sampler2D uTexture) : COLOR { "
    "return float4(tex2D(uTexture, vTexCoord).rgb, 1.0f); }";

typedef struct VitaMipsScanoutVertex {
  float x;
  float y;
  float u;
  float v;
} VitaMipsScanoutVertex;

static SceGxmProgram *scanout_compile(const char *source, shark_type type)
{
  SceGxmProgram *compiled;
  SceGxmProgram *copy;
  uint32_t size = (uint32_t)strlen(source);
  compiled = shark_compile_shader_extended(source, &size, type,
                                           SHARK_OPT_SAFE, SHARK_DISABLE,
                                           SHARK_DISABLE, SHARK_DISABLE);
  if (!compiled || size == 0u)
    return NULL;
  copy = malloc(size);
  if (copy)
    memcpy(copy, compiled, size);
  shark_clear_output();
  if (!copy || sceGxmProgramCheck(copy) < 0) {
    free(copy);
    return NULL;
  }
  return copy;
}

/* Releases exactly what a single, still-incomplete scanout_init_locked()
   attempt allocated -- compiled shaders, patcher registration, the
   vertex/fragment programs and the mapped geometry buffer -- in reverse
   order, and resets every field it touches back to its pre-attempt state
   (NULL / -1) so a retried call (or a later vitamips_vita_gxm_destroy() of
   the whole device) starts clean instead of leaking or double-releasing.
   Mirrors the guarded-by-existence teardown style of
   vitamips_vita_gxm_destroy() and ge_init_rollback() in ge.c. */
static void scanout_init_rollback(VitaMipsVitaGxm *gxm)
{
  vitamips_vita_gxm_free(gxm->scanout_geometry_uid);
  gxm->scanout_geometry_uid = -1;
  gxm->scanout_vertices = NULL;
  gxm->scanout_indices = NULL;

  if (gxm->scanout_fragment_program) {
    sceGxmShaderPatcherReleaseFragmentProgram(gxm->patcher,
                                              gxm->scanout_fragment_program);
    gxm->scanout_fragment_program = NULL;
  }
  if (gxm->scanout_vertex_program) {
    sceGxmShaderPatcherReleaseVertexProgram(gxm->patcher,
                                            gxm->scanout_vertex_program);
    gxm->scanout_vertex_program = NULL;
  }
  if (gxm->scanout_fragment_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher,
                                        gxm->scanout_fragment_id);
  gxm->scanout_fragment_id = NULL;
  free(gxm->scanout_fragment_gxp);
  gxm->scanout_fragment_gxp = NULL;
  if (gxm->scanout_vertex_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher,
                                        gxm->scanout_vertex_id);
  gxm->scanout_vertex_id = NULL;
  free(gxm->scanout_vertex_gxp);
  gxm->scanout_vertex_gxp = NULL;
}

static int scanout_init_locked(VitaMipsVitaGxm *gxm)
{
  SceGxmVertexAttribute attributes[2];
  SceGxmVertexStream stream;
  const SceGxmProgramParameter *position;
  const SceGxmProgramParameter *coordinates;
  const SceGxmProgramParameter *sampler;
  VitaMipsScanoutVertex *vertices;
  uint16_t *indices;
  int result;

  if (gxm->scanout_initialized)
    return 0;

  /* Same on-disk cache as the GE fixed shaders (ge.c,
     ARCHITECTURE_PERFORMANCE_REVIEW.md P3): a warm cache skips vitaShaRK
     for these two as well. */
  gxm->scanout_vertex_gxp = vitamips_vita_shader_disk_cache_load(
      "scanout_vertex", scanout_vertex_cg);
  gxm->scanout_fragment_gxp = vitamips_vita_shader_disk_cache_load(
      "scanout_fragment", scanout_fragment_cg);

  if (!gxm->shark_initialized &&
      (!gxm->scanout_vertex_gxp || !gxm->scanout_fragment_gxp)) {
    result = shark_init(NULL);
    if (result < 0)
      result = shark_init("ur0:data/external/libshacccg.suprx");
    if (result < 0)
      return result;
    gxm->shark_initialized = 1;
  }
  if (gxm->shark_initialized)
    vitamips_vita_gxm_enable_shader_log();
  if (!gxm->scanout_vertex_gxp) {
    gxm->last_stage = "compile scanout Cg";
    gxm->scanout_vertex_gxp = scanout_compile(scanout_vertex_cg,
                                              SHARK_VERTEX_SHADER);
    vitamips_vita_shader_disk_cache_store(
        "scanout_vertex", scanout_vertex_cg, gxm->scanout_vertex_gxp);
  }
  if (!gxm->scanout_fragment_gxp) {
    gxm->last_stage = "compile scanout Cg";
    gxm->scanout_fragment_gxp = scanout_compile(scanout_fragment_cg,
                                                SHARK_FRAGMENT_SHADER);
    vitamips_vita_shader_disk_cache_store(
        "scanout_fragment", scanout_fragment_cg,
        gxm->scanout_fragment_gxp);
  }
  if (!gxm->scanout_vertex_gxp || !gxm->scanout_fragment_gxp) {
    result = -1;
    goto fail;
  }
  gxm->last_stage = "register scanout GXP";
  if ((result = sceGxmShaderPatcherRegisterProgram(
           gxm->patcher, gxm->scanout_vertex_gxp,
           &gxm->scanout_vertex_id)) < 0 ||
      (result = sceGxmShaderPatcherRegisterProgram(
           gxm->patcher, gxm->scanout_fragment_gxp,
           &gxm->scanout_fragment_id)) < 0)
    goto fail;
  position = sceGxmProgramFindParameterByName(gxm->scanout_vertex_gxp,
                                              "aPosition");
  coordinates = sceGxmProgramFindParameterByName(gxm->scanout_vertex_gxp,
                                                 "aTexCoord");
  sampler = sceGxmProgramFindParameterByName(gxm->scanout_fragment_gxp,
                                             "uTexture");
  if (!position || !coordinates || !sampler) {
    result = -1;
    goto fail;
  }
  gxm->scanout_sampler = sceGxmProgramParameterGetResourceIndex(sampler);

  memset(attributes, 0, sizeof(attributes));
  attributes[0].streamIndex = 0;
  attributes[0].offset = 0;
  attributes[0].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
  attributes[0].componentCount = 2;
  attributes[0].regIndex =
      (uint16_t)sceGxmProgramParameterGetResourceIndex(position);
  attributes[1].streamIndex = 0;
  attributes[1].offset = 8;
  attributes[1].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
  attributes[1].componentCount = 2;
  attributes[1].regIndex =
      (uint16_t)sceGxmProgramParameterGetResourceIndex(coordinates);
  memset(&stream, 0, sizeof(stream));
  stream.stride = sizeof(VitaMipsScanoutVertex);
  stream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
  gxm->last_stage = "create scanout programs";
  if ((result = sceGxmShaderPatcherCreateVertexProgram(
           gxm->patcher, gxm->scanout_vertex_id, attributes, 2, &stream, 1,
           &gxm->scanout_vertex_program)) < 0 ||
      (result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->scanout_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, NULL, gxm->scanout_vertex_gxp,
           &gxm->scanout_fragment_program)) < 0)
    goto fail;

  gxm->last_stage = "alloc scanout geometry";
  vertices = vitamips_vita_gxm_alloc(
      4u * sizeof(*vertices) + 8u * sizeof(uint16_t),
      SCE_GXM_MEMORY_ATTRIB_READ, &gxm->scanout_geometry_uid);
  if (!vertices) {
    result = -1;
    goto fail;
  }
  indices = (uint16_t *)(vertices + 4);
  /* Full-screen quad; texture row 0 (v=0) at the top of the panel. */
  vertices[0].x = -1.0f; vertices[0].y =  1.0f;
  vertices[0].u =  0.0f; vertices[0].v =  0.0f;
  vertices[1].x =  1.0f; vertices[1].y =  1.0f;
  vertices[1].u =  1.0f; vertices[1].v =  0.0f;
  vertices[2].x = -1.0f; vertices[2].y = -1.0f;
  vertices[2].u =  0.0f; vertices[2].v =  1.0f;
  vertices[3].x =  1.0f; vertices[3].y = -1.0f;
  vertices[3].u =  1.0f; vertices[3].v =  1.0f;
  indices[0] = 0; indices[1] = 1; indices[2] = 2;
  indices[3] = 2; indices[4] = 1; indices[5] = 3;
  gxm->scanout_vertices = vertices;
  gxm->scanout_indices = indices;
  gxm->scanout_initialized = 1;
  return 0;

fail:
  /* Undo exactly what this attempt allocated/registered so a retried
     scanout_init_locked() (or vitamips_vita_gxm_destroy() of the
     surrounding gxm) starts clean instead of leaking. */
  scanout_init_rollback(gxm);
  return result;
}

static SceGxmTextureFormat scanout_texture_format(uint32_t psp_format)
{
  switch (psp_format) {
    case 0u: return SCE_GXM_TEXTURE_FORMAT_U5U6U5_BGR;
    case 1u: return SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ABGR;
    case 2u: return SCE_GXM_TEXTURE_FORMAT_U4U4U4U4_ABGR;
    default: return SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
  }
}

static int scanout_locked(VitaMipsVitaGxm *gxm, const void *pixels,
                          uint32_t width, uint32_t height,
                          uint32_t stride_pixels, uint32_t pixel_format)
{
  SceGxmTexture texture;
  uint32_t bytes_per_pixel;
  int result;

  /* Never block the host loop: with every swapchain slot already queued,
     sceGxmDisplayQueueAddEntry would wait out a whole vsync, starving the
     1ms clock the MIPS paces itself with. Skip; next vblank retries. */
  if (vitamips_gxm_pending_flips >= (int)(VITAMIPS_GXM_BUFFER_COUNT - 1u))
    return 1;
#ifdef VITAMIPS_RAZOR
  /* A capture runs from one flip to the next, so a flip without GE work behind it
     would leave a capture holding only a scanout. */
  {
    static uint32_t last_scenes;
    if (gxm->ge_scene_count == last_scenes)
      return 1;
    last_scenes = gxm->ge_scene_count;
  }
#endif
  if (!gxm->initialized || !pixels || pixel_format > 3u ||
      stride_pixels < width || width == 0u || height == 0u ||
      width > VITAMIPS_GXM_WIDTH || height > VITAMIPS_GXM_HEIGHT ||
      ((uintptr_t)pixels & 3u) != 0u)
    return -1;
  if ((result = scanout_init_locked(gxm)) < 0)
    return result;
  bytes_per_pixel = pixel_format == 3u ? 4u : 2u;
  gxm->last_stage = "scanout texture";
  if ((result = sceGxmTextureInitLinearStrided(
           &texture, pixels, scanout_texture_format(pixel_format),
           width, height, stride_pixels * bytes_per_pixel)) < 0)
    return result;
  {
    /* Integer upscales (480x272 -> 960x544 is exactly 2x) are pixel
       perfect with point sampling; bilinear would only blur them. Keep
       bilinear for any non-integer geometry. */
    SceGxmTextureFilter filter =
        (VITAMIPS_GXM_WIDTH % width == 0u &&
         VITAMIPS_GXM_HEIGHT % height == 0u) ?
            SCE_GXM_TEXTURE_FILTER_POINT : SCE_GXM_TEXTURE_FILTER_LINEAR;
    sceGxmTextureSetMinFilter(&texture, filter);
    sceGxmTextureSetMagFilter(&texture, filter);
  }

  gxm->last_stage = "scanout beginScene";
  if ((result = sceGxmBeginScene(gxm->context, 0, gxm->target, NULL, NULL,
                                 gxm->display_sync[gxm->back],
                                 &gxm->surfaces[gxm->back],
                                 &gxm->depth_surface)) < 0)
    return result;
  /* Restore both the full-surface region clip and viewport before drawing
     the fullscreen quad. These are context state too: a guest list may end
     with a narrow scissor or a custom 3D viewport. */
  sceGxmSetDefaultRegionClipAndViewport(gxm->context,
                                        VITAMIPS_GXM_WIDTH - 1u,
                                        VITAMIPS_GXM_HEIGHT - 1u);
  sceGxmSetFrontDepthFunc(gxm->context, SCE_GXM_DEPTH_FUNC_ALWAYS);
  sceGxmSetBackDepthFunc(gxm->context, SCE_GXM_DEPTH_FUNC_ALWAYS);
  sceGxmSetFrontDepthWriteEnable(gxm->context, SCE_GXM_DEPTH_WRITE_DISABLED);
  sceGxmSetBackDepthWriteEnable(gxm->context, SCE_GXM_DEPTH_WRITE_DISABLED);
  /* GXM raster state is per-context and the GE emitter leaves the guest's
     last state behind (ge.c sets stencil/cull per draw). A list ending with
     stencil test EQUAL(1) - e.g. 34-gu-stencil - would stencil-reject this
     whole quad against the scanout surface's unrelated stencil contents and
     present pure black. Pin every piece of state the quad depends on. */
  sceGxmSetFrontStencilFunc(gxm->context, SCE_GXM_STENCIL_FUNC_ALWAYS,
                            SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                            SCE_GXM_STENCIL_OP_KEEP, 0, 0);
  sceGxmSetBackStencilFunc(gxm->context, SCE_GXM_STENCIL_FUNC_ALWAYS,
                           SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                           SCE_GXM_STENCIL_OP_KEEP, 0, 0);
  sceGxmSetCullMode(gxm->context, SCE_GXM_CULL_NONE);
  sceGxmSetVertexProgram(gxm->context, gxm->scanout_vertex_program);
  sceGxmSetFragmentProgram(gxm->context, gxm->scanout_fragment_program);
  sceGxmSetVertexStream(gxm->context, 0, gxm->scanout_vertices);
  if ((result = sceGxmSetFragmentTexture(gxm->context, gxm->scanout_sampler,
                                         &texture)) < 0) {
    sceGxmEndScene(gxm->context, NULL, NULL);
    return result;
  }
  gxm->last_stage = "scanout draw";
  result = sceGxmDraw(gxm->context, SCE_GXM_PRIMITIVE_TRIANGLES,
                      SCE_GXM_INDEX_FORMAT_U16, gxm->scanout_indices, 6);
  if (result < 0) {
    sceGxmEndScene(gxm->context, NULL, NULL);
    return result;
  }
  gxm->last_stage = "scanout endScene";
  if ((result = sceGxmEndScene(gxm->context, NULL, NULL)) < 0)
    return result;
  result = vitamips_vita_gxm_present_locked(gxm, "scanout complete");
  if (result >= 0)
    gxm->scanout_presents++;
  return result;
}

int vitamips_vita_gxm_scanout_memory(VitaMipsVitaGxm *gxm, const void *pixels,
                                     uint32_t width, uint32_t height,
                                     uint32_t stride_pixels,
                                     uint32_t pixel_format)
{
  int result;
  if (!gxm)
    return -1;
  /* Non-blocking: a GE list can hold this mutex through a whole decode plus
     draw callbacks (CDRAM cache maintenance, vertex conversion, texture
     staging, GXM emission). Blocking here would stall the host tick's clock
     publication, input polling and log drain for the full decode duration.
     Skip this vblank instead -- a pure counter bump, no dirty/front/back
     state touched -- and let the next tick retry. */
  if (vitamips_vita_gxm_try_lock(gxm) < 0) {
    gxm->scanout_skips++;
    return 2;
  }
  result = scanout_locked(gxm, pixels, width, height, stride_pixels,
                          pixel_format);
  vitamips_vita_gxm_unlock(gxm);
  return result;
}

int vitamips_vita_gxm_scanout_retry(VitaMipsVitaGxm *gxm, const void *pixels,
                                    uint32_t width, uint32_t height,
                                    uint32_t stride_pixels,
                                    uint32_t pixel_format)
{
  int result;
  if (!gxm)
    return -1;
  if (vitamips_vita_gxm_try_lock(gxm) < 0)
    return 2;
  gxm->scanout_retries++;
  result = scanout_locked(gxm, pixels, width, height, stride_pixels,
                          pixel_format);
  vitamips_vita_gxm_unlock(gxm);
  return result;
}

uint32_t vitamips_vita_gxm_scanout_retries(const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->scanout_retries : 0u;
}

uint32_t vitamips_vita_gxm_scanout_skips(const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->scanout_skips : 0u;
}

uint32_t vitamips_vita_gxm_scanout_presents(const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->scanout_presents : 0u;
}
