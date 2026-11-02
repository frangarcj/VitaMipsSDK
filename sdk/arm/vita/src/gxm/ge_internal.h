#ifndef VITAMIPS_ARM_VITA_GXM_GE_INTERNAL_H
#define VITAMIPS_ARM_VITA_GXM_GE_INTERNAL_H

/* Seams of the GE emitter, split from the former single ge.c:
 *   ge_init.c   — shader compilation, program/parameter setup, targets
 *   ge_scene.c  — vertex arenas (fences) and list/scene lifecycle
 *   ge_state.c  — raster/stencil appliers, uniforms, blend program cache
 *   ge_draw.c   — the draw and clear entry points
 * Only the functions below cross those files; everything else is static
 * in its home. All shared state lives in VitaMipsVitaGxm (gxm_internal.h).
 */

#include "gxm_internal.h"

#include <vitamips/ge.h>
#include <vitashark.h>

#define GE_ALPHA_HELPERS \
    "float geAlphaPass(float alpha, float4 state, " \
    "float4 maskLo, float4 maskHi) { " \
    "float a = floor(saturate(alpha)*255.0f+0.5f); " \
    "float4 qLo = floor(a/float4(1.0f,2.0f,4.0f,8.0f)); " \
    "float4 qHi = floor(a/float4(16.0f,32.0f,64.0f,128.0f)); " \
    "float masked = dot(qLo-2.0f*floor(qLo*0.5f),maskLo) + " \
    "dot(qHi-2.0f*floor(qHi*0.5f),maskHi); " \
    "float r = state.z; float f = state.y; " \
    "if (f == 1.0f) return 1.0f; " \
    "if (f == 2.0f && masked == r) return 1.0f; " \
    "if (f == 3.0f && masked != r) return 1.0f; " \
    "if (f == 4.0f && masked < r) return 1.0f; " \
    "if (f == 5.0f && masked <= r) return 1.0f; " \
    "if (f == 6.0f && masked > r) return 1.0f; " \
    "if (f == 7.0f && masked >= r) return 1.0f; return 0.0f; } "

/* The usual case: the mask keeps the top bits. Rounds alpha down to the step, then
   uAlphaTest says what passes when below, equal to or above the reference (w). */
#define GE_ALPHA_DECLARE ", uniform float4 uAlphaTest, uniform float uAlphaStep"
#define GE_ALPHA_DISCARD(a) \
    "{ float am = floor(floor(saturate(" a ")*255.0f+0.5f)/uAlphaStep)*uAlphaStep" \
    " - uAlphaTest.w; if ((am < 0.0f ? uAlphaTest.x : am > 0.0f ? uAlphaTest.z : " \
    "uAlphaTest.y) < 0.5f) discard; } "

/* Texture function as coefficients, so the few programs serve every TFX mode:
   rgb = a.x*p + a.y*t + a.z*p*t + a.w*(env-p)*t + b.x*t.a*(t-p), scaled by b.y
   (colour doubling); alpha = c.x*p.a + c.y*t.a + c.z*p.a*t.a. */
#define GE_TFX_UNIFORMS \
    "uniform float4 uTfxA, uniform float4 uTfxB, uniform float3 uTfxC, " \
    "uniform float3 uTexEnv"
/* z is 1 here: a projected texture, the one case that needs it, is a special. */
#define GE_TFX_SAMPLE "float4 t = tex2D(uTexture, vTexCoord.xy); "
#define GE_TFX_BODY GE_TFX_SAMPLE GE_TFX_COMBINE
/* The GE quantises fog per vertex and interpolates it linearly on screen, so vFog
   carries it times w. Then (c*F + fog*(255-F) + 255) >> 8 in 8 bits. */
#define GE_FOG(c) \
    "if (vFog < 254.9f*vClipZW.y) { float F = floor(vFog/vClipZW.y + 0.05f); " \
    c " = floor((floor(saturate(" c ")*255.0f+0.5f)*F + " \
    "floor(vFogColor*255.0f+0.5f)*(255.0f-F) + 255.0f)/256.0f)/255.0f; } "
#define GE_TFX_COMBINE \
    "float3 p = vColor.rgb; " \
    "float3 rgb = saturate((uTfxA.x*p + uTfxA.y*t.rgb + uTfxA.z*p*t.rgb + " \
    "uTfxA.w*(uTexEnv-p)*t.rgb + uTfxB.x*t.a*(t.rgb-p) + vSpecular)*uTfxB.y); " \
    "float alpha = uTfxC.x*vColor.a + uTfxC.y*t.a + uTfxC.z*vColor.a*t.a; "

/* Why a GE scene ended, for vitamips_vita_gxm_ge_scene_breaks(). */
enum { GE_BREAK_TARGET, GE_BREAK_LIST_END, GE_BREAK_SUSPEND, GE_BREAK_SELF_TEXTURE,
       GE_BREAK_READBACK, GE_BREAK_STENCIL, GE_BREAK_ARENA };

/* ge_special.c */
/* A draw that only needs its pixel mask honoured. */
#define GE_SPECIAL_KEY_MASKED ((1u << 31) | (1u << 15))
/* Zero when the fixed programs can honour this draw. */
uint32_t ge_special_key(const VitaMipsGeState *state);
/* Programs far cheaper than the fixed ones, for the draws that need nothing else:
   no fog, no alpha test, and a texture function they compute alone. */
enum { GE_FAST_PLAIN, GE_FAST_REPLACE, GE_FAST_MODULATE, GE_FAST_ALPHA,
       GE_FAST_KINDS = 2 * GE_FAST_ALPHA };
/* The program kind for this draw, or -1. */
int ge_fast_kind(const VitaMipsGeState *state);
/* Registered on first use; NULL if the shader can't be had. */
SceGxmShaderPatcherId ge_fast_id(VitaMipsVitaGxm *gxm, int kind);
/* What GE_ALPHA_DISCARD reads for this draw. */
void ge_alpha_uniforms(const VitaMipsGeRasterState *raster, float test[4],
                       float *step);
/* The kind's RGB-only program for 2D or 3D vertices, or NULL. */
SceGxmFragmentProgram *ge_fast_program(VitaMipsVitaGxm *gxm, int kind,
                                       int transformed_2d);
void ge_special_preload(VitaMipsVitaGxm *gxm);
int ge_special_bind(VitaMipsVitaGxm *gxm, uint32_t key,
                    const VitaMipsGeState *state, int transformed_2d,
                    const SceGxmTexture *texture);
void ge_tfx_coefficients(const VitaMipsGeState *state, float a[4], float b[4],
                         float c[3], float env[3]);

/* Draws into the open scene of the framebuffer the plane mirrors. */
int ge_stencil_to_alpha(VitaMipsVitaGxm *gxm);
/* Draws into an open scene whose colour surface is the plane. */
int ge_alpha_to_stencil(VitaMipsVitaGxm *gxm, void *frame, uint32_t frame_stride,
                        uint32_t frame_format);

/* ge_init.c */
SceGxmProgram *ge_compile_shader(const char *source, shark_type type);

/* ge_scene.c */
VitaMipsGeVertex *ge_reserve_vertices_rotating(VitaMipsVitaGxm *gxm,
                                               uint32_t count);
int ge_begin_scene(VitaMipsVitaGxm *gxm, void *frame_pixels,
                   uint32_t frame_stride, uint32_t frame_format,
                   void *depth_pixels, uint32_t depth_stride,
                   uint32_t depth_address, int private_stencil,
                   uint32_t target_height, int needs_depth);

/* ge_state.c */
void ge_apply_raster(VitaMipsVitaGxm *gxm,
                     const VitaMipsGeRasterState *raster,
                     int transformed_2d, int clear,
                     uint8_t stencil_reference);
void ge_apply_clear_clip(VitaMipsVitaGxm *gxm,
                         const VitaMipsGeRasterState *raster,
                         uint16_t clear_x1, uint16_t clear_y1,
                         uint16_t clear_x2, uint16_t clear_y2);
int ge_set_inv_half(VitaMipsVitaGxm *gxm,
                    const SceGxmProgramParameter *parameter,
                    const SceGxmProgramParameter *fog_parameter,
                    uint32_t fog_color);
int ge_set_3d_matrices(VitaMipsVitaGxm *gxm,
                       const VitaMipsGeState *state);
SceGxmFragmentProgram *ge_blend_fragment_program(
    VitaMipsVitaGxm *gxm, const VitaMipsGeState *state,
    int transformed_2d);

#endif
