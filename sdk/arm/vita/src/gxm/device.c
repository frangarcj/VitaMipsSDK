#include "gxm_internal.h"

#include <psp2/display.h>
#include <psp2/kernel/sysmem.h>

#include <stdlib.h>
#include <string.h>
#include <vitashark.h>

#ifdef VITAMIPS_GE_FORMAT_PROBE
extern int sceClibPrintf(const char *format, ...);
#endif

#define PATCHER_BUFFER_SIZE (256 * 1024)
#define PATCHER_USSE_SIZE (256 * 1024)

extern const SceGxmProgram _binary_shaders_clear_v_gxp_start;
extern const SceGxmProgram _binary_shaders_clear_f_gxp_start;

/* Runs on the GXM display-queue thread once the GPU finishes the scene the
   entry's sync object guards (beginScene's fragmentSyncObject). Flips to the
   buffer base carried in the entry data, paced to vblank — the same
   queue-driven present ScePspemu uses (reversed FUN_810144d0). */
static void display_flip_callback(const void *data)
{
  SceDisplayFrameBuf fb;
  memset(&fb, 0, sizeof(fb));
  fb.size = sizeof(fb);
  fb.base = (void *)(uintptr_t)(*(const uint32_t *)data);
  fb.pitch = VITAMIPS_GXM_STRIDE;
  fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
  fb.width = VITAMIPS_GXM_WIDTH;
  fb.height = VITAMIPS_GXM_HEIGHT;
  sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
  sceDisplayWaitVblankStart();
  __sync_fetch_and_sub(&vitamips_gxm_pending_flips, 1);
}
static void *host_alloc(void *u, SceSize s) { (void)u; return malloc(s); }
static void host_free(void *u, void *m) { (void)u; free(m); }

/* GXM-mapped LPDDR scratch (ring buffers, geometry, usse). */
static void *mapped_alloc(SceUInt32 size, SceUInt32 attributes, SceUID *uid) {
  void *base = NULL;
  size = (size + 0xfffU) & ~0xfffU;
  *uid = sceKernelAllocMemBlock("VitaMipsScreenGxm",
                                SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size,
                                NULL);
  if (*uid < 0 || sceKernelGetMemBlockBase(*uid, &base) < 0)
    return NULL;
#ifdef VITAMIPS_RAZOR
  vitamips_razor_register(base, size);
#endif
  if (sceGxmMapMemory(base, size, attributes) < 0) {
    sceKernelFreeMemBlock(*uid);
    *uid = -1;
    return NULL;
  }
  memset(base, 0, size);
  return base;
}

void *vitamips_vita_gxm_alloc(uint32_t size, uint32_t attributes,
                              SceUID *uid)
{
  return mapped_alloc(size, attributes, uid);
}

/* The scanned-out framebuffer must live in CDRAM, like the original launcher. */
static void *framebuffer_alloc(SceUID *uid) {
  void *base = NULL;
  SceUInt32 size = (VITAMIPS_GXM_FRAMEBUFFER_BYTES + 0x3ffffU) & ~0x3ffffU; /* 256 KiB aligned */
  *uid = sceKernelAllocMemBlock("VitaMipsScreenFb",
                                SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, size,
                                NULL);
  if (*uid < 0 || sceKernelGetMemBlockBase(*uid, &base) < 0)
    return NULL;
  if (sceGxmMapMemory(base, size,
                      SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE) <
      0) {
    sceKernelFreeMemBlock(*uid);
    *uid = -1;
    return NULL;
  }
  memset(base, 0, size);
  return base;
}

static void mapped_free(SceUID uid) {
  void *base = NULL;
  if (uid < 0 || sceKernelGetMemBlockBase(uid, &base) < 0)
    return;
  sceGxmUnmapMemory(base);
  sceKernelFreeMemBlock(uid);
}

void vitamips_vita_gxm_free(SceUID uid)
{
  mapped_free(uid);
}

static void *fragment_usse_alloc(SceUInt32 size, SceUID *uid,
                                 SceUInt32 *offset) {
  void *base = NULL;
  size = (size + 0xfffU) & ~0xfffU;
  *uid = sceKernelAllocMemBlock("VitaMipsFragmentUsse",
                                SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size,
                                NULL);
  if (*uid < 0 || sceKernelGetMemBlockBase(*uid, &base) < 0)
    return NULL;
  if (sceGxmMapFragmentUsseMemory(base, size, offset) < 0) {
    sceKernelFreeMemBlock(*uid);
    *uid = -1;
    return NULL;
  }
  return base;
}

static void *vertex_usse_alloc(SceUInt32 size, SceUID *uid, SceUInt32 *offset) {
  void *base = NULL;
  size = (size + 0xfffU) & ~0xfffU;
  *uid = sceKernelAllocMemBlock("VitaMipsVertexUsse",
                                SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size,
                                NULL);
  if (*uid < 0 || sceKernelGetMemBlockBase(*uid, &base) < 0)
    return NULL;
  if (sceGxmMapVertexUsseMemory(base, size, offset) < 0) {
    sceKernelFreeMemBlock(*uid);
    *uid = -1;
    return NULL;
  }
  return base;
}


int vitamips_vita_gxm_create(VitaMipsVitaGxm **out) {
  VitaMipsVitaGxm *gxm;
  SceGxmInitializeParams init;
  SceGxmContextParams context;
  SceGxmRenderTargetParams target;
  SceGxmShaderPatcherParams patcher;
  SceGxmVertexAttribute attribute;
  SceGxmVertexStream stream;
  const SceGxmProgramParameter *position;
  SceUInt32 fragment_usse_offset;
  SceUInt32 patcher_vertex_offset;
  SceUInt32 patcher_fragment_offset;
  void *vdm;
  void *vertex_ring;
  void *fragment_ring;
  void *patcher_buffer;
  int res;

  if (!out)
    return -1;
  *out = NULL;
  gxm = calloc(1, sizeof(*gxm));
  if (!gxm)
    return -1;
  /* Every UID defaults to -1 (0 is a legal SceUID) before anything is
     attempted, so vitamips_vita_gxm_destroy() can tell "never created" from
     "created" for any resource regardless of where create() fails. */
  gxm->mutex = -1;
  gxm->vdm_uid = gxm->vertex_ring_uid = gxm->fragment_ring_uid = -1;
  gxm->fragment_usse_uid = gxm->patcher_uid = -1;
  gxm->patcher_vertex_usse_uid = gxm->patcher_fragment_usse_uid = -1;
  {
    uint32_t i;
    for (i = 0; i < VITAMIPS_GXM_BUFFER_COUNT; i++)
      gxm->framebuffer_uids[i] = -1;
  }
  gxm->depth_uid = gxm->stencil_uid = -1;
  gxm->vertex_uid = gxm->index_uid = -1;
  gxm->ge_vertex_uid = gxm->ge_texture_uid = gxm->ge_dither_uid = -1;
  gxm->scanout_geometry_uid = -1;
  gxm->psp_depth_uid = gxm->psp_stencil_uid = -1;
  gxm->ext_depth_uid = gxm->ext_stencil_uid = -1;

  gxm->last_stage = "sceKernelCreateMutex";
  gxm->mutex = sceKernelCreateMutex("VitaMipsGxm", 0, 0, NULL);
  if (gxm->mutex < 0) {
    res = gxm->mutex;
    goto fail;
  }

  memset(&init, 0, sizeof(init));
  /* UBC/DXT and the rest of Vita's extended texture formats require this
   * capability to be selected before sceGxmInitialize. */
  init.flags = SCE_GXM_INITIALIZE_FLAG_EXTENDED_FORMAT;
  init.displayQueueMaxPendingCount = VITAMIPS_GXM_BUFFER_COUNT - 1u;
  init.displayQueueCallback = display_flip_callback;
  init.displayQueueCallbackDataSize = sizeof(uint32_t);
  init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
  gxm->last_stage = "sceGxmVshInitialize";
#ifdef VITAMIPS_RAZOR
  vitamips_razor_init();
#endif
  if ((res = sceGxmVshInitialize(&init)) < 0)
    goto fail;
  gxm->vsh_initialized = 1;

  gxm->context_host = malloc(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);
  vdm = mapped_alloc(SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE,
                     SCE_GXM_MEMORY_ATTRIB_READ, &gxm->vdm_uid);
  vertex_ring = mapped_alloc(SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE,
                             SCE_GXM_MEMORY_ATTRIB_READ, &gxm->vertex_ring_uid);
  fragment_ring = mapped_alloc(SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE,
                               SCE_GXM_MEMORY_ATTRIB_READ, &gxm->fragment_ring_uid);
  gxm->fragment_usse = fragment_usse_alloc(
      SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE, &gxm->fragment_usse_uid,
      &fragment_usse_offset);
  if (!gxm->context_host || !vdm || !vertex_ring || !fragment_ring ||
      !gxm->fragment_usse) {
    res = -1;
    goto fail;
  }

  memset(&context, 0, sizeof(context));
  context.hostMem = gxm->context_host;
  context.hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
  context.vdmRingBufferMem = vdm;
  context.vdmRingBufferMemSize = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
  context.vertexRingBufferMem = vertex_ring;
  context.vertexRingBufferMemSize = SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE;
  context.fragmentRingBufferMem = fragment_ring;
  context.fragmentRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE;
  context.fragmentUsseRingBufferMem = gxm->fragment_usse;
  context.fragmentUsseRingBufferMemSize =
      SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE;
  context.fragmentUsseRingBufferOffset = fragment_usse_offset;
  gxm->last_stage = "sceGxmCreateContext";
  if ((res = sceGxmCreateContext(&context, &gxm->context)) < 0)
    goto fail;

  memset(&target, 0, sizeof(target));
  target.width = VITAMIPS_GXM_WIDTH;
  target.height = VITAMIPS_GXM_HEIGHT;
  target.scenesPerFrame = 1;
  target.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
  target.driverMemBlock = -1;
  gxm->last_stage = "sceGxmCreateRenderTarget";
  if ((res = sceGxmCreateRenderTarget(&target, &gxm->target)) < 0)
    goto fail;

  {
    uint32_t i;
    for (i = 0; i < VITAMIPS_GXM_BUFFER_COUNT; i++) {
      gxm->last_stage = "framebuffer_alloc";
      gxm->framebuffers[i] = framebuffer_alloc(&gxm->framebuffer_uids[i]);
      if (!gxm->framebuffers[i]) {
        res = -1;
        goto fail;
      }
      gxm->last_stage = "sceGxmSyncObjectCreate";
      if ((res = sceGxmSyncObjectCreate(&gxm->display_sync[i])) < 0)
        goto fail;
      gxm->last_stage = "sceGxmColorSurfaceInit";
      if ((res = sceGxmColorSurfaceInit(
               &gxm->surfaces[i], SCE_GXM_COLOR_FORMAT_A8B8G8R8,
               SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
               SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, VITAMIPS_GXM_WIDTH,
               VITAMIPS_GXM_HEIGHT, VITAMIPS_GXM_STRIDE,
               gxm->framebuffers[i])) < 0)
        goto fail;
    }
  }
  gxm->back = 0;
  gxm->front = VITAMIPS_GXM_BUFFER_COUNT - 1u;
  {
    void *depth = mapped_alloc(VITAMIPS_GXM_WIDTH * VITAMIPS_GXM_HEIGHT * 4,
                               SCE_GXM_MEMORY_ATTRIB_READ |
                                   SCE_GXM_MEMORY_ATTRIB_WRITE,
                               &gxm->depth_uid);
    void *stencil = mapped_alloc(VITAMIPS_GXM_WIDTH * VITAMIPS_GXM_HEIGHT * 4,
                                 SCE_GXM_MEMORY_ATTRIB_READ |
                                     SCE_GXM_MEMORY_ATTRIB_WRITE,
                                 &gxm->stencil_uid);
    if (!depth || !stencil) {
      res = -1;
      goto fail;
    }
    if ((res = sceGxmDepthStencilSurfaceInit(
             &gxm->depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
             SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, VITAMIPS_GXM_STRIDE, depth,
             stencil)) < 0)
      goto fail;
    /* PSP depth/stencil is persistent memory: contents survive every list
       segmentation (stall/resume, target switch, arena rotation). Without
       force load/store GXM discards tile depth at each scene boundary, so
       any depth-tested draw after a mid-list scene break rendered against
       undefined depth. */
    sceGxmDepthStencilSurfaceSetForceLoadMode(
        &gxm->depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(
        &gxm->depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
  }

  patcher_buffer = mapped_alloc(PATCHER_BUFFER_SIZE,
                                SCE_GXM_MEMORY_ATTRIB_READ |
                                    SCE_GXM_MEMORY_ATTRIB_WRITE,
                                &gxm->patcher_uid);
  gxm->patcher_vertex_usse = vertex_usse_alloc(
      PATCHER_USSE_SIZE, &gxm->patcher_vertex_usse_uid, &patcher_vertex_offset);
  gxm->patcher_fragment_usse = fragment_usse_alloc(
      PATCHER_USSE_SIZE, &gxm->patcher_fragment_usse_uid, &patcher_fragment_offset);
  if (!patcher_buffer || !gxm->patcher_vertex_usse || !gxm->patcher_fragment_usse) {
    res = -1;
    goto fail;
  }
  memset(&patcher, 0, sizeof(patcher));
  patcher.hostAllocCallback = host_alloc;
  patcher.hostFreeCallback = host_free;
  patcher.bufferMem = patcher_buffer;
  patcher.bufferMemSize = PATCHER_BUFFER_SIZE;
  patcher.vertexUsseMem = gxm->patcher_vertex_usse;
  patcher.vertexUsseMemSize = PATCHER_USSE_SIZE;
  patcher.vertexUsseOffset = patcher_vertex_offset;
  patcher.fragmentUsseMem = gxm->patcher_fragment_usse;
  patcher.fragmentUsseMemSize = PATCHER_USSE_SIZE;
  patcher.fragmentUsseOffset = patcher_fragment_offset;
  gxm->last_stage = "sceGxmShaderPatcherCreate";
  if ((res = sceGxmShaderPatcherCreate(&patcher, &gxm->patcher)) < 0)
    goto fail;
  if ((res = sceGxmShaderPatcherRegisterProgram(
           gxm->patcher, &_binary_shaders_clear_v_gxp_start, &gxm->vertex_id)) < 0)
    goto fail;
  if ((res = sceGxmShaderPatcherRegisterProgram(
           gxm->patcher, &_binary_shaders_clear_f_gxp_start, &gxm->fragment_id)) < 0)
    goto fail;

  position = sceGxmProgramFindParameterByName(
      &_binary_shaders_clear_v_gxp_start, "aPosition");
  gxm->color_parameter = sceGxmProgramFindParameterByName(
      &_binary_shaders_clear_f_gxp_start, "uClearColor");
  if (!position || !gxm->color_parameter) {
    res = -1;
    goto fail;
  }
  memset(&attribute, 0, sizeof(attribute));
  attribute.streamIndex = 0;
  attribute.offset = 0;
  attribute.format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
  attribute.componentCount = 2;
  attribute.regIndex = sceGxmProgramParameterGetResourceIndex(position);
  memset(&stream, 0, sizeof(stream));
  stream.stride = sizeof(VitaMipsGxmLegacyVertex);
  stream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
  gxm->last_stage = "sceGxmShaderPatcherCreateVertexProgram";
  if ((res = sceGxmShaderPatcherCreateVertexProgram(
           gxm->patcher, gxm->vertex_id, &attribute, 1, &stream, 1,
           &gxm->vertex_program)) < 0)
    goto fail;
  gxm->last_stage = "sceGxmShaderPatcherCreateFragmentProgram";
  if ((res = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->fragment_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, NULL,
           &_binary_shaders_clear_v_gxp_start, &gxm->fragment_program)) < 0)
    goto fail;

  gxm->vertices = mapped_alloc(VITAMIPS_GXM_TOTAL_LEGACY_VERTICES * sizeof(VitaMipsGxmLegacyVertex),
                            SCE_GXM_MEMORY_ATTRIB_READ, &gxm->vertex_uid);
  gxm->indices = mapped_alloc(VITAMIPS_GXM_INDEX_CAPACITY * sizeof(uint16_t),
                           SCE_GXM_MEMORY_ATTRIB_READ, &gxm->index_uid);
  if (!gxm->vertices || !gxm->indices) {
    res = -1;
    goto fail;
  }
  /* Fullscreen background triangle (clip space). */
  gxm->vertices[0] = (VitaMipsGxmLegacyVertex){-1.0f, -1.0f};
  gxm->vertices[1] = (VitaMipsGxmLegacyVertex){3.0f, -1.0f};
  gxm->vertices[2] = (VitaMipsGxmLegacyVertex){-1.0f, 3.0f};
  /* Centered triangle, apex up — default when no draw list has arrived yet. */
  gxm->vertices[3] = (VitaMipsGxmLegacyVertex){0.0f, 0.6f};
  gxm->vertices[4] = (VitaMipsGxmLegacyVertex){-0.55f, -0.5f};
  gxm->vertices[5] = (VitaMipsGxmLegacyVertex){0.55f, -0.5f};
  {
    uint32_t i;
    for (i = 0; i < VITAMIPS_GXM_INDEX_CAPACITY; i++)
      gxm->indices[i] = (uint16_t)i;
  }

  gxm->initialized = 1;
  gxm->last_stage = "init complete";
  *out = gxm;
  return 0;

fail:
  /* destroy() tears down exactly the subset of "gxm" that was actually
     built (every field defaults to NULL/-1/0, so each teardown step is
     individually guarded), balances sceGxmVshInitialize() if it ran, and
     frees "gxm" itself -- so a second create()/destroy() cycle after this
     one starts from a clean slate instead of leaking or re-failing
     sceGxmVshInitialize(). */
  vitamips_vita_gxm_destroy(gxm);
  return res;
}

/* Safe to call on any state "gxm" can be in, including a partially built
   object handed back by a failed vitamips_vita_gxm_create(): every field
   defaults to NULL/-1/0 (calloc plus the explicit -1 UID init in create()),
   and every teardown step below is individually guarded on the resource it
   releases actually existing, in the reverse order create() builds them.
   This lets create()'s fail path call destroy() directly instead of needing
   its own parallel unwind logic, and lets a second create()/destroy() cycle
   start clean after any single failure. */
void vitamips_vita_gxm_destroy(VitaMipsVitaGxm *gxm) {
  void *base;
  uint32_t index;
  if (!gxm)
    return;
  if (gxm->context)
    sceGxmFinish(gxm->context);
  for (index = 0u; index < VITAMIPS_GXM_GE_BLEND_CACHE_ENTRIES; index++)
    if (gxm->ge_blend_cache[index].valid)
      sceGxmShaderPatcherReleaseFragmentProgram(
          gxm->patcher, gxm->ge_blend_cache[index].program);
  if (gxm->ge_texture_alpha_fragment_3d_program)
    sceGxmShaderPatcherReleaseFragmentProgram(
        gxm->patcher, gxm->ge_texture_alpha_fragment_3d_program);
  if (gxm->ge_texture_alpha_fragment_program)
    sceGxmShaderPatcherReleaseFragmentProgram(
        gxm->patcher, gxm->ge_texture_alpha_fragment_program);
  if (gxm->ge_texture_fragment_3d_program)
    sceGxmShaderPatcherReleaseFragmentProgram(
        gxm->patcher, gxm->ge_texture_fragment_3d_program);
  if (gxm->ge_texture_fragment_program)
    sceGxmShaderPatcherReleaseFragmentProgram(
        gxm->patcher, gxm->ge_texture_fragment_program);
  if (gxm->ge_texture_vertex_program)
    sceGxmShaderPatcherReleaseVertexProgram(
        gxm->patcher, gxm->ge_texture_vertex_program);
  if (gxm->ge_texture_vertex_3d_program)
    sceGxmShaderPatcherReleaseVertexProgram(
        gxm->patcher, gxm->ge_texture_vertex_3d_program);
  if (gxm->ge_fragment_program)
    sceGxmShaderPatcherReleaseFragmentProgram(gxm->patcher,
                                              gxm->ge_fragment_program);
  if (gxm->ge_alpha_fragment_program)
    sceGxmShaderPatcherReleaseFragmentProgram(
        gxm->patcher, gxm->ge_alpha_fragment_program);
  if (gxm->ge_alpha_fragment_3d_program)
    sceGxmShaderPatcherReleaseFragmentProgram(
        gxm->patcher, gxm->ge_alpha_fragment_3d_program);
  if (gxm->ge_fragment_3d_program)
    sceGxmShaderPatcherReleaseFragmentProgram(gxm->patcher,
                                              gxm->ge_fragment_3d_program);
  if (gxm->ge_fragment_no_color_program)
    sceGxmShaderPatcherReleaseFragmentProgram(
        gxm->patcher, gxm->ge_fragment_no_color_program);
  if (gxm->ge_vertex_program)
    sceGxmShaderPatcherReleaseVertexProgram(gxm->patcher, gxm->ge_vertex_program);
  if (gxm->ge_vertex_3d_program)
    sceGxmShaderPatcherReleaseVertexProgram(gxm->patcher,
                                            gxm->ge_vertex_3d_program);
  if (gxm->ge_texture_fragment_gxp)
    sceGxmShaderPatcherUnregisterProgram(
        gxm->patcher, gxm->ge_texture_fragment_id);
  if (gxm->ge_texture_alpha_fragment_gxp)
    sceGxmShaderPatcherUnregisterProgram(
        gxm->patcher, gxm->ge_texture_alpha_fragment_id);
  if (gxm->ge_texture_vertex_gxp)
    sceGxmShaderPatcherUnregisterProgram(
        gxm->patcher, gxm->ge_texture_vertex_id);
  if (gxm->ge_texture_vertex_3d_gxp)
    sceGxmShaderPatcherUnregisterProgram(
        gxm->patcher, gxm->ge_texture_vertex_3d_id);
  if (gxm->ge_fragment_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher, gxm->ge_fragment_id);
  if (gxm->ge_alpha_fragment_gxp)
    sceGxmShaderPatcherUnregisterProgram(
        gxm->patcher, gxm->ge_alpha_fragment_id);
  if (gxm->ge_vertex_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher, gxm->ge_vertex_id);
  if (gxm->ge_vertex_3d_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher, gxm->ge_vertex_3d_id);
  if (gxm->scanout_vertex_program)
    sceGxmShaderPatcherReleaseVertexProgram(gxm->patcher,
                                            gxm->scanout_vertex_program);
  if (gxm->scanout_fragment_program)
    sceGxmShaderPatcherReleaseFragmentProgram(
        gxm->patcher, gxm->scanout_fragment_program);
  if (gxm->scanout_vertex_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher,
                                         gxm->scanout_vertex_id);
  if (gxm->scanout_fragment_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher,
                                         gxm->scanout_fragment_id);
  if (gxm->fragment_program)
    sceGxmShaderPatcherReleaseFragmentProgram(gxm->patcher,
                                              gxm->fragment_program);
  if (gxm->vertex_program)
    sceGxmShaderPatcherReleaseVertexProgram(gxm->patcher, gxm->vertex_program);
  if (gxm->fragment_id)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher, gxm->fragment_id);
  if (gxm->vertex_id)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher, gxm->vertex_id);
  if (gxm->patcher)
    sceGxmShaderPatcherDestroy(gxm->patcher);
  if (gxm->patcher_fragment_usse_uid >= 0 &&
      sceKernelGetMemBlockBase(gxm->patcher_fragment_usse_uid, &base) >= 0) {
    sceGxmUnmapFragmentUsseMemory(base);
    sceKernelFreeMemBlock(gxm->patcher_fragment_usse_uid);
  }
  if (gxm->patcher_vertex_usse_uid >= 0 &&
      sceKernelGetMemBlockBase(gxm->patcher_vertex_usse_uid, &base) >= 0) {
    sceGxmUnmapVertexUsseMemory(base);
    sceKernelFreeMemBlock(gxm->patcher_vertex_usse_uid);
  }
  mapped_free(gxm->patcher_uid);
  mapped_free(gxm->index_uid);
  mapped_free(gxm->vertex_uid);
  mapped_free(gxm->ge_vertex_uid);
  mapped_free(gxm->ge_texture_uid);
  mapped_free(gxm->ge_dither_uid);
  if (gxm->display_sync[0] || gxm->display_sync[1]) {
    uint32_t i;
    /* Drain pending flips before the framebuffers they reference are freed. */
    sceGxmDisplayQueueFinish();
    for (i = 0; i < VITAMIPS_GXM_BUFFER_COUNT; i++)
      if (gxm->display_sync[i])
        sceGxmSyncObjectDestroy(gxm->display_sync[i]);
  }
  {
    uint32_t i;
    for (i = 0; i < VITAMIPS_GXM_BUFFER_COUNT; i++)
      mapped_free(gxm->framebuffer_uids[i]);
  }
  mapped_free(gxm->scanout_geometry_uid);
  if (gxm->psp_target)
    sceGxmDestroyRenderTarget(gxm->psp_target);
  mapped_free(gxm->psp_depth_uid);
  mapped_free(gxm->psp_stencil_uid);
  if (gxm->ext_target)
    sceGxmDestroyRenderTarget(gxm->ext_target);
  mapped_free(gxm->ext_depth_uid);
  mapped_free(gxm->ext_stencil_uid);
  {
    uint32_t index;
    for (index = 0u; index < VITAMIPS_GXM_GE_TARGETS; index++) {
      if (gxm->ge_targets[index].target) {
        sceGxmDestroyRenderTarget(gxm->ge_targets[index].target);
        mapped_free(gxm->ge_targets[index].depth_uid);
        mapped_free(gxm->ge_targets[index].stencil_uid);
      }
    }
  }
  mapped_free(gxm->stencil_uid);
  mapped_free(gxm->depth_uid);
  if (gxm->target)
    sceGxmDestroyRenderTarget(gxm->target);
  if (gxm->context)
    sceGxmDestroyContext(gxm->context);
  if (gxm->fragment_usse_uid >= 0 &&
      sceKernelGetMemBlockBase(gxm->fragment_usse_uid, &base) >= 0) {
    sceGxmUnmapFragmentUsseMemory(base);
    sceKernelFreeMemBlock(gxm->fragment_usse_uid);
  }
  mapped_free(gxm->fragment_ring_uid);
  mapped_free(gxm->vertex_ring_uid);
  mapped_free(gxm->vdm_uid);
  free(gxm->context_host);
  free(gxm->ge_fragment_gxp);
  free(gxm->ge_alpha_fragment_gxp);
  free(gxm->ge_vertex_gxp);
  free(gxm->ge_vertex_3d_gxp);
  free(gxm->ge_texture_vertex_gxp);
  free(gxm->ge_texture_vertex_3d_gxp);
  free(gxm->ge_texture_fragment_gxp);
  free(gxm->ge_texture_alpha_fragment_gxp);
  free(gxm->scanout_vertex_gxp);
  free(gxm->scanout_fragment_gxp);
  if (gxm->shark_initialized)
    shark_end();
  if (gxm->shared_high)
    sceGxmUnmapMemory(gxm->shared_high);
  if (gxm->shared_cdram_mapped)
    sceGxmUnmapMemory(gxm->shared_cdram);
  /* Balances sceGxmVshInitialize() only if it actually ran, so a create()
     that failed before reaching it (or that never called this destroy on a
     NULL/never-allocated gxm) does not send GXM an extra terminate. */
  if (gxm->vsh_initialized)
    sceGxmTerminate();
  if (gxm->mutex >= 0)
    sceKernelDeleteMutex(gxm->mutex);
  memset(gxm, 0, sizeof(*gxm));
  free(gxm);
}

int vitamips_vita_gxm_map_shared_cdram(VitaMipsVitaGxm *gxm, void *base,
                                       uint32_t size)
{
  int result;
  if (!gxm || !gxm->initialized || !base || size == 0u ||
      ((uintptr_t)base & 0xfffu) != 0u || (size & 0xfffu) != 0u)
    return -1;
  if (gxm->shared_cdram_mapped)
    return gxm->shared_cdram == base && gxm->shared_cdram_size == size ?
        0 : -1;
  /* Read AND write: GE scenes render into the PSP framebuffer bytes that
     live in this window (a read-only mapping faults the GPU on the first
     color write and freezes the console). */
#ifdef VITAMIPS_RAZOR
  vitamips_razor_register(base, size);
#endif
  result = sceGxmMapMemory(base, size, SCE_GXM_MEMORY_ATTRIB_READ |
                                           SCE_GXM_MEMORY_ATTRIB_WRITE);
  if (result < 0)
    return result;
  gxm->shared_cdram = base;
  gxm->shared_cdram_size = size;
  gxm->shared_cdram_mapped = 1;
  return 0;
}

int vitamips_vita_gxm_map_shared_high(VitaMipsVitaGxm *gxm, void *base,
                                      uint32_t size)
{
  int result;
  if (!gxm || !gxm->initialized || !base || size == 0u ||
      ((uintptr_t)base & 0xfffu) != 0u || (size & 0xfffu) != 0u ||
      gxm->shared_high)
    return -1;
#ifdef VITAMIPS_RAZOR
  vitamips_razor_register(base, size);
#endif
  result = sceGxmMapMemory(base, size, SCE_GXM_MEMORY_ATTRIB_READ |
                                           SCE_GXM_MEMORY_ATTRIB_WRITE);
  if (result < 0)
    return result;
  gxm->shared_high = base;
  gxm->shared_high_size = size;
  return 0;
}

static int range_inside(uintptr_t address, uint32_t bytes, const uint8_t *base,
                        uint32_t size)
{
  uintptr_t start = (uintptr_t)base;
  return base && bytes <= size && address >= start &&
      address - start <= size - bytes;
}

int vitamips_vita_gxm_shared_contains(const VitaMipsVitaGxm *gxm,
                                      const void *pixels, uint32_t bytes)
{
  uintptr_t address = (uintptr_t)pixels;
  return gxm && gxm->shared_cdram_mapped &&
      (range_inside(address, bytes, gxm->shared_cdram,
                    gxm->shared_cdram_size) ||
       range_inside(address, bytes, gxm->shared_high,
                    gxm->shared_high_size));
}

#ifdef VITAMIPS_GE_FORMAT_PROBE
void vitamips_vita_gxm_probe_palette_formats(void *data, void *palette)
{
  static const uint32_t formats[] = {
    0x93000000u, 0x94000000u, 0x95000000u,
    0x96000000u, 0x97000000u, 0x98000000u
  };
  uint32_t index;
  for (index = 0u; index < sizeof(formats) / sizeof(formats[0]); index++) {
    SceGxmTexture texture;
    int init_result = sceGxmTextureInitLinear(
        &texture, data, (SceGxmTextureFormat)formats[index], 8u, 8u, 0u);
    int without_palette = init_result < 0 ? init_result :
        sceGxmTextureValidate(&texture);
    int palette_result = init_result < 0 ? init_result :
        sceGxmTextureSetPalette(&texture, palette);
    int with_palette = palette_result < 0 ? palette_result :
        sceGxmTextureValidate(&texture);
    sceClibPrintf("[VitaMips] GXM format probe: %08x init=%d "
                  "validate=%d palette=%d validate_palette=%d\n",
                  formats[index], init_result, without_palette,
                  palette_result, with_palette);
  }
}
#endif

int vitamips_vita_gxm_lock(VitaMipsVitaGxm *gxm)
{
  if (!gxm || gxm->mutex < 0)
    return -1;
  return sceKernelLockMutex(gxm->mutex, 1, NULL);
}

int vitamips_vita_gxm_try_lock(VitaMipsVitaGxm *gxm)
{
  if (!gxm || gxm->mutex < 0)
    return -1;
  return sceKernelTryLockMutex(gxm->mutex, 1);
}

int vitamips_vita_gxm_lock_timeout(VitaMipsVitaGxm *gxm, uint32_t timeout_us)
{
  SceUInt32 timeout = timeout_us;
  if (!gxm || gxm->mutex < 0)
    return -1;
  return sceKernelLockMutex(gxm->mutex, 1, &timeout);
}

void vitamips_vita_gxm_quiesce(VitaMipsVitaGxm *gxm)
{
  /* A worker mid-list holds the lock, so it stops drawing first and the list ends. */
  gxm->ge_stopping = 1;
  if (vitamips_vita_gxm_lock_timeout(gxm, 1000000u) >= 0)
    sceGxmFinish(gxm->context);
}

void vitamips_vita_gxm_unlock(VitaMipsVitaGxm *gxm)
{
  if (gxm && gxm->mutex >= 0)
    sceKernelUnlockMutex(gxm->mutex, 1);
}
