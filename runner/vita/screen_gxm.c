#include "screen_gxm.h"

#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <vitashark.h>

/*
 * On-screen path that mirrors the ORIGINAL VitaMips launcher (scr_printf.c /
 * psvDebugScreen), which drew directly and worked while compat runs:
 *   - a 960x544 framebuffer in USER_CDRAM_RW (not LPDDR, not the 480x272 PSP
 *     compat buffer),
 *   - presented with a plain sceDisplaySetFrameBuf() and NO GXM display queue.
 * The earlier vita2d attempt raced the compat display owner precisely because
 * it spun up a GXM display queue; a static setframebuf does not.
 * GXM renders the triangle into that CDRAM surface; then we flip it.
 */
#define FB_WIDTH  960
#define FB_HEIGHT 544
#define FB_STRIDE 960
#define FB_BYTES  (FB_STRIDE * FB_HEIGHT * 4)

#define PATCHER_BUFFER_SIZE (64 * 1024)
#define PATCHER_USSE_SIZE   (64 * 1024)

/* Vertex capacity: 3 background verts + MIPS-supplied geometry. */
#define MAX_MIPS_VERTS 96
#define TOTAL_VERTS    (3 + MAX_MIPS_VERTS)

typedef struct Vertex {
  float x;
  float y;
} Vertex;

typedef struct ScreenGxm {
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
  SceGxmShaderPatcherId ge_vertex_id;
  SceGxmShaderPatcherId ge_fragment_id;
  SceGxmVertexProgram *ge_vertex_program;
  SceGxmFragmentProgram *ge_fragment_program;
  SceGxmFragmentProgram *ge_fragment_no_color_program;
  SceGxmProgram *ge_vertex_gxp;
  SceGxmProgram *ge_fragment_gxp;
  const SceGxmProgramParameter *color_parameter;
  SceUID vdm_uid;
  SceUID vertex_ring_uid;
  SceUID fragment_ring_uid;
  SceUID fragment_usse_uid;
  SceUID patcher_uid;
  SceUID patcher_vertex_usse_uid;
  SceUID patcher_fragment_usse_uid;
  SceUID fb_uid;
  SceUID depth_uid;
  SceUID stencil_uid;
  SceUID vertex_uid;
  SceUID index_uid;
  SceUID ge_vertex_uid;
  void *fragment_usse;
  void *patcher_vertex_usse;
  void *patcher_fragment_usse;
  uint32_t *framebuffer;
  Vertex *vertices; /* [0..2] background, [3..5] triangle */
  uint16_t *indices;
  VitaMipsGeVertexBasic2D *ge_vertices;
  int ge_initialized;
  int shark_initialized;
} ScreenGxm;

static ScreenGxm g;
static const char *g_last_stage = "not started";
static int g_display_res;

extern const SceGxmProgram _binary_shaders_clear_v_gxp_start;
extern const SceGxmProgram _binary_shaders_clear_f_gxp_start;

static const char ge_vertex_cg[] =
    "void main(float3 aPosition, float4 aColor, "
    "float4 out vPosition : POSITION, float4 out vColor : COLOR) { "
    "vPosition = float4(aPosition.x * (1.0f / 240.0f) - 1.0f, "
    "1.0f - aPosition.y * (1.0f / 136.0f), "
    "aPosition.z * (2.0f / 65535.0f) - 1.0f, 1.0f); "
    "vColor = aColor; }";

static const char ge_fragment_cg[] =
    "float4 main(float4 vColor : COLOR) : COLOR { return vColor; }";

static void noop_display_callback(const void *data) { (void)data; }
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
  if (sceGxmMapMemory(base, size, attributes) < 0) {
    sceKernelFreeMemBlock(*uid);
    *uid = -1;
    return NULL;
  }
  memset(base, 0, size);
  return base;
}

/* The scanned-out framebuffer must live in CDRAM, like the original launcher. */
static void *framebuffer_alloc(SceUID *uid) {
  void *base = NULL;
  SceUInt32 size = (FB_BYTES + 0x3ffffU) & ~0x3ffffU; /* 256 KiB aligned */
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

static void unpack_rgba(uint32_t rgba, float out[4]) {
  out[0] = (float)(rgba & 0xff) / 255.0f;
  out[1] = (float)((rgba >> 8) & 0xff) / 255.0f;
  out[2] = (float)((rgba >> 16) & 0xff) / 255.0f;
  out[3] = (float)((rgba >> 24) & 0xff) / 255.0f;
}

int screen_gxm_init(void) {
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
  g.fb_uid = g.depth_uid = g.stencil_uid = -1;
  g.vertex_uid = g.index_uid = -1;
  g.ge_vertex_uid = -1;

  memset(&init, 0, sizeof(init));
  init.displayQueueMaxPendingCount = 1;
  init.displayQueueCallback = noop_display_callback;
  init.displayQueueCallbackDataSize = sizeof(uint32_t);
  init.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
  g_last_stage = "sceGxmInitialize";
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
  g_last_stage = "sceGxmCreateContext";
  if ((res = sceGxmCreateContext(&context, &g.context)) < 0)
    return res;

  memset(&target, 0, sizeof(target));
  target.width = FB_WIDTH;
  target.height = FB_HEIGHT;
  target.scenesPerFrame = 1;
  target.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
  target.driverMemBlock = -1;
  g_last_stage = "sceGxmCreateRenderTarget";
  if ((res = sceGxmCreateRenderTarget(&target, &g.target)) < 0)
    return res;

  g_last_stage = "framebuffer_alloc";
  g.framebuffer = framebuffer_alloc(&g.fb_uid);
  if (!g.framebuffer)
    return -1;
  g_last_stage = "sceGxmColorSurfaceInit";
  if ((res = sceGxmColorSurfaceInit(
           &g.surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8,
           SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
           SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, FB_WIDTH, FB_HEIGHT, FB_STRIDE,
           g.framebuffer)) < 0)
    return res;
  {
    void *depth = mapped_alloc(FB_WIDTH * FB_HEIGHT * 4,
                               SCE_GXM_MEMORY_ATTRIB_READ |
                                   SCE_GXM_MEMORY_ATTRIB_WRITE,
                               &g.depth_uid);
    void *stencil = mapped_alloc(FB_WIDTH * FB_HEIGHT * 4,
                                 SCE_GXM_MEMORY_ATTRIB_READ |
                                     SCE_GXM_MEMORY_ATTRIB_WRITE,
                                 &g.stencil_uid);
    if (!depth || !stencil)
      return -1;
    if ((res = sceGxmDepthStencilSurfaceInit(
             &g.depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
             SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, FB_STRIDE, depth,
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
      PATCHER_USSE_SIZE, &g.patcher_fragment_usse_uid, &patcher_fragment_offset);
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
  g_last_stage = "sceGxmShaderPatcherCreate";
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
  g_last_stage = "sceGxmShaderPatcherCreateVertexProgram";
  if ((res = sceGxmShaderPatcherCreateVertexProgram(
           g.patcher, g.vertex_id, &attribute, 1, &stream, 1,
           &g.vertex_program)) < 0)
    return res;
  g_last_stage = "sceGxmShaderPatcherCreateFragmentProgram";
  if ((res = sceGxmShaderPatcherCreateFragmentProgram(
           g.patcher, g.fragment_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, NULL,
           &_binary_shaders_clear_v_gxp_start, &g.fragment_program)) < 0)
    return res;

  g.vertices = mapped_alloc(TOTAL_VERTS * sizeof(Vertex),
                            SCE_GXM_MEMORY_ATTRIB_READ, &g.vertex_uid);
  g.indices = mapped_alloc(TOTAL_VERTS * sizeof(uint16_t),
                           SCE_GXM_MEMORY_ATTRIB_READ, &g.index_uid);
  if (!g.vertices || !g.indices)
    return -1;
  /* Fullscreen background triangle (clip space). */
  g.vertices[0] = (Vertex){-1.0f, -1.0f};
  g.vertices[1] = (Vertex){3.0f, -1.0f};
  g.vertices[2] = (Vertex){-1.0f, 3.0f};
  /* Centered triangle, apex up — default when no draw list has arrived yet. */
  g.vertices[3] = (Vertex){0.0f, 0.6f};
  g.vertices[4] = (Vertex){-0.55f, -0.5f};
  g.vertices[5] = (Vertex){0.55f, -0.5f};
  {
    int i;
    for (i = 0; i < TOTAL_VERTS; i++)
      g.indices[i] = (uint16_t)i;
  }

  g.initialized = 1;
  g_last_stage = "init complete";
  return 0;
}

static SceGxmProgram *compile_ge_shader(const char *source, shark_type type)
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

int screen_gxm_ge_init(void)
{
  SceGxmVertexAttribute attributes[2];
  SceGxmVertexStream stream;
  SceGxmBlendInfo no_color_blend;
  const SceGxmProgramParameter *position;
  const SceGxmProgramParameter *color;
  int result;

  if (!g.initialized || !g.patcher)
    return -1;
  if (g.ge_initialized)
    return 0;
  g_last_stage = "vitaShaRK init";
  result = shark_init(NULL);
  if (result < 0)
    result = shark_init("ur0:data/external/libshacccg.suprx");
  if (result < 0)
    return result;
  g.shark_initialized = 1;

  g_last_stage = "compile GE vertex Cg";
  g.ge_vertex_gxp = compile_ge_shader(ge_vertex_cg, SHARK_VERTEX_SHADER);
  g_last_stage = "compile GE fragment Cg";
  g.ge_fragment_gxp = compile_ge_shader(ge_fragment_cg,
                                        SHARK_FRAGMENT_SHADER);
  if (!g.ge_vertex_gxp || !g.ge_fragment_gxp)
    return -1;
  g_last_stage = "register GE vertex GXP";
  if ((result = sceGxmShaderPatcherRegisterProgram(
           g.patcher, g.ge_vertex_gxp, &g.ge_vertex_id)) < 0)
    return result;
  g_last_stage = "register GE fragment GXP";
  if ((result = sceGxmShaderPatcherRegisterProgram(
           g.patcher, g.ge_fragment_gxp, &g.ge_fragment_id)) < 0)
    return result;

  position = sceGxmProgramFindParameterByName(g.ge_vertex_gxp, "aPosition");
  color = sceGxmProgramFindParameterByName(g.ge_vertex_gxp, "aColor");
  if (!position || !color)
    return -1;
  memset(attributes, 0, sizeof(attributes));
  attributes[0].streamIndex = 0;
  attributes[0].offset = offsetof(VitaMipsGeVertexBasic2D, x);
  attributes[0].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
  attributes[0].componentCount = 3;
  attributes[0].regIndex = sceGxmProgramParameterGetResourceIndex(position);
  attributes[1].streamIndex = 0;
  attributes[1].offset = offsetof(VitaMipsGeVertexBasic2D, color);
  attributes[1].format = SCE_GXM_ATTRIBUTE_FORMAT_U8N;
  attributes[1].componentCount = 4;
  attributes[1].regIndex = sceGxmProgramParameterGetResourceIndex(color);
  memset(&stream, 0, sizeof(stream));
  stream.stride = sizeof(VitaMipsGeVertexBasic2D);
  stream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;

  g_last_stage = "create GE vertex program";
  if ((result = sceGxmShaderPatcherCreateVertexProgram(
           g.patcher, g.ge_vertex_id, attributes, 2, &stream, 1,
           &g.ge_vertex_program)) < 0)
    return result;
  g_last_stage = "create GE fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           g.patcher, g.ge_fragment_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, NULL, g.ge_vertex_gxp,
           &g.ge_fragment_program)) < 0)
    return result;
  memset(&no_color_blend, 0, sizeof(no_color_blend));
  no_color_blend.colorMask = SCE_GXM_COLOR_MASK_NONE;
  no_color_blend.colorFunc = SCE_GXM_BLEND_FUNC_ADD;
  no_color_blend.alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
  no_color_blend.colorSrc = SCE_GXM_BLEND_FACTOR_ONE;
  no_color_blend.alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
  g_last_stage = "create GE no-color fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           g.patcher, g.ge_fragment_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, &no_color_blend, g.ge_vertex_gxp,
           &g.ge_fragment_no_color_program)) < 0)
    return result;
  g.ge_vertices = mapped_alloc(
      MAX_MIPS_VERTS * sizeof(VitaMipsGeVertexBasic2D),
      SCE_GXM_MEMORY_ATTRIB_READ, &g.ge_vertex_uid);
  if (!g.ge_vertices)
    return -1;
  g.ge_initialized = 1;
  g_last_stage = "GE dynamic shader ready";
  return 0;
}

static SceGxmDepthFunc ge_depth_func(uint8_t function)
{
  static const SceGxmDepthFunc functions[8] = {
    SCE_GXM_DEPTH_FUNC_NEVER,
    SCE_GXM_DEPTH_FUNC_ALWAYS,
    SCE_GXM_DEPTH_FUNC_EQUAL,
    SCE_GXM_DEPTH_FUNC_NOT_EQUAL,
    SCE_GXM_DEPTH_FUNC_LESS,
    SCE_GXM_DEPTH_FUNC_LESS_EQUAL,
    SCE_GXM_DEPTH_FUNC_GREATER,
    SCE_GXM_DEPTH_FUNC_GREATER_EQUAL
  };
  return functions[function & 7u];
}

static uint32_t ge_scaled_min(uint16_t value, uint32_t maximum)
{
  uint32_t scaled = (uint32_t)value * 2u;
  return scaled < maximum ? scaled : maximum;
}

static uint32_t ge_scaled_max(uint16_t value, uint32_t maximum)
{
  uint32_t scaled = (uint32_t)value * 2u + 1u;
  return scaled < maximum ? scaled : maximum;
}

static void ge_apply_stencil(uint8_t clear, uint8_t reference)
{
  SceGxmStencilOp operation = clear ? SCE_GXM_STENCIL_OP_REPLACE :
                                      SCE_GXM_STENCIL_OP_KEEP;
  uint8_t write_mask = clear ? 0xffu : 0u;
  sceGxmSetFrontStencilRef(g.context, reference);
  sceGxmSetBackStencilRef(g.context, reference);
  sceGxmSetFrontStencilFunc(g.context, SCE_GXM_STENCIL_FUNC_ALWAYS,
                            operation, operation, operation, 0xffu,
                            write_mask);
  sceGxmSetBackStencilFunc(g.context, SCE_GXM_STENCIL_FUNC_ALWAYS,
                           operation, operation, operation, 0xffu,
                           write_mask);
}

static void ge_apply_raster(const VitaMipsGeRasterState *raster,
                            int transformed_2d, int clear,
                            uint8_t stencil_reference)
{
  uint16_t x1 = raster->scissor_x1 > raster->region_x1 ?
                    raster->scissor_x1 : raster->region_x1;
  uint16_t y1 = raster->scissor_y1 > raster->region_y1 ?
                    raster->scissor_y1 : raster->region_y1;
  uint16_t x2 = raster->scissor_x2 < raster->region_x2 ?
                    raster->scissor_x2 : raster->region_x2;
  uint16_t y2 = raster->scissor_y2 < raster->region_y2 ?
                    raster->scissor_y2 : raster->region_y2;
  SceGxmDepthFunc depth_function = clear ? SCE_GXM_DEPTH_FUNC_ALWAYS :
      (raster->depth_test_enabled ? ge_depth_func(raster->depth_func) :
                                   SCE_GXM_DEPTH_FUNC_ALWAYS);
  SceGxmDepthWriteMode depth_write =
      (clear ? (raster->clear_flags & VITAMIPS_GE_CLEAR_DEPTH) != 0u :
               raster->depth_write_enabled != 0u) ?
          SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED;

  sceGxmSetDefaultRegionClipAndViewport(g.context, FB_WIDTH - 1u,
                                        FB_HEIGHT - 1u);
  if (!transformed_2d) {
    float x_offset = 2.0f * (raster->viewport_x_center -
                             (float)raster->offset_x / 16.0f);
    float y_offset = 2.0f * (raster->viewport_y_center -
                             (float)raster->offset_y / 16.0f);
    sceGxmSetViewport(g.context, x_offset,
                      2.0f * raster->viewport_x_scale,
                      y_offset, 2.0f * raster->viewport_y_scale,
                      raster->viewport_z_center / 65535.0f,
                      raster->viewport_z_scale / 65535.0f);
  }
  if (x1 <= x2 && y1 <= y2)
    sceGxmSetRegionClip(g.context, SCE_GXM_REGION_CLIP_OUTSIDE,
                        ge_scaled_min(x1, FB_WIDTH - 1u),
                        ge_scaled_min(y1, FB_HEIGHT - 1u),
                        ge_scaled_max(x2, FB_WIDTH - 1u),
                        ge_scaled_max(y2, FB_HEIGHT - 1u));
  else
    sceGxmSetRegionClip(g.context, SCE_GXM_REGION_CLIP_ALL, 0, 0, 0, 0);

  if (clear || !raster->cull_enabled)
    sceGxmSetCullMode(g.context, SCE_GXM_CULL_NONE);
  else
    sceGxmSetCullMode(g.context, raster->cull_direction ?
                      SCE_GXM_CULL_CCW : SCE_GXM_CULL_CW);
  sceGxmSetFrontDepthFunc(g.context, depth_function);
  sceGxmSetBackDepthFunc(g.context, depth_function);
  sceGxmSetFrontDepthWriteEnable(g.context, depth_write);
  sceGxmSetBackDepthWriteEnable(g.context, depth_write);
  ge_apply_stencil(clear &&
                   (raster->clear_flags & VITAMIPS_GE_CLEAR_STENCIL) != 0u,
                   stencil_reference);
}

static int ge_end_and_present(void)
{
  SceDisplayFrameBuf fb;
  int result;

  if ((result = sceGxmEndScene(g.context, NULL, NULL)) < 0)
    return result;
  sceGxmFinish(g.context);
  memset(&fb, 0, sizeof(fb));
  fb.size = sizeof(fb);
  fb.base = g.framebuffer;
  fb.pitch = FB_STRIDE;
  fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
  fb.width = FB_WIDTH;
  fb.height = FB_HEIGHT;
  g_display_res = sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
  g_last_stage = "GE present complete";
  return g_display_res;
}

int screen_gxm_draw_ge(const VitaMipsGeVertexBasic2D *vertices,
                       uint32_t vertex_count, uint32_t vertex_type,
                       uint32_t primitive_type,
                       const VitaMipsGeRasterState *raster)
{
  uint32_t index;
  int result;

  if (!g.ge_initialized || !vertices || !raster || vertex_count == 0u ||
      vertex_count > MAX_MIPS_VERTS || vertex_count % 3u != 0u ||
      vertex_type != VITAMIPS_GE_VTYPE_BASIC_2D || primitive_type != 3u)
    return -1;
  memcpy(g.ge_vertices, vertices,
         vertex_count * sizeof(VitaMipsGeVertexBasic2D));
  for (index = 0; index < vertex_count; index++)
    g.indices[index] = (uint16_t)index;

  g_last_stage = "GE beginScene";
  if ((result = sceGxmBeginScene(g.context, 0, g.target, NULL, NULL, NULL,
                                 &g.surface, &g.depth_surface)) < 0)
    return result;
  ge_apply_raster(raster, 1, 0, 0);
  sceGxmSetVertexProgram(g.context, g.ge_vertex_program);
  sceGxmSetFragmentProgram(g.context, g.ge_fragment_program);
  sceGxmSetVertexStream(g.context, 0, g.ge_vertices);
  g_last_stage = "GE draw triangles";
  if ((result = sceGxmDraw(g.context, SCE_GXM_PRIMITIVE_TRIANGLES,
                           SCE_GXM_INDEX_FORMAT_U16, g.indices,
                           vertex_count)) < 0)
    return result;
  return ge_end_and_present();
}

int screen_gxm_clear_ge(const VitaMipsGeVertexClear2D *vertices,
                        uint32_t vertex_count,
                        const VitaMipsGeRasterState *raster)
{
  uint32_t color;
  uint16_t x1;
  uint16_t y1;
  uint16_t x2;
  uint16_t y2;
  uint32_t index;
  float depth;
  int result;

  if (!g.ge_initialized || !vertices || !raster || vertex_count < 2u ||
      !raster->clear_enabled || raster->clear_flags == 0u)
    return -1;
  color = vertices[0].color;
  depth = (float)vertices[0].z;
  x1 = x2 = vertices[0].x;
  y1 = y2 = vertices[0].y;
  for (index = 1; index < vertex_count; index++) {
    if (vertices[index].x < x1)
      x1 = vertices[index].x;
    if (vertices[index].x > x2)
      x2 = vertices[index].x;
    if (vertices[index].y < y1)
      y1 = vertices[index].y;
    if (vertices[index].y > y2)
      y2 = vertices[index].y;
  }
  g.ge_vertices[0] = (VitaMipsGeVertexBasic2D){color, x1, y1, depth};
  g.ge_vertices[1] = (VitaMipsGeVertexBasic2D){color, x2, y1, depth};
  g.ge_vertices[2] = (VitaMipsGeVertexBasic2D){color, x1, y2, depth};
  g.ge_vertices[3] = (VitaMipsGeVertexBasic2D){color, x1, y2, depth};
  g.ge_vertices[4] = (VitaMipsGeVertexBasic2D){color, x2, y1, depth};
  g.ge_vertices[5] = (VitaMipsGeVertexBasic2D){color, x2, y2, depth};
  for (index = 0; index < 6u; index++)
    g.indices[index] = (uint16_t)index;

  g_last_stage = "GE clear beginScene";
  if ((result = sceGxmBeginScene(g.context, 0, g.target, NULL, NULL, NULL,
                                 &g.surface, &g.depth_surface)) < 0)
    return result;
  ge_apply_raster(raster, 1, 1, (uint8_t)(color >> 24));
  sceGxmSetVertexProgram(g.context, g.ge_vertex_program);
  sceGxmSetFragmentProgram(
      g.context, (raster->clear_flags & VITAMIPS_GE_CLEAR_COLOR) != 0u ?
                 g.ge_fragment_program : g.ge_fragment_no_color_program);
  sceGxmSetVertexStream(g.context, 0, g.ge_vertices);
  g_last_stage = "GE clear draw";
  if ((result = sceGxmDraw(g.context, SCE_GXM_PRIMITIVE_TRIANGLES,
                           SCE_GXM_INDEX_FORMAT_U16, g.indices, 6)) < 0)
    return result;
  return ge_end_and_present();
}

int screen_gxm_present(uint32_t rgba) {
  SceDisplayFrameBuf fb;
  float bg[4];
  float tri[4];
  void *uniforms;
  int res;
  if (!g.initialized)
    return -1;

  bg[0] = 0.06f;
  bg[1] = 0.09f;
  bg[2] = 0.16f;
  bg[3] = 1.0f;
  unpack_rgba(rgba, tri);
  tri[3] = 1.0f;

  g_last_stage = "sceGxmBeginScene";
  if ((res = sceGxmBeginScene(g.context, 0, g.target, NULL, NULL, NULL,
                              &g.surface, &g.depth_surface)) < 0)
    return res;

  sceGxmSetFrontDepthFunc(g.context, SCE_GXM_DEPTH_FUNC_ALWAYS);
  sceGxmSetBackDepthFunc(g.context, SCE_GXM_DEPTH_FUNC_ALWAYS);
  sceGxmSetFrontDepthWriteEnable(g.context, SCE_GXM_DEPTH_WRITE_DISABLED);
  sceGxmSetBackDepthWriteEnable(g.context, SCE_GXM_DEPTH_WRITE_DISABLED);

  sceGxmSetVertexProgram(g.context, g.vertex_program);
  sceGxmSetFragmentProgram(g.context, g.fragment_program);

  /* Background. */
  sceGxmSetVertexStream(g.context, 0, g.vertices);
  g_last_stage = "reserve/draw background";
  if ((res = sceGxmReserveFragmentDefaultUniformBuffer(g.context, &uniforms)) <
      0)
    return res;
  sceGxmSetUniformDataF(uniforms, g.color_parameter, 0, 4, bg);
  if ((res = sceGxmDraw(g.context, SCE_GXM_PRIMITIVE_TRIANGLES,
                        SCE_GXM_INDEX_FORMAT_U16, &g.indices[0], 3)) < 0)
    return res;

  /* Triangle. */
  g_last_stage = "reserve/draw triangle";
  if ((res = sceGxmReserveFragmentDefaultUniformBuffer(g.context, &uniforms)) <
      0)
    return res;
  sceGxmSetUniformDataF(uniforms, g.color_parameter, 0, 4, tri);
  if ((res = sceGxmDraw(g.context, SCE_GXM_PRIMITIVE_TRIANGLES,
                        SCE_GXM_INDEX_FORMAT_U16, &g.indices[3], 3)) < 0)
    return res;

  g_last_stage = "sceGxmEndScene";
  if ((res = sceGxmEndScene(g.context, NULL, NULL)) < 0)
    return res;
  g_last_stage = "sceGxmFinish";
  sceGxmFinish(g.context);

  /* Flip: plain setframebuf on a CDRAM surface, exactly like the original
     debug-screen launcher. No GXM display queue -> no race with compat. */
  memset(&fb, 0, sizeof(fb));
  fb.size = sizeof(fb);
  fb.base = g.framebuffer;
  fb.pitch = FB_STRIDE;
  fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
  fb.width = FB_WIDTH;
  fb.height = FB_HEIGHT;
  g_last_stage = "sceDisplaySetFrameBuf";
  g_display_res = sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
  g_last_stage = "present complete";
  return 0;
}

int screen_gxm_draw_list(const int32_t *coords, uint32_t vcount,
                         uint32_t flat_color) {
  SceDisplayFrameBuf fb;
  float bg[4];
  float col[4];
  void *uniforms;
  int res;
  uint32_t count = vcount;
  uint32_t i;
  if (!g.initialized || coords == NULL)
    return -1;
  if (count > MAX_MIPS_VERTS)
    count = MAX_MIPS_VERTS;
  count -= count % 3; /* whole triangles only */

  bg[0] = 0.06f;
  bg[1] = 0.09f;
  bg[2] = 0.16f;
  bg[3] = 1.0f;
  unpack_rgba(flat_color, col);
  col[3] = 1.0f;

  /* MIPS coords are 1/1024 fixed-point clip space (integer, no FPU on the
     Allegrex); convert to float here. Only x,y are used by the position
     shader. */
  for (i = 0; i < count; i++) {
    g.vertices[3 + i].x = (float)coords[2 * i] / 1024.0f;
    g.vertices[3 + i].y = (float)coords[2 * i + 1] / 1024.0f;
  }

  g_last_stage = "draw_list beginScene";
  if ((res = sceGxmBeginScene(g.context, 0, g.target, NULL, NULL, NULL,
                              &g.surface, &g.depth_surface)) < 0)
    return res;

  sceGxmSetFrontDepthFunc(g.context, SCE_GXM_DEPTH_FUNC_ALWAYS);
  sceGxmSetBackDepthFunc(g.context, SCE_GXM_DEPTH_FUNC_ALWAYS);
  sceGxmSetFrontDepthWriteEnable(g.context, SCE_GXM_DEPTH_WRITE_DISABLED);
  sceGxmSetBackDepthWriteEnable(g.context, SCE_GXM_DEPTH_WRITE_DISABLED);
  sceGxmSetVertexProgram(g.context, g.vertex_program);
  sceGxmSetFragmentProgram(g.context, g.fragment_program);
  sceGxmSetVertexStream(g.context, 0, g.vertices);

  /* Background. */
  if ((res = sceGxmReserveFragmentDefaultUniformBuffer(g.context, &uniforms)) < 0)
    return res;
  sceGxmSetUniformDataF(uniforms, g.color_parameter, 0, 4, bg);
  if ((res = sceGxmDraw(g.context, SCE_GXM_PRIMITIVE_TRIANGLES,
                        SCE_GXM_INDEX_FORMAT_U16, &g.indices[0], 3)) < 0)
    return res;

  /* MIPS geometry, flat-tinted. */
  if (count >= 3) {
    g_last_stage = "draw_list draw mips geom";
    if ((res = sceGxmReserveFragmentDefaultUniformBuffer(g.context, &uniforms)) < 0)
      return res;
    sceGxmSetUniformDataF(uniforms, g.color_parameter, 0, 4, col);
    if ((res = sceGxmDraw(g.context, SCE_GXM_PRIMITIVE_TRIANGLES,
                          SCE_GXM_INDEX_FORMAT_U16, &g.indices[3], count)) < 0)
      return res;
  }

  g_last_stage = "draw_list endScene";
  if ((res = sceGxmEndScene(g.context, NULL, NULL)) < 0)
    return res;
  sceGxmFinish(g.context);

  memset(&fb, 0, sizeof(fb));
  fb.size = sizeof(fb);
  fb.base = g.framebuffer;
  fb.pitch = FB_STRIDE;
  fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
  fb.width = FB_WIDTH;
  fb.height = FB_HEIGHT;
  g_last_stage = "draw_list setFrameBuf";
  g_display_res = sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
  g_last_stage = "draw_list complete";
  return 0;
}

int screen_gxm_display_result(void) { return g_display_res; }

static uint32_t psp_pixel(const void *pixels, uint32_t index, uint32_t format) {
  if (format == 3)
    return ((const uint32_t *)pixels)[index];
  {
    uint16_t value = ((const uint16_t *)pixels)[index];
    uint32_t r, green, b, a = 0xff;
    if (format == 0) {
      r = (value & 0x1f) * 255 / 31;
      green = ((value >> 5) & 0x3f) * 255 / 63;
      b = ((value >> 11) & 0x1f) * 255 / 31;
    } else if (format == 1) {
      r = (value & 0x1f) * 255 / 31;
      green = ((value >> 5) & 0x1f) * 255 / 31;
      b = ((value >> 10) & 0x1f) * 255 / 31;
      a = (value & 0x8000) ? 0xff : 0;
    } else {
      r = (value & 0xf) * 17;
      green = ((value >> 4) & 0xf) * 17;
      b = ((value >> 8) & 0xf) * 17;
      a = ((value >> 12) & 0xf) * 17;
    }
    return r | (green << 8) | (b << 16) | (a << 24);
  }
}

int screen_gxm_blit_linear(const void *pixels, uint32_t width,
                           uint32_t height, uint32_t stride,
                           uint32_t pixel_format) {
  SceDisplayFrameBuf fb;
  uint32_t x, y, scale;
  if (!g.initialized || !pixels || stride < width || pixel_format > 3 ||
      !((width == 480 && height == 272) ||
        (width == FB_WIDTH && height == FB_HEIGHT)))
    return -1;
  scale = width == 480 ? 2u : 1u;
  for (y = 0; y < height; y++) {
    uint32_t *line0 = g.framebuffer + (y * scale) * FB_STRIDE;
    uint32_t *line1 = line0 + FB_STRIDE;
    for (x = 0; x < width; x++) {
      uint32_t color = psp_pixel(pixels, y * stride + x, pixel_format);
      if (scale == 2u) {
        line0[x * 2u] = line0[x * 2u + 1u] = color;
        line1[x * 2u] = line1[x * 2u + 1u] = color;
      } else {
        line0[x] = color;
      }
    }
  }
  memset(&fb, 0, sizeof(fb));
  fb.size = sizeof(fb);
  fb.base = g.framebuffer;
  fb.pitch = FB_STRIDE;
  fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
  fb.width = FB_WIDTH;
  fb.height = FB_HEIGHT;
  g_display_res = sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
  return g_display_res;
}

int screen_gxm_blit_psp(const void *pixels, uint32_t stride,
                        uint32_t pixel_format) {
  return screen_gxm_blit_linear(pixels, 480, 272, stride, pixel_format);
}

const char *screen_gxm_last_stage(void) { return g_last_stage; }

void screen_gxm_fini(void) {
  void *base;
  if (!g.initialized)
    return;
  sceGxmFinish(g.context);
  if (g.ge_fragment_program)
    sceGxmShaderPatcherReleaseFragmentProgram(g.patcher,
                                              g.ge_fragment_program);
  if (g.ge_fragment_no_color_program)
    sceGxmShaderPatcherReleaseFragmentProgram(
        g.patcher, g.ge_fragment_no_color_program);
  if (g.ge_vertex_program)
    sceGxmShaderPatcherReleaseVertexProgram(g.patcher, g.ge_vertex_program);
  if (g.ge_fragment_gxp)
    sceGxmShaderPatcherUnregisterProgram(g.patcher, g.ge_fragment_id);
  if (g.ge_vertex_gxp)
    sceGxmShaderPatcherUnregisterProgram(g.patcher, g.ge_vertex_id);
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
  mapped_free(g.ge_vertex_uid);
  mapped_free(g.fb_uid);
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
  free(g.ge_fragment_gxp);
  free(g.ge_vertex_gxp);
  if (g.shark_initialized)
    shark_end();
  sceGxmTerminate();
  memset(&g, 0, sizeof(g));
}
