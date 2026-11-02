/* Per-fragment GE features GXM has no fixed function for: colour test, logic op,
   pixel mask, any blend mode, dither and depth range. They all run in generated
   __nativecolor programs, which read the destination pixel through FRAGCOLOR and
   so do the whole blend themselves. Common draws never get here. Programs are
   compiled on first use and kept in the shader disk cache. */
#include "ge_internal.h"
#include "shader_disk_cache.h"

#include <psp2/kernel/threadmgr.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vitashark.h>

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));

#define KEY_TEXTURE (1u << 0)
#define KEY_ALPHA_TEST (1u << 1)
#define KEY_COLOR_TEST (1u << 2)
#define KEY_BLEND (1u << 3)
#define KEY_DITHER (1u << 4)
#define KEY_DEPTH_RANGE (1u << 5)
#define KEY_LOGIC (1u << 6)
#define KEY_LOD (1u << 7)
#define KEY_LOD_SLOPE (1u << 12)
#define KEY_PROJECT (1u << 13)
#define KEY_LOGIC_SHIFT 8u

static const char *const logic_expressions[16] = {
  "(unsigned char4)0", "s & d", "s & ~d", "s", "~s & d", "d", "s ^ d", "s | d",
  "~(s | d)", "~(s ^ d)", "~d", "s | ~d", "~s", "~s | d", "~(s & d)",
  "(unsigned char4)255"
};

static int blend_representable(const VitaMipsGeRasterState *raster)
{
  uint8_t src = raster->blend_src;
  uint8_t dst = raster->blend_dst;
  if (raster->blend_op >= 5u)
    return 0;
  if (src >= 6u && !(src >= 10u && (raster->blend_fixed_src == 0u ||
                                    raster->blend_fixed_src == 0xffffffu)))
    return 0;
  if (dst >= 6u && !(dst >= 10u && (raster->blend_fixed_dst == 0u ||
                                    raster->blend_fixed_dst == 0xffffffu)))
    return 0;
  return 1;
}

uint32_t ge_special_key(const VitaMipsGeState *state)
{
  const VitaMipsGeRasterState *raster = &state->raster;
  int color_test = raster->color_test_enabled && raster->color_func != 1u;
  int logic = raster->logic_enabled && raster->logic_op != 3u;
  int blend = raster->blend_enabled && !logic;
  int dither = raster->dither_enabled && raster->frame_format != 3u;
  /* 3D sprites reach here already in screen space, and still get the test. */
  int depth_range = (state->vertex_type & VITAMIPS_GE_VTYPE_TRANSFORM_2D) == 0u &&
      (raster->min_depth != 0u || raster->max_depth != 65535u);
  /* AUTO is the sampler's own selection; the others name a level themselves. */
  int lod = raster->texture_enabled && state->texture.max_mip_level != 0u &&
      state->texture.level_mode != 0u;
  /* A projected texture can have q <= 0, which the GE does not divide by. */
  int project = raster->texture_enabled && state->texture.map_mode == 1u &&
      (state->vertex_type & VITAMIPS_GE_VTYPE_TRANSFORM_2D) == 0u;
  uint32_t key;
  if (!color_test && !logic && raster->mask_rgb == 0u && !dither &&
      !depth_range && !lod && !project &&
      (!raster->blend_enabled || blend_representable(raster)))
    return 0u;
  key = KEY_BLEND * (blend != 0);
  if (raster->texture_enabled)
    key |= KEY_TEXTURE;
  if (raster->alpha_test_enabled)
    key |= KEY_ALPHA_TEST;
  if (color_test)
    key |= KEY_COLOR_TEST;
  if (dither)
    key |= KEY_DITHER;
  if (depth_range)
    key |= KEY_DEPTH_RANGE;
  if (lod)
    key |= KEY_LOD;
  if (lod && state->texture.level_mode == 2u)
    key |= KEY_LOD_SLOPE;
  if (project)
    key |= KEY_PROJECT;
  if (logic)
    key |= KEY_LOGIC | ((uint32_t)raster->logic_op << KEY_LOGIC_SHIFT);
  /* Nonzero even for a plain pixel mask. */
  return key | (1u << 31);
}

static void append(char *buffer, size_t size, const char *text)
{
  size_t used = strlen(buffer);
  size_t length = strlen(text);
  if (used + length < size)
    memcpy(buffer + used, text, length + 1u);
}

static void build_source(uint32_t key, char *b, size_t n)
{
  b[0] = '\0';
  if (key & KEY_ALPHA_TEST)
    append(b, n, GE_ALPHA_HELPERS);
  append(b, n, "__nativecolor __regformat unsigned char4 main("
               "float4 vColor : COLOR, float vFog : TEXCOORD1, "
               "float3 vFogColor : TEXCOORD2, "
               "__regformat unsigned char4 fb : FRAGCOLOR, "
               "float2 vClipZW : TEXCOORD4, "
               "uniform float3 uQuant, uniform float4 uPixelMask");
  if (key & KEY_TEXTURE)
    append(b, n, ", float3 vTexCoord : TEXCOORD0, "
                 "float3 vSpecular : TEXCOORD3, uniform sampler2D uTexture, "
                 GE_TFX_UNIFORMS);
  if (key & KEY_ALPHA_TEST)
    append(b, n, ", uniform float4 uAlphaTest, uniform float4 uAlphaMaskLo, "
                 "uniform float4 uAlphaMaskHi");
  if (key & KEY_COLOR_TEST)
    append(b, n, ", uniform float4 uColorTest, uniform float3 uColorMask");
  if (key & KEY_BLEND)
    append(b, n, ", uniform float4 uSrcF, uniform float3 uSrcK, "
                 "uniform float4 uDstF, uniform float3 uDstK, "
                 "uniform float uBlendOp");
  if (key & KEY_DITHER)
    append(b, n, ", float4 wpos : WPOS");
  if (key & KEY_DITHER)
    append(b, n, ", uniform float4 uDither0, uniform float4 uDither1, "
                 "uniform float4 uDither2, uniform float4 uDither3");
  if (key & KEY_DEPTH_RANGE)
    append(b, n, ", uniform float4 uDepthRange");
  if (key & KEY_LOD_SLOPE)
    append(b, n, ", float vW : TEXCOORD5");
  if (key & KEY_LOD)
    append(b, n, ", uniform float3 uLod");
  append(b, n, ") : COLOR { float4 c; ");
  if (key & KEY_PROJECT)
    append(b, n, "float2 uv = vTexCoord.z > 0.0f ? vTexCoord.xy / vTexCoord.z : "
                 "float2(0.99998474f, 0.99998474f); ");
  else if (key & KEY_TEXTURE)
    append(b, n, "float2 uv = vTexCoord.xy / vTexCoord.z; ");
  if (key & KEY_LOD) {
    append(b, n, "float lod = uLod.x; ");
    if (key & KEY_LOD_SLOPE)
      append(b, n, "lod += log2(abs(vW)) * uLod.z; ");
    /* Without a mip filter the level rounds up from its half. */
    append(b, n, "if (uLod.y > 0.5f) lod = floor(lod + 0.5f); "
                 "float4 t = tex2Dlod(uTexture, float4(uv, 0.0f, max(lod, 0.0f))); "
                 GE_TFX_COMBINE "c = float4(rgb, alpha); ");
  } else if (key & KEY_TEXTURE) {
    append(b, n, "float4 t = tex2D(uTexture, uv); " GE_TFX_COMBINE
                 "c = float4(rgb, alpha); ");
  }
  if (!(key & KEY_TEXTURE))
    append(b, n, "c = vColor; ");
  if (key & KEY_DEPTH_RANGE)
    append(b, n, "float z = uDepthRange.z + uDepthRange.w*vClipZW.x/vClipZW.y; "
                 "if (z < uDepthRange.x || z > uDepthRange.y) discard; ");
  if (key & KEY_ALPHA_TEST)
    append(b, n, "if (geAlphaPass(c.a,uAlphaTest,uAlphaMaskLo,uAlphaMaskHi)"
                 "<0.5f) discard; ");
  /* Fog comes before the colour test. */
  append(b, n, GE_FOG("c.rgb"));
  if (key & KEY_COLOR_TEST)
    append(b, n, "{ unsigned char4 ct = (unsigned char4)"
                 "float4(floor(saturate(c.rgb)*255.0f+0.5f), 0.0f); "
                 "unsigned char4 cm = (unsigned char4)float4(uColorMask, 0.0f); "
                 "unsigned char4 cr = (unsigned char4)"
                 "float4(uColorTest.yzw, 0.0f); "
                 "unsigned char4 cx = (ct & cm) ^ (cr & cm); "
                 "float same = (cx.x == 0 && cx.y == 0 && cx.z == 0) ? "
                 "1.0f : 0.0f; "
                 "if (uColorTest.x < 2.5f ? same < 0.5f : same > 0.5f) "
                 "discard; } ");
  if (key & KEY_BLEND)
    append(b, n, "{ float4 dst = float4(fb)/255.0f; "
                 "float3 sf = uSrcF.x*dst.rgb + uSrcF.y*c.rgb + "
                 "(uSrcF.z*c.a + uSrcF.w*dst.a) + uSrcK; "
                 "float3 df = uDstF.x*dst.rgb + uDstF.y*c.rgb + "
                 "(uDstF.z*c.a + uDstF.w*dst.a) + uDstK; "
                 /* Each term is floor((2c+1)(2f+1)/1024), which truncates, so
                    a chain of fixed blends does not creep up a level per pass. */
                 "float3 c8 = floor(saturate(c.rgb)*255.0f+0.5f); "
                 "float3 d8 = floor(dst.rgb*255.0f+0.5f); "
                 "float3 sv = floor((2.0f*c8+1.0f)*(2.0f*floor(sf*255.0f+0.5f)+1.0f)"
                 "/1024.0f); "
                 "float3 dv = floor((2.0f*d8+1.0f)*(2.0f*floor(df*255.0f+0.5f)+1.0f)"
                 "/1024.0f); "
                 "float3 r; "
                 "if (uBlendOp < 0.5f) r = sv+dv; "
                 "else if (uBlendOp < 1.5f) r = sv-dv; "
                 "else if (uBlendOp < 2.5f) r = dv-sv; "
                 "else if (uBlendOp < 3.5f) r = min(c8, d8); "
                 "else if (uBlendOp < 4.5f) r = max(c8, d8); "
                 "else r = abs(c8-d8); "
                 "r /= 255.0f; "
                 "c.rgb = saturate(r); } ");
  append(b, n, "float3 v = floor(saturate(c.rgb)*255.0f+0.5f); ");
  if (key & KEY_DITHER)
    append(b, n, "{ float2 dp = floor(wpos.xy)-4.0f*floor(wpos.xy*0.25f); "
                 "float4 dr = dp.y < 0.5f ? uDither0 : dp.y < 1.5f ? uDither1 : "
                 "dp.y < 2.5f ? uDither2 : uDither3; "
                 "float dv = dp.x < 0.5f ? dr.x : dp.x < 1.5f ? dr.y : "
                 "dp.x < 2.5f ? dr.z : dr.w; "
                 "v = clamp(v+dv, 0.0f, 255.0f); } ");
  /* The GE truncates to the target's bits; expand the way the surface will. */
  append(b, n, "v = floor(v/uQuant)*uQuant; ");
  append(b, n, "unsigned char4 s = (unsigned char4)float4(v, 0.0f); "
               "unsigned char4 d = fb; unsigned char4 o = ");
  if (key & KEY_LOGIC)
    append(b, n, logic_expressions[(key >> KEY_LOGIC_SHIFT) & 15u]);
  else
    append(b, n, "s");
  append(b, n, "; unsigned char4 m = (unsigned char4)uPixelMask; "
               "o = (o & ~m) | (d & m); o.a = d.a; return o; }");
}

#define FIND(gxp, name) sceGxmProgramFindParameterByName(gxp, name)

/* The disk cache and SceShaccCg need far more stack than a service worker has;
   at start-up they run on the main thread. */
#define COMPILE_STACK_BYTES (2u * 1024u * 1024u)

typedef struct CompileJob {
  VitaMipsVitaGxm *gxm;
  const char *name;
  const char *source;
  SceGxmProgram *program;
} CompileJob;

static int compile_thread(SceSize size, void *argument)
{
  CompileJob *job = *(CompileJob **)argument;
  (void)size;
  job->program = vitamips_vita_shader_disk_cache_load(job->name, job->source);
  if (job->program)
    return sceKernelExitThread(0);
  /* Preloading only takes what is already compiled. */
  if (job->gxm->ge_special_preloading)
    return sceKernelExitThread(0);
  if (!job->gxm->shark_initialized) {
    int result = shark_init(NULL);
    if (result < 0)
      result = shark_init("ur0:data/external/libshacccg.suprx");
    if (result < 0)
      return sceKernelExitThread(0);
    job->gxm->shark_initialized = 1;
    vitamips_vita_gxm_enable_shader_log();
  }
  job->program = ge_compile_shader(job->source, SHARK_FRAGMENT_SHADER);
  if (job->program)
    vitamips_vita_shader_disk_cache_store(job->name, job->source, job->program);
  return sceKernelExitThread(0);
}

static SceGxmProgram *compile_special(VitaMipsVitaGxm *gxm, const char *name,
                                      const char *source)
{
  CompileJob job = {gxm, name, source, NULL};
  CompileJob *pointer = &job;
  SceUID thread = sceKernelCreateThread("VitaMipsGeCompile", compile_thread,
                                        0x10000100, COMPILE_STACK_BYTES, 0, 0,
                                        NULL);
  if (thread < 0)
    return NULL;
  if (sceKernelStartThread(thread, sizeof(pointer), &pointer) >= 0)
    sceKernelWaitThreadEnd(thread, NULL, NULL);
  sceKernelDeleteThread(thread);
  return job.program;
}

/* The fewer alpha bits a format has, the more of the stencil byte drops: 5551
   keeps its top bit and 4444 its top nibble, truncated, not rounded. */
static const char ge_stencil_alpha_cg[] =
    "float4 main(float3 vTexCoord : TEXCOORD0, uniform sampler2D uPlane, "
    "uniform float2 uScale) : COLOR { "
    "float v = floor(tex2D(uPlane, vTexCoord.xy).r * 255.0f + 0.5f); "
    "return float4(0.0f, 0.0f, 0.0f, floor(v / uScale.x) * uScale.y); }";

/* INCR and DECR step the stored bits, not the byte, and the plane reloads before each
   such draw: it holds 0 or 255, or a doubled nibble, plus or minus one. Apart from the
   other program because this one runs over the whole surface. */
static const char ge_stencil_alpha_stepped_cg[] =
    "float4 main(float3 vTexCoord : TEXCOORD0, uniform sampler2D uPlane, "
    "uniform float2 uScale) : COLOR { "
    "float v = floor(tex2D(uPlane, vTexCoord.xy).r * 255.0f + 0.5f); "
    "if (uScale.x > 64.0f) v = v > 254.5f || (v > 0.5f && v < 127.5f) ? 128.0f : 0.0f; "
    "else { float n = floor(v / 17.0f); "
    "if (v - 17.0f*n > 0.5f && v - 17.0f*n < 1.5f) n = min(n + 1.0f, 15.0f); "
    "v = n * 16.0f; } "
    "return float4(0.0f, 0.0f, 0.0f, floor(v / uScale.x) * uScale.y); }";

static SceGxmFragmentProgram *plane_program(VitaMipsVitaGxm *gxm,
                                            const char *name, const char *source,
                                            uint8_t color_mask, SceGxmProgram **gxp)
{
  SceGxmShaderPatcherId id;
  SceGxmFragmentProgram *program = NULL;
  SceGxmBlendInfo blend;
  gxm->last_stage = "compile GE stencil Cg";
  if (!(*gxp = compile_special(gxm, name, source)) ||
      sceGxmShaderPatcherRegisterProgram(gxm->patcher, *gxp, &id) < 0)
    return NULL;
  memset(&blend, 0, sizeof(blend));
  blend.colorMask = color_mask;
  blend.colorFunc = SCE_GXM_BLEND_FUNC_NONE;
  blend.alphaFunc = SCE_GXM_BLEND_FUNC_NONE;
  blend.colorSrc = SCE_GXM_BLEND_FACTOR_ONE;
  blend.colorDst = SCE_GXM_BLEND_FACTOR_ZERO;
  blend.alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
  blend.alphaDst = SCE_GXM_BLEND_FACTOR_ZERO;
  if (sceGxmShaderPatcherCreateFragmentProgram(
          gxm->patcher, id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
          SCE_GXM_MULTISAMPLE_NONE, &blend, gxm->ge_texture_vertex_gxp,
          &program) < 0)
    return NULL;
  return program;
}

static int plane_program_ready(VitaMipsVitaGxm *gxm)
{
  SceGxmProgram *gxp;
  if (!gxm->ge_stencil_alpha_program) {
    gxm->ge_stencil_alpha_program = plane_program(
        gxm, "ge_stencil_alpha", ge_stencil_alpha_cg, SCE_GXM_COLOR_MASK_A, &gxp);
    if (!gxm->ge_stencil_alpha_program)
      return 0;
    gxm->ge_stencil_alpha_scale = FIND(gxp, "uScale");
    gxm->ge_stencil_alpha_sampler = FIND(gxp, "uPlane");
  }
  if (gxm->ge_stencil_stepped && !gxm->ge_stencil_stepped_program) {
    gxm->ge_stencil_stepped_program = plane_program(
        gxm, "ge_stencil_stepped", ge_stencil_alpha_stepped_cg, SCE_GXM_COLOR_MASK_A,
        &gxp);
    if (!gxm->ge_stencil_stepped_program)
      return 0;
    gxm->ge_stencil_stepped_scale = FIND(gxp, "uScale");
    gxm->ge_stencil_stepped_sampler = FIND(gxp, "uPlane");
  }
  return 1;
}

/* Everything this pass relies on; the next draw pins its own state again. */
static void plane_pass_state(VitaMipsVitaGxm *gxm)
{
  sceGxmSetCullMode(gxm->context, SCE_GXM_CULL_NONE);
  sceGxmSetRegionClip(gxm->context, SCE_GXM_REGION_CLIP_ALL, 0, 0, 0, 0);
  sceGxmSetDefaultRegionClipAndViewport(gxm->context, gxm->ge_scene_width - 1u,
                                        gxm->ge_scene_height - 1u);
  sceGxmSetFrontDepthFunc(gxm->context, SCE_GXM_DEPTH_FUNC_ALWAYS);
  sceGxmSetBackDepthFunc(gxm->context, SCE_GXM_DEPTH_FUNC_ALWAYS);
  sceGxmSetFrontDepthWriteEnable(gxm->context, SCE_GXM_DEPTH_WRITE_DISABLED);
  sceGxmSetBackDepthWriteEnable(gxm->context, SCE_GXM_DEPTH_WRITE_DISABLED);
  sceGxmSetVertexProgram(gxm->context, gxm->ge_texture_vertex_program);
}

/* One triangle over the whole surface, with UVs running 0..1 across it. */
static int plane_pass(VitaMipsVitaGxm *gxm, const SceGxmFragmentProgram *program,
                      const SceGxmProgramParameter *scale_parameter,
                      const float *scale)
{
  VitaMipsGeVertex *v = ge_reserve_vertices_rotating(gxm, 3u);
  void *uniforms;
  float width = (float)gxm->ge_scene_width;
  float height = (float)gxm->ge_scene_height;
  int result;
  if (!v)
    return -1;
  memset(v, 0, 3u * sizeof(*v));
  v[1].x = 2.0f * width;
  v[1].u = 2.0f;
  v[2].y = 2.0f * height;
  v[2].v = 2.0f;
  v[0].fog = v[1].fog = v[2].fog = 1.0f;
  gxm->indices[0] = 0u;
  gxm->indices[1] = 1u;
  gxm->indices[2] = 2u;
  sceGxmSetFragmentProgram(gxm->context, program);
  if ((result = ge_set_inv_half(gxm, gxm->ge_texture_inv_half_parameter,
                                gxm->ge_texture_fog_color_2d_parameter, 0u)) < 0 ||
      (result = sceGxmReserveFragmentDefaultUniformBuffer(gxm->context,
                                                          &uniforms)) < 0 ||
      (result = sceGxmSetUniformDataF(uniforms, scale_parameter, 0, 2, scale)) < 0)
    return result;
  sceGxmSetVertexStream(gxm->context, 0, v);
  return sceGxmDraw(gxm->context, SCE_GXM_PRIMITIVE_TRIANGLES,
                    SCE_GXM_INDEX_FORMAT_U16, gxm->indices, 3);
}

int ge_stencil_to_alpha(VitaMipsVitaGxm *gxm)
{
  SceGxmTexture texture;
  /* Bits dropped, then what one remaining step is worth. */
  float scale[2] = {1.0f, 1.0f / 255.0f};
  int result;
  if (!plane_program_ready(gxm))
    return -1;
  if (gxm->ge_stencil_format == 1u) {
    scale[0] = 128.0f;
    scale[1] = 1.0f;
  } else if (gxm->ge_stencil_format == 2u) {
    scale[0] = 16.0f;
    scale[1] = 1.0f / 15.0f;
  }
  gxm->last_stage = "GE stencil to alpha";
  if ((result = sceGxmTextureInitLinearStrided(
           &texture, gxm->ge_stencil_plane, SCE_GXM_TEXTURE_FORMAT_U8_RRRR,
           gxm->ge_stencil_width, gxm->ge_stencil_height,
           gxm->ge_stencil_plane_stride)) < 0)
    return result;
  plane_pass_state(gxm);
  sceGxmSetFrontStencilFunc(gxm->context, SCE_GXM_STENCIL_FUNC_ALWAYS,
                            SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                            SCE_GXM_STENCIL_OP_KEEP, 0xffu, 0u);
  sceGxmSetBackStencilFunc(gxm->context, SCE_GXM_STENCIL_FUNC_ALWAYS,
                           SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                           SCE_GXM_STENCIL_OP_KEEP, 0xffu, 0u);
  sceGxmSetFragmentTexture(
      gxm->context,
      sceGxmProgramParameterGetResourceIndex(
          gxm->ge_stencil_stepped ? gxm->ge_stencil_stepped_sampler :
                                    gxm->ge_stencil_alpha_sampler),
      &texture);
  if (gxm->ge_stencil_stepped)
    return plane_pass(gxm, gxm->ge_stencil_stepped_program,
                      gxm->ge_stencil_stepped_scale, scale);
  return plane_pass(gxm, gxm->ge_stencil_alpha_program,
                    gxm->ge_stencil_alpha_scale, scale);
}

/* A shader cannot write stencil, but to the GPU the plane is only bytes, so the alpha
   goes there as an 8-bit colour. Sampling reads 5551 as 0 or 255 and 4444 doubled,
   which is what those formats keep. 5650 has no alpha and reads as zero. */
static const char ge_alpha_stencil_cg[] =
    "float4 main(float3 vTexCoord : TEXCOORD0, uniform sampler2D uFrame, "
    "uniform float2 uScale) : COLOR { "
    "return float4(tex2D(uFrame, vTexCoord.xy).a * uScale.x, 0.0f, 0.0f, 0.0f); }";

static int alpha_stencil_ready(VitaMipsVitaGxm *gxm)
{
  if (!gxm->ge_alpha_stencil_program) {
    SceGxmProgram *gxp;
    gxm->ge_alpha_stencil_program = plane_program(
        gxm, "ge_alpha_stencil", ge_alpha_stencil_cg, SCE_GXM_COLOR_MASK_ALL, &gxp);
    if (!gxm->ge_alpha_stencil_program)
      return 0;
    gxm->ge_alpha_stencil_scale = FIND(gxp, "uScale");
    gxm->ge_alpha_stencil_sampler = FIND(gxp, "uFrame");
  }
  return 1;
}

int ge_alpha_to_stencil(VitaMipsVitaGxm *gxm, void *frame, uint32_t frame_stride,
                        uint32_t frame_format)
{
  static const SceGxmTextureFormat formats[] = {
      SCE_GXM_TEXTURE_FORMAT_U5U6U5_BGR, SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ABGR,
      SCE_GXM_TEXTURE_FORMAT_U4U4U4U4_ABGR, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR};
  const float scale[2] = {frame_format == 0u ? 0.0f : 1.0f, 0.0f};
  SceGxmTexture texture;
  int result;
  if (!alpha_stencil_ready(gxm))
    return -1;
  gxm->last_stage = "GE alpha to stencil";
  if ((result = sceGxmTextureInitLinearStrided(
           &texture, frame, formats[frame_format], gxm->ge_scene_width,
           gxm->ge_scene_height,
           frame_stride * (frame_format == 3u ? 4u : 2u))) < 0)
    return result;
  plane_pass_state(gxm);
  sceGxmSetFrontStencilFunc(gxm->context, SCE_GXM_STENCIL_FUNC_ALWAYS,
                            SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                            SCE_GXM_STENCIL_OP_KEEP, 0xffu, 0u);
  sceGxmSetBackStencilFunc(gxm->context, SCE_GXM_STENCIL_FUNC_ALWAYS,
                           SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                           SCE_GXM_STENCIL_OP_KEEP, 0xffu, 0u);
  sceGxmSetFragmentTexture(
      gxm->context,
      sceGxmProgramParameterGetResourceIndex(gxm->ge_alpha_stencil_sampler),
      &texture);
  return plane_pass(gxm, gxm->ge_alpha_stencil_program,
                    gxm->ge_alpha_stencil_scale, scale);
}

static VitaMipsGxmSpecial *special_for_key(VitaMipsVitaGxm *gxm, uint32_t key)
{
  VitaMipsGxmSpecial *entry = NULL;
  static char source[8192];
  char name[32];
  uint32_t index;
  int result;
  for (index = 0u; index < VITAMIPS_GXM_GE_SPECIAL_ENTRIES; index++) {
    if (gxm->ge_special[index].key == key)
      return &gxm->ge_special[index];
    if (!entry && gxm->ge_special[index].key == 0u)
      entry = &gxm->ge_special[index];
  }
  if (!entry)
    return NULL;
  build_source(key, source, sizeof(source));
  snprintf(name, sizeof(name), "ge_sp_%08x", (unsigned)key);
  gxm->last_stage = "compile GE special Cg";
  entry->gxp = compile_special(gxm, name, source);
  if (!entry->gxp) {
    if (!gxm->ge_special_preloading)
      sceClibPrintf("[VitaMips] GE special shader %08x failed\n", (unsigned)key);
    return NULL;
  }
  if ((result = sceGxmShaderPatcherRegisterProgram(gxm->patcher, entry->gxp,
                                                   &entry->id)) < 0) {
    free(entry->gxp);
    entry->gxp = NULL;
    return NULL;
  }
  entry->quant = FIND(entry->gxp, "uQuant");
  entry->pixel_mask = FIND(entry->gxp, "uPixelMask");
  entry->tfx_a = FIND(entry->gxp, "uTfxA");
  entry->tfx_b = FIND(entry->gxp, "uTfxB");
  entry->tfx_c = FIND(entry->gxp, "uTfxC");
  entry->tex_env = FIND(entry->gxp, "uTexEnv");
  entry->alpha_test = FIND(entry->gxp, "uAlphaTest");
  entry->alpha_mask_lo = FIND(entry->gxp, "uAlphaMaskLo");
  entry->alpha_mask_hi = FIND(entry->gxp, "uAlphaMaskHi");
  entry->color_test = FIND(entry->gxp, "uColorTest");
  entry->color_mask = FIND(entry->gxp, "uColorMask");
  entry->src_f = FIND(entry->gxp, "uSrcF");
  entry->src_k = FIND(entry->gxp, "uSrcK");
  entry->dst_f = FIND(entry->gxp, "uDstF");
  entry->dst_k = FIND(entry->gxp, "uDstK");
  entry->blend_op = FIND(entry->gxp, "uBlendOp");
  entry->dither[0] = FIND(entry->gxp, "uDither0");
  entry->dither[1] = FIND(entry->gxp, "uDither1");
  entry->dither[2] = FIND(entry->gxp, "uDither2");
  entry->dither[3] = FIND(entry->gxp, "uDither3");
  entry->depth_range = FIND(entry->gxp, "uDepthRange");
  entry->lod = FIND(entry->gxp, "uLod");
  entry->sampler = FIND(entry->gxp, "uTexture");
  entry->key = key;
  return entry;
}

static void blend_coefficients(uint8_t factor, uint32_t fixed, int source,
                               int has_dst_alpha, float f[4], float k[3])
{
  memset(f, 0, 4u * sizeof(*f));
  memset(k, 0, 3u * sizeof(*k));
  if (factor >= 10u) {
    k[0] = (float)(fixed & 0xffu) / 255.0f;
    k[1] = (float)((fixed >> 8) & 0xffu) / 255.0f;
    k[2] = (float)((fixed >> 16) & 0xffu) / 255.0f;
    return;
  }
  /* A format without alpha reads destination alpha as zero. */
  switch (factor) {
  case 0u: f[source ? 0 : 1] = 1.0f; break;
  case 1u: f[source ? 0 : 1] = -1.0f; k[0] = k[1] = k[2] = 1.0f; break;
  case 2u: f[2] = 1.0f; break;
  case 3u: f[2] = -1.0f; k[0] = k[1] = k[2] = 1.0f; break;
  case 4u: f[3] = has_dst_alpha ? 1.0f : 0.0f; break;
  case 5u:
    f[3] = has_dst_alpha ? -1.0f : 0.0f;
    k[0] = k[1] = k[2] = 1.0f;
    break;
  case 6u: f[2] = 2.0f; break;
  case 7u: f[2] = -2.0f; k[0] = k[1] = k[2] = 1.0f; break;
  case 8u: f[3] = has_dst_alpha ? 2.0f : 0.0f; break;
  default:
    f[3] = has_dst_alpha ? -2.0f : 0.0f;
    k[0] = k[1] = k[2] = 1.0f;
    break;
  }
}

static int set_uniform(void *uniforms, const SceGxmProgramParameter *parameter,
                       uint32_t count, const float *values)
{
  return parameter ?
      sceGxmSetUniformDataF(uniforms, parameter, 0, count, values) : 0;
}

void ge_tfx_coefficients(const VitaMipsGeState *state, float a[4], float b[4],
                         float c[3], float env[3])
{
  int rgba = state->texture.component != 0u;
  uint32_t color = state->raster.texture_env;
  memset(a, 0, 4u * sizeof(*a));
  b[0] = 0.0f;
  /* Every function doubles, and the secondary colour with it. */
  b[1] = state->texture.color_doubling ? 2.0f : 1.0f;
  b[2] = b[3] = 0.0f;
  memset(c, 0, 3u * sizeof(*c));
  env[0] = (float)(color & 0xffu) / 255.0f;
  env[1] = (float)((color >> 8) & 0xffu) / 255.0f;
  env[2] = (float)((color >> 16) & 0xffu) / 255.0f;
  c[0] = 1.0f;
  switch (state->texture.function) {
  case 1u: /* DECAL: alpha stays the primary's. */
    if (rgba) {
      a[0] = 1.0f;
      b[0] = 1.0f;
    } else {
      a[1] = 1.0f;
    }
    return;
  case 2u: /* BLEND */
    a[0] = 1.0f;
    a[3] = 1.0f;
    break;
  case 3u: /* REPLACE */
    a[1] = 1.0f;
    if (rgba) {
      c[0] = 0.0f;
      c[1] = 1.0f;
    }
    return;
  case 4u: /* ADD */
    a[0] = 1.0f;
    a[1] = 1.0f;
    break;
  default: /* MODULATE */
    a[2] = 1.0f;
    break;
  }
  if (rgba) {
    c[0] = 0.0f;
    c[2] = 1.0f;
  }
}

static void preload_special(void *context, const char *name)
{
  VitaMipsVitaGxm *gxm = context;
  uint32_t key = (uint32_t)strtoul(name + 6, NULL, 16);
  if (key & (1u << 31))
    special_for_key(gxm, key);
}

/* Loads the variants earlier runs compiled, so a draw does not stall the GE worker
   the first time it needs one, which a guest sees as dropped frames. */
void ge_special_preload(VitaMipsVitaGxm *gxm)
{
  gxm->ge_special_preloading = 1;
  gxm->ge_stencil_stepped = 1;
  plane_program_ready(gxm);
  gxm->ge_stencil_stepped = 0;
  alpha_stencil_ready(gxm);
  vitamips_vita_shader_disk_cache_list("ge_sp_", preload_special, gxm);
  gxm->ge_special_preloading = 0;
}

int ge_special_bind(VitaMipsVitaGxm *gxm, uint32_t key,
                    const VitaMipsGeState *state, int transformed_2d,
                    const SceGxmTexture *texture)
{
  const VitaMipsGeRasterState *raster = &state->raster;
  VitaMipsGxmSpecial *entry = special_for_key(gxm, key);
  SceGxmFragmentProgram **program;
  void *uniforms;
  float values[8];
  float k[3];
  int result;
  uint32_t row;

  if (!entry)
    return -1;
  program = &entry->program[transformed_2d ? 1 : 0];
  if (!*program) {
    const SceGxmProgram *vertex_gxp = (key & KEY_TEXTURE) ?
        (transformed_2d ? gxm->ge_texture_vertex_gxp :
                          gxm->ge_texture_vertex_3d_gxp) :
        (transformed_2d ? gxm->ge_vertex_gxp : gxm->ge_vertex_3d_gxp);
    gxm->last_stage = "create GE special fragment program";
    if ((result = sceGxmShaderPatcherCreateFragmentProgram(
             gxm->patcher, entry->id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
             SCE_GXM_MULTISAMPLE_NONE, NULL, vertex_gxp, program)) < 0)
      return result;
  }
  sceGxmSetFragmentProgram(gxm->context, *program);
  if ((result = sceGxmReserveFragmentDefaultUniformBuffer(gxm->context,
                                                          &uniforms)) < 0)
    return result;
  values[0] = raster->frame_format == 0u || raster->frame_format == 1u ? 8.0f :
              raster->frame_format == 2u ? 16.0f : 1.0f;
  values[1] = raster->frame_format == 0u ? 4.0f : values[0];
  values[2] = values[0];
  result = set_uniform(uniforms, entry->quant, 3u, values);
  values[0] = (float)(raster->mask_rgb & 0xffu);
  values[1] = (float)((raster->mask_rgb >> 8) & 0xffu);
  values[2] = (float)((raster->mask_rgb >> 16) & 0xffu);
  values[3] = 0.0f;
  if (result >= 0)
    result = set_uniform(uniforms, entry->pixel_mask, 4u, values);
  if (result < 0)
    return result;
  if (key & KEY_TEXTURE) {
    float a[4];
    float b[4];
    float c[3];
    float env[3];
    ge_tfx_coefficients(state, a, b, c, env);
    if ((result = set_uniform(uniforms, entry->tfx_a, 4u, a)) < 0 ||
        (result = set_uniform(uniforms, entry->tfx_b, 4u, b)) < 0 ||
        (result = set_uniform(uniforms, entry->tfx_c, 3u, c)) < 0 ||
        (result = set_uniform(uniforms, entry->tex_env, 3u, env)) < 0)
      return result;
    if (entry->sampler &&
        (result = sceGxmSetFragmentTexture(
             gxm->context, sceGxmProgramParameterGetResourceIndex(entry->sampler),
             texture)) < 0)
      return result;
  }
  if (key & KEY_ALPHA_TEST) {
    values[0] = 1.0f;
    values[1] = (float)raster->alpha_func;
    values[2] = (float)vitamips_ge_alpha_mask_reference(raster->alpha_ref,
                                                        raster->alpha_mask);
    values[3] = (float)raster->alpha_mask;
    if ((result = set_uniform(uniforms, entry->alpha_test, 4u, values)) < 0)
      return result;
    vitamips_ge_alpha_mask_weights(raster->alpha_mask, values);
    if ((result = set_uniform(uniforms, entry->alpha_mask_lo, 4u, values)) < 0 ||
        (result = set_uniform(uniforms, entry->alpha_mask_hi, 4u, values + 4)) < 0)
      return result;
  }
  if (key & KEY_COLOR_TEST) {
    /* func 0 never passes: masked equal is impossible with an all-false test. */
    values[0] = raster->color_func == 3u ? 3.0f : 2.0f;
    values[1] = (float)(raster->color_ref & 0xffu);
    values[2] = (float)((raster->color_ref >> 8) & 0xffu);
    values[3] = (float)((raster->color_ref >> 16) & 0xffu);
    if (raster->color_func == 0u)
      return -1;
    if ((result = set_uniform(uniforms, entry->color_test, 4u, values)) < 0)
      return result;
    values[0] = (float)(raster->color_mask & 0xffu);
    values[1] = (float)((raster->color_mask >> 8) & 0xffu);
    values[2] = (float)((raster->color_mask >> 16) & 0xffu);
    if ((result = set_uniform(uniforms, entry->color_mask, 3u, values)) < 0)
      return result;
  }
  if (key & KEY_BLEND) {
    int has_dst_alpha = raster->frame_format != 0u;
    blend_coefficients(raster->blend_src, raster->blend_fixed_src, 1,
                       has_dst_alpha, values, k);
    if ((result = set_uniform(uniforms, entry->src_f, 4u, values)) < 0 ||
        (result = set_uniform(uniforms, entry->src_k, 3u, k)) < 0)
      return result;
    blend_coefficients(raster->blend_dst, raster->blend_fixed_dst, 0,
                       has_dst_alpha, values, k);
    if ((result = set_uniform(uniforms, entry->dst_f, 4u, values)) < 0 ||
        (result = set_uniform(uniforms, entry->dst_k, 3u, k)) < 0)
      return result;
    values[0] = (float)raster->blend_op;
    if ((result = set_uniform(uniforms, entry->blend_op, 1u, values)) < 0)
      return result;
  }
  if (key & KEY_DITHER) {
    for (row = 0u; row < 4u; row++) {
      uint32_t column;
      for (column = 0u; column < 4u; column++) {
        int nibble = (raster->dither_rows[row] >> (column * 4u)) & 15;
        values[column] = (float)(nibble >= 8 ? nibble - 16 : nibble);
      }
      if ((result = set_uniform(uniforms, entry->dither[row], 4u, values)) < 0)
        return result;
    }
  }
  if (key & KEY_LOD) {
    /* SLOPE: the GE adds a level to log2(slope) and log2(w), from probes. */
    values[0] = (float)state->texture.level_bias_16 / 16.0f;
    if (key & KEY_LOD_SLOPE)
      values[0] += 1.0f + log2f(fabsf(state->texture.level_slope) > 0.0f ?
                                fabsf(state->texture.level_slope) : 1e-6f);
    values[1] = state->texture.min_filter >= 6u ? 0.0f : 1.0f;
    /* w itself interpolates correctly in the 3D shader. Screen-space primitives
       have no perspective left, so theirs carry 1/w, which is linear on screen. */
    values[2] = transformed_2d ? -1.0f : 1.0f;
    if ((result = set_uniform(uniforms, entry->lod, 3u, values)) < 0)
      return result;
  }
  if (key & KEY_DEPTH_RANGE) {
    values[0] = (float)raster->min_depth;
    values[1] = (float)raster->max_depth;
    /* Screen-space vertices carry window z over the same -1..1 mapping. */
    values[2] = transformed_2d ? 32767.5f : raster->viewport_z_center;
    values[3] = transformed_2d ? 32767.5f : raster->viewport_z_scale;
    if ((result = set_uniform(uniforms, entry->depth_range, 4u, values)) < 0)
      return result;
  }
  return 0;
}
