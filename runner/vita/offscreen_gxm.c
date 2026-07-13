#include "offscreen_gxm.h"

#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TARGET_WIDTH 64
#define TARGET_HEIGHT 64
#define TARGET_STRIDE 64
#define PATCHER_BUFFER_SIZE (64 * 1024)
#define PATCHER_USSE_SIZE (64 * 1024)

typedef struct Vertex {
  float x;
  float y;
} Vertex;

typedef struct OffscreenGxm {
  int initialized;
  void *context_host;
  SceGxmContext *context;
  SceGxmRenderTarget *target;
  SceGxmShaderPatcher *patcher;
  SceGxmColorSurface surface;
  SceGxmDepthStencilSurface depth_surface;
  SceGxmShaderPatcherId vertex_id;
  SceGxmShaderPatcherId fragment_id;
  SceGxmVertexProgram *vertex_program;
  SceGxmFragmentProgram *fragment_program;
  const SceGxmProgramParameter *color_parameter;
  SceUID vdm_uid;
  SceUID vertex_ring_uid;
  SceUID fragment_ring_uid;
  SceUID fragment_usse_uid;
  SceUID patcher_uid;
  SceUID patcher_vertex_usse_uid;
  SceUID patcher_fragment_usse_uid;
  SceUID color_uid;
  SceUID depth_uid;
  SceUID stencil_uid;
  SceUID vertex_uid;
  SceUID index_uid;
  void *fragment_usse;
  void *patcher_vertex_usse;
  void *patcher_fragment_usse;
  uint32_t *color;
  Vertex *vertices;
  uint16_t *indices;
} OffscreenGxm;

static OffscreenGxm g;
static const char *g_last_stage = "not started";

extern const SceGxmProgram _binary_shaders_clear_v_gxp_start;
extern const SceGxmProgram _binary_shaders_clear_f_gxp_start;

static void noop_display_callback(const void *data) {
  (void)data;
}

static void *host_alloc(void *user_data, SceSize size) {
  (void)user_data;
  return malloc(size);
}

static void host_free(void *user_data, void *memory) {
  (void)user_data;
  free(memory);
}

static void *mapped_alloc(SceUInt32 size, SceUInt32 attributes, SceUID *uid) {
  void *base = NULL;
  size = (size + 0xfffU) & ~0xfffU;
  *uid = sceKernelAllocMemBlock("VitaMipsGxm",
                                SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                size, NULL);
  if (*uid < 0 || sceKernelGetMemBlockBase(*uid, &base) < 0)
    return NULL;
  if (sceGxmMapMemory(base, size, attributes) < 0) {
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

static void *fragment_usse_alloc(SceUInt32 size, SceUID *uid,
                                 SceUInt32 *offset) {
  void *base = NULL;
  size = (size + 0xfffU) & ~0xfffU;
  *uid = sceKernelAllocMemBlock("VitaMipsFragmentUsse",
                                SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                size, NULL);
  if (*uid < 0 || sceKernelGetMemBlockBase(*uid, &base) < 0)
    return NULL;
  if (sceGxmMapFragmentUsseMemory(base, size, offset) < 0) {
    sceKernelFreeMemBlock(*uid);
    *uid = -1;
    return NULL;
  }
  return base;
}

static void *vertex_usse_alloc(SceUInt32 size, SceUID *uid,
                               SceUInt32 *offset) {
  void *base = NULL;
  size = (size + 0xfffU) & ~0xfffU;
  *uid = sceKernelAllocMemBlock("VitaMipsPatcherUsse",
                                SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
                                size, NULL);
  if (*uid < 0 || sceKernelGetMemBlockBase(*uid, &base) < 0)
    return NULL;
  if (sceGxmMapVertexUsseMemory(base, size, offset) < 0) {
    sceKernelFreeMemBlock(*uid);
    *uid = -1;
    return NULL;
  }
  return base;
}

static uint32_t fnv1a(const void *data, size_t size) {
  const uint8_t *bytes = data;
  uint32_t hash = 2166136261u;
  size_t i;
  for (i = 0; i < size; i++) {
    hash ^= bytes[i];
    hash *= 16777619u;
  }
  return hash;
}

int offscreen_gxm_init(void) {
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

  memset(&g, 0, sizeof(g));
  g.vdm_uid = g.vertex_ring_uid = g.fragment_ring_uid = -1;
  g.fragment_usse_uid = g.patcher_uid = -1;
  g.patcher_vertex_usse_uid = g.patcher_fragment_usse_uid = -1;
  g.color_uid = g.depth_uid = g.stencil_uid = -1;
  g.vertex_uid = g.index_uid = -1;

  memset(&init, 0, sizeof(init));
  init.displayQueueMaxPendingCount = 1;
  init.displayQueueCallback = noop_display_callback;
  init.displayQueueCallbackDataSize = sizeof(uint32_t);
  init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
  if ((res = sceGxmInitialize(&init)) < 0)
    return res;

  g.context_host = malloc(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);
  vdm = mapped_alloc(SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE,
                     SCE_GXM_MEMORY_ATTRIB_READ, &g.vdm_uid);
  vertex_ring = mapped_alloc(SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE,
                             SCE_GXM_MEMORY_ATTRIB_READ, &g.vertex_ring_uid);
  fragment_ring = mapped_alloc(SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE,
                               SCE_GXM_MEMORY_ATTRIB_READ, &g.fragment_ring_uid);
  g.fragment_usse = fragment_usse_alloc(
      SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE, &g.fragment_usse_uid,
      &fragment_usse_offset);
  if (!g.context_host || !vdm || !vertex_ring || !fragment_ring ||
      !g.fragment_usse)
    return -1;

  memset(&context, 0, sizeof(context));
  context.hostMem = g.context_host;
  context.hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
  context.vdmRingBufferMem = vdm;
  context.vdmRingBufferMemSize = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
  context.vertexRingBufferMem = vertex_ring;
  context.vertexRingBufferMemSize = SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE;
  context.fragmentRingBufferMem = fragment_ring;
  context.fragmentRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE;
  context.fragmentUsseRingBufferMem = g.fragment_usse;
  context.fragmentUsseRingBufferMemSize =
      SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE;
  context.fragmentUsseRingBufferOffset = fragment_usse_offset;
  if ((res = sceGxmCreateContext(&context, &g.context)) < 0)
    return res;

  memset(&target, 0, sizeof(target));
  target.width = TARGET_WIDTH;
  target.height = TARGET_HEIGHT;
  target.scenesPerFrame = 1;
  target.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
  target.driverMemBlock = -1;
  if ((res = sceGxmCreateRenderTarget(&target, &g.target)) < 0)
    return res;

  g.color = mapped_alloc(TARGET_STRIDE * TARGET_HEIGHT * sizeof(uint32_t),
                         SCE_GXM_MEMORY_ATTRIB_READ |
                             SCE_GXM_MEMORY_ATTRIB_WRITE,
                         &g.color_uid);
  if (!g.color)
    return -1;
  if ((res = sceGxmColorSurfaceInit(
           &g.surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8,
           SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
           SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, TARGET_WIDTH, TARGET_HEIGHT,
           TARGET_STRIDE, g.color)) < 0)
    return res;
  {
    void *depth = mapped_alloc(TARGET_WIDTH * TARGET_HEIGHT * 4,
                               SCE_GXM_MEMORY_ATTRIB_READ |
                                   SCE_GXM_MEMORY_ATTRIB_WRITE,
                               &g.depth_uid);
    void *stencil = mapped_alloc(TARGET_WIDTH * TARGET_HEIGHT * 4,
                                 SCE_GXM_MEMORY_ATTRIB_READ |
                                     SCE_GXM_MEMORY_ATTRIB_WRITE,
                                 &g.stencil_uid);
    if (!depth || !stencil)
      return -1;
    if ((res = sceGxmDepthStencilSurfaceInit(
             &g.depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
             SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, TARGET_WIDTH, depth,
             stencil)) < 0)
      return res;
  }
  patcher_buffer = mapped_alloc(PATCHER_BUFFER_SIZE,
                                SCE_GXM_MEMORY_ATTRIB_READ |
                                    SCE_GXM_MEMORY_ATTRIB_WRITE,
                                &g.patcher_uid);
  g.patcher_vertex_usse = vertex_usse_alloc(
      PATCHER_USSE_SIZE, &g.patcher_vertex_usse_uid, &patcher_vertex_offset);
  g.patcher_fragment_usse = fragment_usse_alloc(
      PATCHER_USSE_SIZE, &g.patcher_fragment_usse_uid,
      &patcher_fragment_offset);
  if (!patcher_buffer || !g.patcher_vertex_usse || !g.patcher_fragment_usse)
    return -1;
  memset(&patcher, 0, sizeof(patcher));
  patcher.hostAllocCallback = host_alloc;
  patcher.hostFreeCallback = host_free;
  patcher.bufferMem = patcher_buffer;
  patcher.bufferMemSize = PATCHER_BUFFER_SIZE;
  patcher.vertexUsseMem = g.patcher_vertex_usse;
  patcher.vertexUsseMemSize = PATCHER_USSE_SIZE;
  patcher.vertexUsseOffset = patcher_vertex_offset;
  patcher.fragmentUsseMem = g.patcher_fragment_usse;
  patcher.fragmentUsseMemSize = PATCHER_USSE_SIZE;
  patcher.fragmentUsseOffset = patcher_fragment_offset;
  if ((res = sceGxmShaderPatcherCreate(&patcher, &g.patcher)) < 0)
    return res;
  if ((res = sceGxmShaderPatcherRegisterProgram(
           g.patcher, &_binary_shaders_clear_v_gxp_start, &g.vertex_id)) < 0)
    return res;
  if ((res = sceGxmShaderPatcherRegisterProgram(
           g.patcher, &_binary_shaders_clear_f_gxp_start, &g.fragment_id)) < 0)
    return res;

  position = sceGxmProgramFindParameterByName(
      &_binary_shaders_clear_v_gxp_start, "aPosition");
  g.color_parameter = sceGxmProgramFindParameterByName(
      &_binary_shaders_clear_f_gxp_start, "uClearColor");
  if (!position || !g.color_parameter)
    return -1;
  memset(&attribute, 0, sizeof(attribute));
  attribute.streamIndex = 0;
  attribute.offset = 0;
  attribute.format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
  attribute.componentCount = 2;
  attribute.regIndex = sceGxmProgramParameterGetResourceIndex(position);
  memset(&stream, 0, sizeof(stream));
  stream.stride = sizeof(Vertex);
  stream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
  if ((res = sceGxmShaderPatcherCreateVertexProgram(
           g.patcher, g.vertex_id, &attribute, 1, &stream, 1,
           &g.vertex_program)) < 0)
    return res;
  if ((res = sceGxmShaderPatcherCreateFragmentProgram(
           g.patcher, g.fragment_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, NULL,
           &_binary_shaders_clear_v_gxp_start, &g.fragment_program)) < 0)
    return res;

  g.vertices = mapped_alloc(3 * sizeof(Vertex), SCE_GXM_MEMORY_ATTRIB_READ,
                            &g.vertex_uid);
  g.indices = mapped_alloc(3 * sizeof(uint16_t), SCE_GXM_MEMORY_ATTRIB_READ,
                           &g.index_uid);
  if (!g.vertices || !g.indices)
    return -1;
  g.vertices[0] = (Vertex){-1.0f, -1.0f};
  g.vertices[1] = (Vertex){3.0f, -1.0f};
  g.vertices[2] = (Vertex){-1.0f, 3.0f};
  g.indices[0] = 0;
  g.indices[1] = 1;
  g.indices[2] = 2;
  g.initialized = 1;
  return 0;
}

int offscreen_gxm_draw(uint32_t rgba, uint32_t *hash_out) {
  float color[4];
  void *uniforms;
  int res;
  if (!g.initialized)
    return -1;
  color[0] = (float)(rgba & 0xff) / 255.0f;
  color[1] = (float)((rgba >> 8) & 0xff) / 255.0f;
  color[2] = (float)((rgba >> 16) & 0xff) / 255.0f;
  color[3] = (float)((rgba >> 24) & 0xff) / 255.0f;
  memset(g.color, 0, TARGET_STRIDE * TARGET_HEIGHT * sizeof(uint32_t));
  g_last_stage = "sceGxmBeginScene";
  /* Render-to-texture/offscreen scenes do not participate in display
     ownership and therefore use no fragment sync object. */
  if ((res = sceGxmBeginScene(g.context, 0, g.target, NULL, NULL, NULL,
                              &g.surface, &g.depth_surface)) < 0)
    return res;
  g_last_stage = "program and stream binding";
  sceGxmSetVertexProgram(g.context, g.vertex_program);
  sceGxmSetFragmentProgram(g.context, g.fragment_program);
  sceGxmSetVertexStream(g.context, 0, g.vertices);
  g_last_stage = "sceGxmReserveFragmentDefaultUniformBuffer";
  if ((res = sceGxmReserveFragmentDefaultUniformBuffer(g.context,
                                                        &uniforms)) < 0)
    return res;
  sceGxmSetUniformDataF(uniforms, g.color_parameter, 0, 4, color);
  g_last_stage = "sceGxmDraw";
  if ((res = sceGxmDraw(g.context, SCE_GXM_PRIMITIVE_TRIANGLES,
                        SCE_GXM_INDEX_FORMAT_U16, g.indices, 3)) < 0)
    return res;
  g_last_stage = "sceGxmEndScene";
  if ((res = sceGxmEndScene(g.context, NULL, NULL)) < 0)
    return res;
  g_last_stage = "sceGxmFinish";
  sceGxmFinish(g.context);
  *hash_out = fnv1a(g.color,
                    TARGET_STRIDE * TARGET_HEIGHT * sizeof(uint32_t));
  return 0;
}

const char *offscreen_gxm_last_stage(void) {
  return g_last_stage;
}

void offscreen_gxm_fini(void) {
  void *base;
  if (!g.initialized)
    return;
  sceGxmFinish(g.context);
  sceGxmShaderPatcherReleaseFragmentProgram(g.patcher, g.fragment_program);
  sceGxmShaderPatcherReleaseVertexProgram(g.patcher, g.vertex_program);
  sceGxmShaderPatcherUnregisterProgram(g.patcher, g.fragment_id);
  sceGxmShaderPatcherUnregisterProgram(g.patcher, g.vertex_id);
  sceGxmShaderPatcherDestroy(g.patcher);
  if (g.patcher_fragment_usse_uid >= 0 &&
      sceKernelGetMemBlockBase(g.patcher_fragment_usse_uid, &base) >= 0) {
    sceGxmUnmapFragmentUsseMemory(base);
    sceKernelFreeMemBlock(g.patcher_fragment_usse_uid);
  }
  if (g.patcher_vertex_usse_uid >= 0 &&
      sceKernelGetMemBlockBase(g.patcher_vertex_usse_uid, &base) >= 0) {
    sceGxmUnmapVertexUsseMemory(base);
    sceKernelFreeMemBlock(g.patcher_vertex_usse_uid);
  }
  mapped_free(g.patcher_uid);
  mapped_free(g.index_uid);
  mapped_free(g.vertex_uid);
  mapped_free(g.color_uid);
  mapped_free(g.stencil_uid);
  mapped_free(g.depth_uid);
  sceGxmDestroyRenderTarget(g.target);
  sceGxmDestroyContext(g.context);
  if (g.fragment_usse_uid >= 0 &&
      sceKernelGetMemBlockBase(g.fragment_usse_uid, &base) >= 0) {
    sceGxmUnmapFragmentUsseMemory(base);
    sceKernelFreeMemBlock(g.fragment_usse_uid);
  }
  mapped_free(g.fragment_ring_uid);
  mapped_free(g.vertex_ring_uid);
  mapped_free(g.vdm_uid);
  free(g.context_host);
  sceGxmTerminate();
  memset(&g, 0, sizeof(g));
}
