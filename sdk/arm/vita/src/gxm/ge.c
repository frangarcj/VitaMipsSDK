#include "gxm_internal.h"
#include "shader_disk_cache.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <vitamips/display.h>
#include <vitashark.h>

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));

static void shader_log(const char *message, shark_log_level level, int line)
{
  const char *severity = level == SHARK_LOG_ERROR ? "error" :
      level == SHARK_LOG_WARNING ? "warning" : "info";
  sceClibPrintf("[VitaMips] shader compiler %s L%d: %s\n",
                severity, line, message ? message : "(no message)");
}

void vitamips_vita_gxm_enable_shader_log(void)
{
  shark_install_log_cb(shader_log);
  shark_set_warnings_level(SHARK_WARN_MAX);
}

static const char ge_vertex_cg[] =
    "void main(float3 aPosition, float4 aColor, "
    "uniform float2 uInvHalf, "
    "float4 out vPosition : POSITION, float4 out vColor : COLOR, "
    "float out vFog : TEXCOORD1, float3 out vFogColor : TEXCOORD2) { "
    "vPosition = float4(aPosition.x * uInvHalf.x - 1.0f, "
    "1.0f - aPosition.y * uInvHalf.y, "
    "aPosition.z * (2.0f / 65535.0f) - 1.0f, 1.0f); "
    "vColor = aColor; vFog = 1.0f; vFogColor = float3(0.0f); }";

static const char ge_vertex_3d_cg[] =
    "float3 geLight(float3 normal, float3 eyePosition, float4 light, "
    "float4 attenuation, float4 spot, float cutoff, float power) { "
    "float positionalFactor = saturate(attenuation.w); "
    "float spotFactor = saturate(attenuation.w-1.0f); "
    "float3 delta = light.xyz-eyePosition; "
    "float lightDistance = max(length(delta), 0.00001f); "
    "float3 lightVector = light.xyz*(1.0f-positionalFactor)+"
    "delta*positionalFactor; "
    "float vectorLength = max(length(lightVector), 0.00001f); "
    "float denominator = max(attenuation.x+attenuation.y*lightDistance+"
    "attenuation.z*lightDistance*lightDistance, 0.00001f); "
    "float factor = (1.0f-positionalFactor)+"
    "positionalFactor*saturate(1.0f/denominator); "
    "float spotLength = max(length(spot.xyz), 0.00001f); "
    "float spotAngle = dot(lightVector/vectorLength, spot.xyz/spotLength); "
    "float cone = 0.0f; "
    "if (spotAngle >= cutoff) "
    "cone = pow(max(spotAngle,0.00001f),spot.w); "
    "factor *= (1.0f-spotFactor)+spotFactor*cone; "
    "float3 direction = lightVector/vectorLength; "
    "float normalDotLight = dot(normal,direction); "
    "float diffuseDot = max(normalDotLight,0.0f); "
    "if (light.w > 2.0f) { "
    "if (power > 0.0f) diffuseDot = diffuseDot > 0.0f ? "
    "pow(diffuseDot,power) : 0.0f; else diffuseDot = 1.0f; } "
    "float enabled = saturate(light.w); "
    "float diffuse = diffuseDot*enabled*factor; "
    "float specular = 0.0f; "
    "if (normalDotLight >= 0.0f && light.w > 1.0f && light.w < 3.0f) { "
    "float3 halfVector = direction+float3(0.0f,0.0f,1.0f); "
    "float halfLength = length(halfVector); "
    "if (halfLength > 0.00001f) halfVector /= halfLength; "
    "else halfVector = float3(0.0f,0.0f,1.0f); "
    "float normalDotHalf = max(dot(normal,halfVector),0.00001f); "
    "specular = (power > 0.0f ? pow(normalDotHalf,power) : 1.0f)*factor; } "
    "return float3(diffuse,specular,enabled*factor); } "
    "void main(float3 aPosition, float4 aColor, float3 aNormal, "
    "uniform float4x4 uModel, uniform float4x4 uView, "
    "uniform float4x4 uProjection, uniform float4x4 uNormalMatrix, "
    "uniform float3 uFogParams, "
    "uniform float3 uFogColor, uniform float4 uLightDirection0, "
    "uniform float4 uLightDirection1, uniform float4 uLightDirection2, "
    "uniform float4 uLightDirection3, "
    "uniform float4 uLightAttenuation0, uniform float4 uLightAttenuation1, "
    "uniform float4 uLightAttenuation2, uniform float4 uLightAttenuation3, "
    "uniform float4 uLightSpot0, uniform float4 uLightSpot1, "
    "uniform float4 uLightSpot2, uniform float4 uLightSpot3, "
    "uniform float uLightCutoff0, uniform float uLightCutoff1, "
    "uniform float uLightCutoff2, uniform float uLightCutoff3, "
    "uniform float4 uAmbientLight, uniform float2 uLightingAlpha, "
    "uniform float4 uMaterialAmbient, "
    "uniform float4 uMaterialDiffuse, uniform float4 uMaterialSpecular, "
    "uniform float3 uLightAmbient0, uniform float3 uLightAmbient1, "
    "uniform float3 uLightAmbient2, uniform float3 uLightAmbient3, "
    "uniform float3 uLightDiffuse0, "
    "uniform float3 uLightDiffuse1, uniform float3 uLightDiffuse2, "
    "uniform float3 uLightDiffuse3, uniform float3 uLightSpecular0, "
    "uniform float3 uLightSpecular1, uniform float3 uLightSpecular2, "
    "uniform float3 uLightSpecular3, uniform float4 uMaterialEmissive, "
    "float4 out vPosition : POSITION, float4 out vColor : COLOR, "
    "float out vFog : TEXCOORD1, float3 out vFogColor : TEXCOORD2) { "
    "float4 p = float4(aPosition, 1.0f); "
    "float4 eye = mul(mul(p, uModel), uView); "
    "vPosition = mul(eye, uProjection); "
    "float3 normal = normalize(mul(float4(aNormal, 0.0f), "
    "uNormalMatrix).xyz); "
    "float3 light0 = geLight(normal, eye.xyz, uLightDirection0, "
    "uLightAttenuation0, uLightSpot0, uLightCutoff0, "
    "uMaterialSpecular.w); "
    "float3 light1 = geLight(normal, eye.xyz, uLightDirection1, "
    "uLightAttenuation1, uLightSpot1, uLightCutoff1, "
    "uMaterialSpecular.w); "
    "float3 light2 = geLight(normal, eye.xyz, uLightDirection2, "
    "uLightAttenuation2, uLightSpot2, uLightCutoff2, "
    "uMaterialSpecular.w); "
    "float3 light3 = geLight(normal, eye.xyz, uLightDirection3, "
    "uLightAttenuation3, uLightSpot3, uLightCutoff3, "
    "uMaterialSpecular.w); "
    "float3 materialAmbient = uMaterialAmbient.rgb * "
    "(1.0f-uMaterialAmbient.w) + aColor.rgb*uMaterialAmbient.w; "
    "float3 materialDiffuse = uMaterialDiffuse.rgb * "
    "(1.0f-uMaterialDiffuse.w) + aColor.rgb*uMaterialDiffuse.w; "
    "float3 materialSpecular = uMaterialSpecular.rgb * "
    "(1.0f-uMaterialEmissive.w) + aColor.rgb*uMaterialEmissive.w; "
    "float3 litColor = saturate(uMaterialEmissive.rgb + "
    "(uAmbientLight.rgb + light0.z*uLightAmbient0 + "
    "light1.z*uLightAmbient1 + light2.z*uLightAmbient2 + "
    "light3.z*uLightAmbient3)*materialAmbient + "
    "(light0.x*uLightDiffuse0 + light1.x*uLightDiffuse1 + "
    "light2.x*uLightDiffuse2 + light3.x*uLightDiffuse3)*materialDiffuse + "
    "(light0.y*uLightSpecular0 + light1.y*uLightSpecular1 + "
    "light2.y*uLightSpecular2 + light3.y*uLightSpecular3)*materialSpecular); "
    "float lightingEnabled = saturate(uAmbientLight.w); "
    "float litAlpha = uLightingAlpha.x * (uMaterialAmbient.w*aColor.a + "
    "(1.0f-uMaterialAmbient.w)*uLightingAlpha.y); "
    "vColor = float4(litColor, litAlpha)*lightingEnabled + "
    "aColor*(1.0f-lightingEnabled); "
    "vFog = saturate((uFogParams.x + eye.z) * uFogParams.y) * "
    "uFogParams.z + (1.0f-uFogParams.z); "
    "vFogColor = uFogColor; }";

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

static const char ge_fragment_cg[] =
    "float4 main(float4 vColor : COLOR, float vFog : TEXCOORD1, "
    "float3 vFogColor : TEXCOORD2) : COLOR { "
    "float f = saturate(vFog); "
    "return float4(vFogColor*(1.0f-f)+vColor.rgb*f, vColor.a); }";

static const char ge_alpha_fragment_cg[] =
    GE_ALPHA_HELPERS
    "float4 main(float4 vColor : COLOR, float vFog : TEXCOORD1, "
    "float3 vFogColor : TEXCOORD2, uniform float4 uAlphaTest, "
    "uniform float4 uAlphaMaskLo, uniform float4 uAlphaMaskHi) : COLOR { "
    "if (geAlphaPass(vColor.a,uAlphaTest,uAlphaMaskLo,uAlphaMaskHi)<0.5f) "
    "discard; "
    "float f = saturate(vFog); "
    "return float4(vFogColor*(1.0f-f)+vColor.rgb*f, vColor.a); }";

static const char ge_texture_vertex_cg[] =
    "void main(float3 aPosition, float4 aColor, float2 aTexCoord, "
    "uniform float2 uInvHalf, "
    "float4 out vPosition : POSITION, float4 out vColor : COLOR, "
    "float3 out vTexCoord : TEXCOORD0, float out vFog : TEXCOORD1, "
    "float3 out vFogColor : TEXCOORD2, "
    "float3 out vSpecular : TEXCOORD3) { "
    "vPosition = float4(aPosition.x * uInvHalf.x - 1.0f, "
    "1.0f - aPosition.y * uInvHalf.y, "
    "aPosition.z * (2.0f / 65535.0f) - 1.0f, 1.0f); "
    "vColor = aColor; vTexCoord = float3(aTexCoord, 1.0f); "
    "vFog = 1.0f; vFogColor = float3(0.0f); "
    "vSpecular = float3(0.0f); }";

static const char ge_texture_vertex_3d_cg[] =
    "float3 geTextureLight(float3 normal, float3 eyePosition, "
    "float4 light, float4 attenuation, float4 spot, float cutoff, "
    "float power) { "
    "float positionalFactor = saturate(attenuation.w); "
    "float spotFactor = saturate(attenuation.w-1.0f); "
    "float3 delta = light.xyz-eyePosition; "
    "float lightDistance = max(length(delta), 0.00001f); "
    "float3 lightVector = light.xyz*(1.0f-positionalFactor)+"
    "delta*positionalFactor; "
    "float vectorLength = max(length(lightVector), 0.00001f); "
    "float denominator = max(attenuation.x+attenuation.y*lightDistance+"
    "attenuation.z*lightDistance*lightDistance, 0.00001f); "
    "float factor = (1.0f-positionalFactor)+"
    "positionalFactor*saturate(1.0f/denominator); "
    "float spotLength = max(length(spot.xyz), 0.00001f); "
    "float spotAngle = dot(lightVector/vectorLength, spot.xyz/spotLength); "
    "float cone = 0.0f; "
    "if (spotAngle >= cutoff) "
    "cone = pow(max(spotAngle,0.00001f),spot.w); "
    "factor *= (1.0f-spotFactor)+spotFactor*cone; "
    "float3 direction = lightVector/vectorLength; "
    "float normalDotLight = dot(normal,direction); "
    "float diffuseDot = max(normalDotLight,0.0f); "
    "if (light.w > 2.0f) { "
    "if (power > 0.0f) diffuseDot = diffuseDot > 0.0f ? "
    "pow(diffuseDot,power) : 0.0f; else diffuseDot = 1.0f; } "
    "float enabled = saturate(light.w); "
    "float diffuse = diffuseDot*enabled*factor; "
    "float specular = 0.0f; "
    "if (normalDotLight >= 0.0f && light.w > 1.0f && light.w < 3.0f) { "
    "float3 halfVector = direction+float3(0.0f,0.0f,1.0f); "
    "float halfLength = length(halfVector); "
    "if (halfLength > 0.00001f) halfVector /= halfLength; "
    "else halfVector = float3(0.0f,0.0f,1.0f); "
    "float normalDotHalf = max(dot(normal,halfVector),0.00001f); "
    "specular = (power > 0.0f ? pow(normalDotHalf,power) : 1.0f)*factor; } "
    "return float3(diffuse,specular,enabled*factor); } "
    "void main(float3 aPosition, float4 aColor, float2 aTexCoord, "
    "float3 aNormal, "
    "uniform float4x4 uModel, uniform float4x4 uView, "
    "uniform float4x4 uProjection, uniform float4x4 uNormalMatrix, "
    "uniform float4x4 uTextureMatrix, "
    "uniform float4 uTextureScaleOffset, uniform float uTextureMatrixMode, "
    "uniform float uUvProjection, uniform float3 uFogParams, "
    "uniform float3 uFogColor, uniform float4 uLightDirection0, "
    "uniform float4 uLightDirection1, uniform float4 uLightDirection2, "
    "uniform float4 uLightDirection3, "
    "uniform float4 uLightAttenuation0, uniform float4 uLightAttenuation1, "
    "uniform float4 uLightAttenuation2, uniform float4 uLightAttenuation3, "
    "uniform float4 uLightSpot0, uniform float4 uLightSpot1, "
    "uniform float4 uLightSpot2, uniform float4 uLightSpot3, "
    "uniform float uLightCutoff0, uniform float uLightCutoff1, "
    "uniform float uLightCutoff2, uniform float uLightCutoff3, "
    "uniform float4 uAmbientLight, uniform float2 uLightingAlpha, "
    "uniform float4 uMaterialAmbient, "
    "uniform float4 uMaterialDiffuse, uniform float4 uMaterialSpecular, "
    "uniform float3 uLightAmbient0, uniform float3 uLightAmbient1, "
    "uniform float3 uLightAmbient2, uniform float3 uLightAmbient3, "
    "uniform float3 uLightDiffuse0, "
    "uniform float3 uLightDiffuse1, uniform float3 uLightDiffuse2, "
    "uniform float3 uLightDiffuse3, uniform float3 uLightSpecular0, "
    "uniform float3 uLightSpecular1, uniform float3 uLightSpecular2, "
    "uniform float3 uLightSpecular3, uniform float4 uMaterialEmissive, "
    "float4 out vPosition : POSITION, float4 out vColor : COLOR, "
    "float3 out vTexCoord : TEXCOORD0, float out vFog : TEXCOORD1, "
    "float3 out vFogColor : TEXCOORD2, "
    "float3 out vSpecular : TEXCOORD3) { "
    "float4 p = float4(aPosition, 1.0f); "
    "float4 uvSource = float4(aTexCoord, 0.0f, 1.0f); "
    "float4 source = p * (1.0f-uUvProjection) + "
    "uvSource * uUvProjection; "
    "float3 projected = mul(source, uTextureMatrix).xyz; "
    "float3 direct = float3(aTexCoord * uTextureScaleOffset.xy + "
    "uTextureScaleOffset.zw, 1.0f); "
    "projected.xy *= uTextureScaleOffset.xy; "
    "float4 eye = mul(mul(p, uModel), uView); "
    "vPosition = mul(eye, uProjection); "
    "float3 normal = normalize(mul(float4(aNormal, 0.0f), "
    "uNormalMatrix).xyz); "
    "float3 light0 = geTextureLight(normal, eye.xyz, uLightDirection0, "
    "uLightAttenuation0, uLightSpot0, uLightCutoff0, "
    "uMaterialSpecular.w); "
    "float3 light1 = geTextureLight(normal, eye.xyz, uLightDirection1, "
    "uLightAttenuation1, uLightSpot1, uLightCutoff1, "
    "uMaterialSpecular.w); "
    "float3 light2 = geTextureLight(normal, eye.xyz, uLightDirection2, "
    "uLightAttenuation2, uLightSpot2, uLightCutoff2, "
    "uMaterialSpecular.w); "
    "float3 light3 = geTextureLight(normal, eye.xyz, uLightDirection3, "
    "uLightAttenuation3, uLightSpot3, uLightCutoff3, "
    "uMaterialSpecular.w); "
    "float3 materialAmbient = uMaterialAmbient.rgb * "
    "(1.0f-uMaterialAmbient.w) + aColor.rgb*uMaterialAmbient.w; "
    "float3 materialDiffuse = uMaterialDiffuse.rgb * "
    "(1.0f-uMaterialDiffuse.w) + aColor.rgb*uMaterialDiffuse.w; "
    "float3 materialSpecular = uMaterialSpecular.rgb * "
    "(1.0f-uMaterialEmissive.w) + aColor.rgb*uMaterialEmissive.w; "
    "float3 litBase = saturate(uMaterialEmissive.rgb + "
    "(uAmbientLight.rgb + light0.z*uLightAmbient0 + "
    "light1.z*uLightAmbient1 + light2.z*uLightAmbient2 + "
    "light3.z*uLightAmbient3)*materialAmbient + "
    "(light0.x*uLightDiffuse0 + light1.x*uLightDiffuse1 + "
    "light2.x*uLightDiffuse2 + light3.x*uLightDiffuse3)*materialDiffuse); "
    "float3 litSpecular = saturate((light0.y*uLightSpecular0 + "
    "light1.y*uLightSpecular1 + light2.y*uLightSpecular2 + "
    "light3.y*uLightSpecular3)*materialSpecular); "
    "float lightingEnabled = saturate(uAmbientLight.w); "
    "float separateSpecular = saturate(uAmbientLight.w-1.0f); "
    "float litAlpha = uLightingAlpha.x * (uMaterialAmbient.w*aColor.a + "
    "(1.0f-uMaterialAmbient.w)*uLightingAlpha.y); "
    "vColor = float4(saturate(litBase + "
    "litSpecular*(1.0f-separateSpecular)), litAlpha)*lightingEnabled + "
    "aColor*(1.0f-lightingEnabled); "
    "vSpecular = litSpecular*separateSpecular*lightingEnabled; "
    "vTexCoord = direct * (1.0f-uTextureMatrixMode) + "
    "projected * uTextureMatrixMode; "
    "vFog = saturate((uFogParams.x + eye.z) * uFogParams.y) * "
    "uFogParams.z + (1.0f-uFogParams.z); "
    "vFogColor = uFogColor; }";

static const char ge_texture_fragment_cg[] =
    "float4 main(float4 vColor : COLOR, float3 vTexCoord : TEXCOORD0, "
    "float vFog : TEXCOORD1, float3 vFogColor : TEXCOORD2, "
    "float3 vSpecular : TEXCOORD3, "
    "uniform sampler2D uTexture, uniform float uModulate, "
    "uniform float uTextureAlpha) : COLOR { "
    "float4 t = tex2D(uTexture, vTexCoord.xy / vTexCoord.z); "
    "float3 rgb = saturate(t.rgb * "
    "(uModulate * vColor.rgb + (1.0f-uModulate)) + vSpecular); "
    "float alpha = (1.0f-uTextureAlpha) * vColor.a + uTextureAlpha * "
    "t.a * (uModulate * vColor.a + (1.0f-uModulate)); "
    "float f = saturate(vFog); "
    "return float4(vFogColor*(1.0f-f)+rgb*f, alpha); }";

static const char ge_texture_alpha_fragment_cg[] =
    GE_ALPHA_HELPERS
    "float4 main(float4 vColor : COLOR, float3 vTexCoord : TEXCOORD0, "
    "float vFog : TEXCOORD1, float3 vFogColor : TEXCOORD2, "
    "float3 vSpecular : TEXCOORD3, "
    "uniform sampler2D uTexture, uniform float uModulate, "
    "uniform float uTextureAlpha, uniform float4 uAlphaTest, "
    "uniform float4 uAlphaMaskLo, uniform float4 uAlphaMaskHi) : COLOR { "
    "float4 t = tex2D(uTexture, vTexCoord.xy / vTexCoord.z); "
    "float3 rgb = saturate(t.rgb * "
    "(uModulate * vColor.rgb + (1.0f-uModulate)) + vSpecular); "
    "float alpha = (1.0f-uTextureAlpha) * vColor.a + uTextureAlpha * "
    "t.a * (uModulate * vColor.a + (1.0f-uModulate)); "
    "float4 result = float4(rgb, alpha); "
    "if (geAlphaPass(result.a,uAlphaTest,uAlphaMaskLo,uAlphaMaskHi)<0.5f) "
    "discard; "
    "float f = saturate(vFog); "
    "return float4(vFogColor*(1.0f-f)+result.rgb*f, result.a); }";

#undef GE_ALPHA_HELPERS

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

/* Releases exactly what a single, still-incomplete
   vitamips_vita_gxm_ge_init() attempt allocated -- compiled shaders, patcher
   registrations, programs, mapped vertex/texture memory and the PSP render
   target/depth/stencil surface -- in reverse order, and resets every field
   it touches back to its pre-attempt state (NULL / -1) so a retried
   ge_init() (or a later vitamips_vita_gxm_destroy() of the whole device)
   starts clean instead of leaking or double-releasing. Mirrors the
   guarded-by-existence teardown style of vitamips_vita_gxm_destroy(); does
   not touch anything outside what ge_init() itself owns. */
static void ge_init_rollback(VitaMipsVitaGxm *gxm)
{
  if (gxm->ext_target) {
    sceGxmDestroyRenderTarget(gxm->ext_target);
    gxm->ext_target = NULL;
  }
  vitamips_vita_gxm_free(gxm->ext_depth_uid);
  gxm->ext_depth_uid = -1;
  vitamips_vita_gxm_free(gxm->ext_stencil_uid);
  gxm->ext_stencil_uid = -1;

  if (gxm->psp_target) {
    sceGxmDestroyRenderTarget(gxm->psp_target);
    gxm->psp_target = NULL;
  }
  vitamips_vita_gxm_free(gxm->psp_depth_uid);
  gxm->psp_depth_uid = -1;
  vitamips_vita_gxm_free(gxm->psp_stencil_uid);
  gxm->psp_stencil_uid = -1;

  vitamips_vita_gxm_free(gxm->ge_vertex_uid);
  gxm->ge_vertex_uid = -1;
  gxm->ge_vertices = NULL;
  vitamips_vita_gxm_free(gxm->ge_texture_uid);
  gxm->ge_texture_uid = -1;
  gxm->ge_texture_memory = NULL;

  if (gxm->ge_fragment_no_color_program) {
    sceGxmShaderPatcherReleaseFragmentProgram(
        gxm->patcher, gxm->ge_fragment_no_color_program);
    gxm->ge_fragment_no_color_program = NULL;
  }
  if (gxm->ge_alpha_fragment_3d_program) {
    sceGxmShaderPatcherReleaseFragmentProgram(
        gxm->patcher, gxm->ge_alpha_fragment_3d_program);
    gxm->ge_alpha_fragment_3d_program = NULL;
  }
  if (gxm->ge_fragment_3d_program) {
    sceGxmShaderPatcherReleaseFragmentProgram(gxm->patcher,
                                              gxm->ge_fragment_3d_program);
    gxm->ge_fragment_3d_program = NULL;
  }
  if (gxm->ge_texture_alpha_fragment_3d_program) {
    sceGxmShaderPatcherReleaseFragmentProgram(
        gxm->patcher, gxm->ge_texture_alpha_fragment_3d_program);
    gxm->ge_texture_alpha_fragment_3d_program = NULL;
  }
  if (gxm->ge_texture_fragment_3d_program) {
    sceGxmShaderPatcherReleaseFragmentProgram(
        gxm->patcher, gxm->ge_texture_fragment_3d_program);
    gxm->ge_texture_fragment_3d_program = NULL;
  }
  if (gxm->ge_texture_alpha_fragment_program) {
    sceGxmShaderPatcherReleaseFragmentProgram(
        gxm->patcher, gxm->ge_texture_alpha_fragment_program);
    gxm->ge_texture_alpha_fragment_program = NULL;
  }
  if (gxm->ge_texture_fragment_program) {
    sceGxmShaderPatcherReleaseFragmentProgram(
        gxm->patcher, gxm->ge_texture_fragment_program);
    gxm->ge_texture_fragment_program = NULL;
  }
  if (gxm->ge_alpha_fragment_program) {
    sceGxmShaderPatcherReleaseFragmentProgram(gxm->patcher,
                                              gxm->ge_alpha_fragment_program);
    gxm->ge_alpha_fragment_program = NULL;
  }
  if (gxm->ge_fragment_program) {
    sceGxmShaderPatcherReleaseFragmentProgram(gxm->patcher,
                                              gxm->ge_fragment_program);
    gxm->ge_fragment_program = NULL;
  }
  if (gxm->ge_vertex_3d_program) {
    sceGxmShaderPatcherReleaseVertexProgram(gxm->patcher,
                                            gxm->ge_vertex_3d_program);
    gxm->ge_vertex_3d_program = NULL;
  }
  if (gxm->ge_texture_vertex_3d_program) {
    sceGxmShaderPatcherReleaseVertexProgram(
        gxm->patcher, gxm->ge_texture_vertex_3d_program);
    gxm->ge_texture_vertex_3d_program = NULL;
  }
  if (gxm->ge_texture_vertex_program) {
    sceGxmShaderPatcherReleaseVertexProgram(gxm->patcher,
                                            gxm->ge_texture_vertex_program);
    gxm->ge_texture_vertex_program = NULL;
  }
  if (gxm->ge_vertex_program) {
    sceGxmShaderPatcherReleaseVertexProgram(gxm->patcher,
                                            gxm->ge_vertex_program);
    gxm->ge_vertex_program = NULL;
  }

  if (gxm->ge_texture_alpha_fragment_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher,
                                        gxm->ge_texture_alpha_fragment_id);
  gxm->ge_texture_alpha_fragment_id = NULL;
  free(gxm->ge_texture_alpha_fragment_gxp);
  gxm->ge_texture_alpha_fragment_gxp = NULL;
  if (gxm->ge_texture_fragment_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher,
                                        gxm->ge_texture_fragment_id);
  gxm->ge_texture_fragment_id = NULL;
  free(gxm->ge_texture_fragment_gxp);
  gxm->ge_texture_fragment_gxp = NULL;
  if (gxm->ge_texture_vertex_3d_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher,
                                        gxm->ge_texture_vertex_3d_id);
  gxm->ge_texture_vertex_3d_id = NULL;
  free(gxm->ge_texture_vertex_3d_gxp);
  gxm->ge_texture_vertex_3d_gxp = NULL;
  if (gxm->ge_texture_vertex_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher,
                                        gxm->ge_texture_vertex_id);
  gxm->ge_texture_vertex_id = NULL;
  free(gxm->ge_texture_vertex_gxp);
  gxm->ge_texture_vertex_gxp = NULL;
  if (gxm->ge_alpha_fragment_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher,
                                        gxm->ge_alpha_fragment_id);
  gxm->ge_alpha_fragment_id = NULL;
  free(gxm->ge_alpha_fragment_gxp);
  gxm->ge_alpha_fragment_gxp = NULL;
  if (gxm->ge_fragment_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher, gxm->ge_fragment_id);
  gxm->ge_fragment_id = NULL;
  free(gxm->ge_fragment_gxp);
  gxm->ge_fragment_gxp = NULL;
  if (gxm->ge_vertex_3d_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher, gxm->ge_vertex_3d_id);
  gxm->ge_vertex_3d_id = NULL;
  free(gxm->ge_vertex_3d_gxp);
  gxm->ge_vertex_3d_gxp = NULL;
  if (gxm->ge_vertex_gxp)
    sceGxmShaderPatcherUnregisterProgram(gxm->patcher, gxm->ge_vertex_id);
  gxm->ge_vertex_id = NULL;
  free(gxm->ge_vertex_gxp);
  gxm->ge_vertex_gxp = NULL;
}

int vitamips_vita_gxm_ge_init(VitaMipsVitaGxm *gxm)
{
  SceGxmVertexAttribute attributes[2];
  SceGxmVertexAttribute attributes_3d[3];
  SceGxmVertexAttribute texture_attributes[3];
  SceGxmVertexAttribute texture_attributes_3d[4];
  SceGxmVertexStream stream;
  SceGxmBlendInfo no_color_blend;
  const SceGxmProgramParameter *position;
  const SceGxmProgramParameter *color;
  const SceGxmProgramParameter *position_3d;
  const SceGxmProgramParameter *color_3d;
  const SceGxmProgramParameter *normal_3d;
  const SceGxmProgramParameter *texture_position;
  const SceGxmProgramParameter *texture_color;
  const SceGxmProgramParameter *texture_coordinates;
  const SceGxmProgramParameter *texture_position_3d;
  const SceGxmProgramParameter *texture_color_3d;
  const SceGxmProgramParameter *texture_coordinates_3d;
  const SceGxmProgramParameter *texture_normal_3d;
  const SceGxmProgramParameter *texture_sampler;
  const SceGxmProgramParameter *texture_alpha_sampler;
  int result;

  if (!gxm->initialized || !gxm->patcher)
    return -1;
  if (gxm->ge_initialized)
    return 0;

  /* Try the on-disk cache for every fixed shader before touching
     vitaShaRK at all (ARCHITECTURE_PERFORMANCE_REVIEW.md P3): with no
     offline Cg compiler in this toolchain, caching the vitaShaRK output
     across starts is the reproducible way to skip the runtime compiler
     on a warm start. */
  gxm->last_stage = "load GE shaders from disk cache";
  gxm->ge_vertex_gxp =
      vitamips_vita_shader_disk_cache_load("ge_vertex", ge_vertex_cg);
  gxm->ge_vertex_3d_gxp = vitamips_vita_shader_disk_cache_load(
      "ge_vertex_3d", ge_vertex_3d_cg);
  gxm->ge_fragment_gxp =
      vitamips_vita_shader_disk_cache_load("ge_fragment", ge_fragment_cg);
  gxm->ge_alpha_fragment_gxp = vitamips_vita_shader_disk_cache_load(
      "ge_alpha_fragment", ge_alpha_fragment_cg);
  gxm->ge_texture_vertex_gxp = vitamips_vita_shader_disk_cache_load(
      "ge_texture_vertex", ge_texture_vertex_cg);
  gxm->ge_texture_vertex_3d_gxp = vitamips_vita_shader_disk_cache_load(
      "ge_texture_vertex_3d", ge_texture_vertex_3d_cg);
  gxm->ge_texture_fragment_gxp = vitamips_vita_shader_disk_cache_load(
      "ge_texture_fragment", ge_texture_fragment_cg);
  gxm->ge_texture_alpha_fragment_gxp = vitamips_vita_shader_disk_cache_load(
      "ge_texture_alpha_fragment", ge_texture_alpha_fragment_cg);

  /* A fully warm cache never initializes vitaShaRK/SceShaccCg -- init is
     deferred until here, the first shader that actually missed. */
  if (!gxm->shark_initialized &&
      (!gxm->ge_vertex_gxp || !gxm->ge_vertex_3d_gxp ||
       !gxm->ge_fragment_gxp || !gxm->ge_alpha_fragment_gxp ||
       !gxm->ge_texture_vertex_gxp || !gxm->ge_texture_vertex_3d_gxp ||
       !gxm->ge_texture_fragment_gxp ||
       !gxm->ge_texture_alpha_fragment_gxp)) {
    gxm->last_stage = "vitaShaRK init";
    result = shark_init(NULL);
    if (result < 0)
      result = shark_init("ur0:data/external/libshacccg.suprx");
    if (result < 0)
      return result;
    gxm->shark_initialized = 1;
  }

  if (gxm->shark_initialized)
    vitamips_vita_gxm_enable_shader_log();

  if (!gxm->ge_vertex_gxp) {
    gxm->last_stage = "compile GE vertex Cg";
    gxm->ge_vertex_gxp = compile_ge_shader(ge_vertex_cg, SHARK_VERTEX_SHADER);
    vitamips_vita_shader_disk_cache_store("ge_vertex", ge_vertex_cg,
                                          gxm->ge_vertex_gxp);
  }
  if (!gxm->ge_vertex_3d_gxp) {
    gxm->last_stage = "compile GE 3D vertex Cg";
    gxm->ge_vertex_3d_gxp = compile_ge_shader(ge_vertex_3d_cg,
                                              SHARK_VERTEX_SHADER);
    vitamips_vita_shader_disk_cache_store("ge_vertex_3d", ge_vertex_3d_cg,
                                          gxm->ge_vertex_3d_gxp);
  }
  if (!gxm->ge_fragment_gxp) {
    gxm->last_stage = "compile GE fragment Cg";
    gxm->ge_fragment_gxp = compile_ge_shader(ge_fragment_cg,
                                          SHARK_FRAGMENT_SHADER);
    vitamips_vita_shader_disk_cache_store("ge_fragment", ge_fragment_cg,
                                          gxm->ge_fragment_gxp);
  }
  if (!gxm->ge_alpha_fragment_gxp) {
    gxm->last_stage = "compile GE alpha fragment Cg";
    gxm->ge_alpha_fragment_gxp = compile_ge_shader(
        ge_alpha_fragment_cg, SHARK_FRAGMENT_SHADER);
    vitamips_vita_shader_disk_cache_store(
        "ge_alpha_fragment", ge_alpha_fragment_cg,
        gxm->ge_alpha_fragment_gxp);
  }
  if (!gxm->ge_texture_vertex_gxp) {
    gxm->last_stage = "compile GE texture vertex Cg";
    gxm->ge_texture_vertex_gxp = compile_ge_shader(
        ge_texture_vertex_cg, SHARK_VERTEX_SHADER);
    vitamips_vita_shader_disk_cache_store(
        "ge_texture_vertex", ge_texture_vertex_cg,
        gxm->ge_texture_vertex_gxp);
  }
  if (!gxm->ge_texture_vertex_3d_gxp) {
    gxm->last_stage = "compile GE texture 3D vertex Cg";
    gxm->ge_texture_vertex_3d_gxp = compile_ge_shader(
        ge_texture_vertex_3d_cg, SHARK_VERTEX_SHADER);
    vitamips_vita_shader_disk_cache_store(
        "ge_texture_vertex_3d", ge_texture_vertex_3d_cg,
        gxm->ge_texture_vertex_3d_gxp);
  }
  if (!gxm->ge_texture_fragment_gxp) {
    gxm->last_stage = "compile GE texture fragment Cg";
    gxm->ge_texture_fragment_gxp = compile_ge_shader(
        ge_texture_fragment_cg, SHARK_FRAGMENT_SHADER);
    vitamips_vita_shader_disk_cache_store(
        "ge_texture_fragment", ge_texture_fragment_cg,
        gxm->ge_texture_fragment_gxp);
  }
  if (!gxm->ge_texture_alpha_fragment_gxp) {
    gxm->last_stage = "compile GE texture alpha fragment Cg";
    gxm->ge_texture_alpha_fragment_gxp = compile_ge_shader(
        ge_texture_alpha_fragment_cg, SHARK_FRAGMENT_SHADER);
    vitamips_vita_shader_disk_cache_store(
        "ge_texture_alpha_fragment", ge_texture_alpha_fragment_cg,
        gxm->ge_texture_alpha_fragment_gxp);
  }

  if (!gxm->ge_vertex_gxp || !gxm->ge_vertex_3d_gxp ||
      !gxm->ge_fragment_gxp || !gxm->ge_alpha_fragment_gxp ||
      !gxm->ge_texture_vertex_gxp ||
      !gxm->ge_texture_vertex_3d_gxp ||
      !gxm->ge_texture_fragment_gxp ||
      !gxm->ge_texture_alpha_fragment_gxp) {
    result = -1;
    goto fail;
  }
  gxm->last_stage = "register GE vertex GXP";
  if ((result = sceGxmShaderPatcherRegisterProgram(
           gxm->patcher, gxm->ge_vertex_gxp, &gxm->ge_vertex_id)) < 0)
    goto fail;
  gxm->last_stage = "register GE 3D vertex GXP";
  if ((result = sceGxmShaderPatcherRegisterProgram(
           gxm->patcher, gxm->ge_vertex_3d_gxp,
           &gxm->ge_vertex_3d_id)) < 0)
    goto fail;
  gxm->last_stage = "register GE fragment GXP";
  if ((result = sceGxmShaderPatcherRegisterProgram(
           gxm->patcher, gxm->ge_fragment_gxp, &gxm->ge_fragment_id)) < 0)
    goto fail;
  gxm->last_stage = "register GE alpha fragment GXP";
  if ((result = sceGxmShaderPatcherRegisterProgram(
           gxm->patcher, gxm->ge_alpha_fragment_gxp,
           &gxm->ge_alpha_fragment_id)) < 0)
    goto fail;
  gxm->last_stage = "register GE texture vertex GXP";
  if ((result = sceGxmShaderPatcherRegisterProgram(
           gxm->patcher, gxm->ge_texture_vertex_gxp,
           &gxm->ge_texture_vertex_id)) < 0)
    goto fail;
  gxm->last_stage = "register GE texture 3D vertex GXP";
  if ((result = sceGxmShaderPatcherRegisterProgram(
           gxm->patcher, gxm->ge_texture_vertex_3d_gxp,
           &gxm->ge_texture_vertex_3d_id)) < 0)
    goto fail;
  gxm->last_stage = "register GE texture fragment GXP";
  if ((result = sceGxmShaderPatcherRegisterProgram(
           gxm->patcher, gxm->ge_texture_fragment_gxp,
           &gxm->ge_texture_fragment_id)) < 0)
    goto fail;
  gxm->last_stage = "register GE texture alpha fragment GXP";
  if ((result = sceGxmShaderPatcherRegisterProgram(
           gxm->patcher, gxm->ge_texture_alpha_fragment_gxp,
           &gxm->ge_texture_alpha_fragment_id)) < 0)
    goto fail;

  position = sceGxmProgramFindParameterByName(gxm->ge_vertex_gxp, "aPosition");
  color = sceGxmProgramFindParameterByName(gxm->ge_vertex_gxp, "aColor");
  position_3d = sceGxmProgramFindParameterByName(gxm->ge_vertex_3d_gxp,
                                                 "aPosition");
  color_3d = sceGxmProgramFindParameterByName(gxm->ge_vertex_3d_gxp,
                                              "aColor");
  normal_3d = sceGxmProgramFindParameterByName(gxm->ge_vertex_3d_gxp,
                                               "aNormal");
  texture_position = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_gxp, "aPosition");
  texture_color = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_gxp, "aColor");
  texture_coordinates = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_gxp, "aTexCoord");
  texture_position_3d = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "aPosition");
  texture_color_3d = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "aColor");
  texture_coordinates_3d = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "aTexCoord");
  texture_normal_3d = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "aNormal");
  texture_sampler = sceGxmProgramFindParameterByName(
      gxm->ge_texture_fragment_gxp, "uTexture");
  texture_alpha_sampler = sceGxmProgramFindParameterByName(
      gxm->ge_texture_alpha_fragment_gxp, "uTexture");
  gxm->ge_texture_modulate_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_fragment_gxp, "uModulate");
  gxm->ge_texture_alpha_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_fragment_gxp, "uTextureAlpha");
  gxm->ge_alpha_test_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_alpha_fragment_gxp, "uAlphaTest");
  gxm->ge_alpha_mask_lo_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_alpha_fragment_gxp, "uAlphaMaskLo");
  gxm->ge_alpha_mask_hi_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_alpha_fragment_gxp, "uAlphaMaskHi");
  gxm->ge_texture_alpha_test_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_alpha_fragment_gxp, "uAlphaTest");
  gxm->ge_texture_alpha_mask_lo_parameter =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_alpha_fragment_gxp, "uAlphaMaskLo");
  gxm->ge_texture_alpha_mask_hi_parameter =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_alpha_fragment_gxp, "uAlphaMaskHi");
  gxm->ge_texture_alpha_modulate_parameter =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_alpha_fragment_gxp, "uModulate");
  gxm->ge_texture_alpha_component_parameter =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_alpha_fragment_gxp, "uTextureAlpha");
  gxm->ge_model_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uModel");
  gxm->ge_view_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uView");
  gxm->ge_projection_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uProjection");
  gxm->ge_normal_matrix_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uNormalMatrix");
  gxm->ge_fog_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uFogParams");
  gxm->ge_fog_color_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uFogColor");
  gxm->ge_light_direction_parameter[0] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightDirection0");
  gxm->ge_light_direction_parameter[1] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightDirection1");
  gxm->ge_light_direction_parameter[2] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightDirection2");
  gxm->ge_light_direction_parameter[3] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightDirection3");
  gxm->ge_light_attenuation_parameter[0] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightAttenuation0");
  gxm->ge_light_attenuation_parameter[1] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightAttenuation1");
  gxm->ge_light_attenuation_parameter[2] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightAttenuation2");
  gxm->ge_light_attenuation_parameter[3] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightAttenuation3");
  gxm->ge_light_spot_parameter[0] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightSpot0");
  gxm->ge_light_spot_parameter[1] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightSpot1");
  gxm->ge_light_spot_parameter[2] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightSpot2");
  gxm->ge_light_spot_parameter[3] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightSpot3");
  gxm->ge_light_cutoff_parameter[0] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightCutoff0");
  gxm->ge_light_cutoff_parameter[1] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightCutoff1");
  gxm->ge_light_cutoff_parameter[2] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightCutoff2");
  gxm->ge_light_cutoff_parameter[3] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightCutoff3");
  gxm->ge_ambient_light_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uAmbientLight");
  gxm->ge_lighting_alpha_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightingAlpha");
  gxm->ge_material_ambient_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uMaterialAmbient");
  gxm->ge_material_diffuse_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uMaterialDiffuse");
  gxm->ge_light_ambient_parameter[0] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightAmbient0");
  gxm->ge_light_ambient_parameter[1] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightAmbient1");
  gxm->ge_light_ambient_parameter[2] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightAmbient2");
  gxm->ge_light_ambient_parameter[3] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightAmbient3");
  gxm->ge_light_diffuse_parameter[0] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightDiffuse0");
  gxm->ge_light_diffuse_parameter[1] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightDiffuse1");
  gxm->ge_light_diffuse_parameter[2] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightDiffuse2");
  gxm->ge_light_diffuse_parameter[3] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightDiffuse3");
  gxm->ge_material_specular_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uMaterialSpecular");
  gxm->ge_light_specular_parameter[0] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightSpecular0");
  gxm->ge_light_specular_parameter[1] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightSpecular1");
  gxm->ge_light_specular_parameter[2] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightSpecular2");
  gxm->ge_light_specular_parameter[3] = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uLightSpecular3");
  gxm->ge_material_emissive_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uMaterialEmissive");
  gxm->ge_texture_model_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uModel");
  gxm->ge_texture_view_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uView");
  gxm->ge_texture_projection_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uProjection");
  gxm->ge_texture_normal_matrix_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uNormalMatrix");
  gxm->ge_texture_fog_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uFogParams");
  gxm->ge_texture_fog_color_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uFogColor");
  gxm->ge_texture_light_direction_parameter[0] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightDirection0");
  gxm->ge_texture_light_direction_parameter[1] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightDirection1");
  gxm->ge_texture_light_direction_parameter[2] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightDirection2");
  gxm->ge_texture_light_direction_parameter[3] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightDirection3");
  gxm->ge_texture_light_attenuation_parameter[0] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightAttenuation0");
  gxm->ge_texture_light_attenuation_parameter[1] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightAttenuation1");
  gxm->ge_texture_light_attenuation_parameter[2] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightAttenuation2");
  gxm->ge_texture_light_attenuation_parameter[3] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightAttenuation3");
  gxm->ge_texture_light_spot_parameter[0] = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uLightSpot0");
  gxm->ge_texture_light_spot_parameter[1] = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uLightSpot1");
  gxm->ge_texture_light_spot_parameter[2] = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uLightSpot2");
  gxm->ge_texture_light_spot_parameter[3] = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uLightSpot3");
  gxm->ge_texture_light_cutoff_parameter[0] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightCutoff0");
  gxm->ge_texture_light_cutoff_parameter[1] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightCutoff1");
  gxm->ge_texture_light_cutoff_parameter[2] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightCutoff2");
  gxm->ge_texture_light_cutoff_parameter[3] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightCutoff3");
  gxm->ge_texture_ambient_light_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uAmbientLight");
  gxm->ge_texture_lighting_alpha_parameter =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightingAlpha");
  gxm->ge_texture_material_ambient_parameter =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uMaterialAmbient");
  gxm->ge_texture_material_diffuse_parameter =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uMaterialDiffuse");
  gxm->ge_texture_light_ambient_parameter[0] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightAmbient0");
  gxm->ge_texture_light_ambient_parameter[1] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightAmbient1");
  gxm->ge_texture_light_ambient_parameter[2] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightAmbient2");
  gxm->ge_texture_light_ambient_parameter[3] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightAmbient3");
  gxm->ge_texture_light_diffuse_parameter[0] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightDiffuse0");
  gxm->ge_texture_light_diffuse_parameter[1] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightDiffuse1");
  gxm->ge_texture_light_diffuse_parameter[2] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightDiffuse2");
  gxm->ge_texture_light_diffuse_parameter[3] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightDiffuse3");
  gxm->ge_texture_material_specular_parameter =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uMaterialSpecular");
  gxm->ge_texture_light_specular_parameter[0] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightSpecular0");
  gxm->ge_texture_light_specular_parameter[1] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightSpecular1");
  gxm->ge_texture_light_specular_parameter[2] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightSpecular2");
  gxm->ge_texture_light_specular_parameter[3] =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uLightSpecular3");
  gxm->ge_texture_material_emissive_parameter =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_vertex_3d_gxp, "uMaterialEmissive");
  gxm->ge_texture_matrix_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uTextureMatrix");
  gxm->ge_texture_scale_offset_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uTextureScaleOffset");
  gxm->ge_texture_matrix_mode_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uTextureMatrixMode");
  gxm->ge_texture_uv_projection_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uUvProjection");
  if (!position || !color || !position_3d || !color_3d || !normal_3d ||
      !texture_position || !texture_color || !texture_coordinates ||
      !texture_position_3d || !texture_color_3d ||
      !texture_coordinates_3d || !texture_normal_3d ||
      !texture_sampler || !texture_alpha_sampler ||
      !gxm->ge_texture_modulate_parameter ||
      !gxm->ge_texture_alpha_parameter ||
      !gxm->ge_alpha_test_parameter ||
      !gxm->ge_alpha_mask_lo_parameter ||
      !gxm->ge_alpha_mask_hi_parameter ||
      !gxm->ge_texture_alpha_test_parameter ||
      !gxm->ge_texture_alpha_mask_lo_parameter ||
      !gxm->ge_texture_alpha_mask_hi_parameter ||
      !gxm->ge_texture_alpha_modulate_parameter ||
      !gxm->ge_texture_alpha_component_parameter ||
      !gxm->ge_model_parameter ||
      !gxm->ge_view_parameter || !gxm->ge_projection_parameter ||
      !gxm->ge_normal_matrix_parameter ||
      !gxm->ge_fog_parameter || !gxm->ge_fog_color_parameter ||
      !gxm->ge_light_direction_parameter[0] ||
      !gxm->ge_light_direction_parameter[1] ||
      !gxm->ge_light_direction_parameter[2] ||
      !gxm->ge_light_direction_parameter[3] ||
      !gxm->ge_light_attenuation_parameter[0] ||
      !gxm->ge_light_attenuation_parameter[1] ||
      !gxm->ge_light_attenuation_parameter[2] ||
      !gxm->ge_light_attenuation_parameter[3] ||
      !gxm->ge_light_spot_parameter[0] ||
      !gxm->ge_light_spot_parameter[1] ||
      !gxm->ge_light_spot_parameter[2] ||
      !gxm->ge_light_spot_parameter[3] ||
      !gxm->ge_light_cutoff_parameter[0] ||
      !gxm->ge_light_cutoff_parameter[1] ||
      !gxm->ge_light_cutoff_parameter[2] ||
      !gxm->ge_light_cutoff_parameter[3] ||
      !gxm->ge_ambient_light_parameter ||
      !gxm->ge_lighting_alpha_parameter ||
      !gxm->ge_material_ambient_parameter ||
      !gxm->ge_material_diffuse_parameter ||
      !gxm->ge_light_ambient_parameter[0] ||
      !gxm->ge_light_ambient_parameter[1] ||
      !gxm->ge_light_ambient_parameter[2] ||
      !gxm->ge_light_ambient_parameter[3] ||
      !gxm->ge_light_diffuse_parameter[0] ||
      !gxm->ge_light_diffuse_parameter[1] ||
      !gxm->ge_light_diffuse_parameter[2] ||
      !gxm->ge_light_diffuse_parameter[3] ||
      !gxm->ge_material_specular_parameter ||
      !gxm->ge_light_specular_parameter[0] ||
      !gxm->ge_light_specular_parameter[1] ||
      !gxm->ge_light_specular_parameter[2] ||
      !gxm->ge_light_specular_parameter[3] ||
      !gxm->ge_material_emissive_parameter ||
      !gxm->ge_texture_model_parameter ||
      !gxm->ge_texture_view_parameter ||
      !gxm->ge_texture_projection_parameter ||
      !gxm->ge_texture_normal_matrix_parameter ||
      !gxm->ge_texture_fog_parameter ||
      !gxm->ge_texture_fog_color_parameter ||
      !gxm->ge_texture_light_direction_parameter[0] ||
      !gxm->ge_texture_light_direction_parameter[1] ||
      !gxm->ge_texture_light_direction_parameter[2] ||
      !gxm->ge_texture_light_direction_parameter[3] ||
      !gxm->ge_texture_light_attenuation_parameter[0] ||
      !gxm->ge_texture_light_attenuation_parameter[1] ||
      !gxm->ge_texture_light_attenuation_parameter[2] ||
      !gxm->ge_texture_light_attenuation_parameter[3] ||
      !gxm->ge_texture_light_spot_parameter[0] ||
      !gxm->ge_texture_light_spot_parameter[1] ||
      !gxm->ge_texture_light_spot_parameter[2] ||
      !gxm->ge_texture_light_spot_parameter[3] ||
      !gxm->ge_texture_light_cutoff_parameter[0] ||
      !gxm->ge_texture_light_cutoff_parameter[1] ||
      !gxm->ge_texture_light_cutoff_parameter[2] ||
      !gxm->ge_texture_light_cutoff_parameter[3] ||
      !gxm->ge_texture_ambient_light_parameter ||
      !gxm->ge_texture_lighting_alpha_parameter ||
      !gxm->ge_texture_material_ambient_parameter ||
      !gxm->ge_texture_material_diffuse_parameter ||
      !gxm->ge_texture_light_ambient_parameter[0] ||
      !gxm->ge_texture_light_ambient_parameter[1] ||
      !gxm->ge_texture_light_ambient_parameter[2] ||
      !gxm->ge_texture_light_ambient_parameter[3] ||
      !gxm->ge_texture_light_diffuse_parameter[0] ||
      !gxm->ge_texture_light_diffuse_parameter[1] ||
      !gxm->ge_texture_light_diffuse_parameter[2] ||
      !gxm->ge_texture_light_diffuse_parameter[3] ||
      !gxm->ge_texture_material_specular_parameter ||
      !gxm->ge_texture_light_specular_parameter[0] ||
      !gxm->ge_texture_light_specular_parameter[1] ||
      !gxm->ge_texture_light_specular_parameter[2] ||
      !gxm->ge_texture_light_specular_parameter[3] ||
      !gxm->ge_texture_material_emissive_parameter ||
      !gxm->ge_texture_matrix_parameter ||
      !gxm->ge_texture_scale_offset_parameter ||
      !gxm->ge_texture_matrix_mode_parameter ||
      !gxm->ge_texture_uv_projection_parameter) {
    result = -1;
    goto fail;
  }
  memset(attributes, 0, sizeof(attributes));
  attributes[0].streamIndex = 0;
  attributes[0].offset = offsetof(VitaMipsGeVertex, x);
  attributes[0].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
  attributes[0].componentCount = 3;
  attributes[0].regIndex = sceGxmProgramParameterGetResourceIndex(position);
  attributes[1].streamIndex = 0;
  attributes[1].offset = offsetof(VitaMipsGeVertex, color);
  attributes[1].format = SCE_GXM_ATTRIBUTE_FORMAT_U8N;
  attributes[1].componentCount = 4;
  attributes[1].regIndex = sceGxmProgramParameterGetResourceIndex(color);
  memcpy(attributes_3d, attributes, sizeof(attributes));
  attributes_3d[0].regIndex =
      sceGxmProgramParameterGetResourceIndex(position_3d);
  attributes_3d[1].regIndex =
      sceGxmProgramParameterGetResourceIndex(color_3d);
  memset(&attributes_3d[2], 0, sizeof(attributes_3d[2]));
  attributes_3d[2].streamIndex = 0;
  attributes_3d[2].offset = offsetof(VitaMipsGeVertex, nx);
  attributes_3d[2].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
  attributes_3d[2].componentCount = 3;
  attributes_3d[2].regIndex =
      sceGxmProgramParameterGetResourceIndex(normal_3d);
  memcpy(texture_attributes, attributes, sizeof(attributes));
  texture_attributes[0].regIndex =
      sceGxmProgramParameterGetResourceIndex(texture_position);
  texture_attributes[1].regIndex =
      sceGxmProgramParameterGetResourceIndex(texture_color);
  memset(&texture_attributes[2], 0, sizeof(texture_attributes[2]));
  texture_attributes[2].streamIndex = 0;
  texture_attributes[2].offset = offsetof(VitaMipsGeVertex, u);
  texture_attributes[2].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
  texture_attributes[2].componentCount = 2;
  texture_attributes[2].regIndex =
      sceGxmProgramParameterGetResourceIndex(texture_coordinates);
  memcpy(texture_attributes_3d, texture_attributes,
         sizeof(texture_attributes));
  texture_attributes_3d[0].regIndex =
      sceGxmProgramParameterGetResourceIndex(texture_position_3d);
  texture_attributes_3d[1].regIndex =
      sceGxmProgramParameterGetResourceIndex(texture_color_3d);
  texture_attributes_3d[2].regIndex =
      sceGxmProgramParameterGetResourceIndex(texture_coordinates_3d);
  memset(&texture_attributes_3d[3], 0, sizeof(texture_attributes_3d[3]));
  texture_attributes_3d[3].streamIndex = 0;
  texture_attributes_3d[3].offset = offsetof(VitaMipsGeVertex, nx);
  texture_attributes_3d[3].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
  texture_attributes_3d[3].componentCount = 3;
  texture_attributes_3d[3].regIndex =
      sceGxmProgramParameterGetResourceIndex(texture_normal_3d);
  gxm->ge_inv_half_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_gxp, "uInvHalf");
  gxm->ge_texture_inv_half_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_gxp, "uInvHalf");
  gxm->ge_texture_sampler =
      sceGxmProgramParameterGetResourceIndex(texture_sampler);
  gxm->ge_texture_alpha_sampler =
      sceGxmProgramParameterGetResourceIndex(texture_alpha_sampler);
  memset(&stream, 0, sizeof(stream));
  stream.stride = sizeof(VitaMipsGeVertex);
  stream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;

  gxm->last_stage = "create GE vertex program";
  if ((result = sceGxmShaderPatcherCreateVertexProgram(
           gxm->patcher, gxm->ge_vertex_id, attributes, 2, &stream, 1,
           &gxm->ge_vertex_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE texture vertex program";
  if ((result = sceGxmShaderPatcherCreateVertexProgram(
           gxm->patcher, gxm->ge_texture_vertex_id, texture_attributes, 3,
           &stream, 1, &gxm->ge_texture_vertex_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE texture 3D vertex program";
  if ((result = sceGxmShaderPatcherCreateVertexProgram(
           gxm->patcher, gxm->ge_texture_vertex_3d_id,
           texture_attributes_3d, 4, &stream, 1,
           &gxm->ge_texture_vertex_3d_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE 3D vertex program";
  if ((result = sceGxmShaderPatcherCreateVertexProgram(
           gxm->patcher, gxm->ge_vertex_3d_id, attributes_3d, 3, &stream, 1,
           &gxm->ge_vertex_3d_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_fragment_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, NULL, gxm->ge_vertex_gxp,
           &gxm->ge_fragment_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE alpha fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_alpha_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, NULL, gxm->ge_vertex_gxp,
           &gxm->ge_alpha_fragment_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE texture fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_texture_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, NULL, gxm->ge_texture_vertex_gxp,
           &gxm->ge_texture_fragment_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE texture alpha fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_texture_alpha_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, NULL, gxm->ge_texture_vertex_gxp,
           &gxm->ge_texture_alpha_fragment_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE texture 3D fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_texture_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, NULL, gxm->ge_texture_vertex_3d_gxp,
           &gxm->ge_texture_fragment_3d_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE texture alpha 3D fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_texture_alpha_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, NULL, gxm->ge_texture_vertex_3d_gxp,
           &gxm->ge_texture_alpha_fragment_3d_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE 3D fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, NULL, gxm->ge_vertex_3d_gxp,
           &gxm->ge_fragment_3d_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE alpha 3D fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_alpha_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, NULL, gxm->ge_vertex_3d_gxp,
           &gxm->ge_alpha_fragment_3d_program)) < 0)
    goto fail;
  memset(&no_color_blend, 0, sizeof(no_color_blend));
  no_color_blend.colorMask = SCE_GXM_COLOR_MASK_NONE;
  no_color_blend.colorFunc = SCE_GXM_BLEND_FUNC_ADD;
  no_color_blend.alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
  no_color_blend.colorSrc = SCE_GXM_BLEND_FACTOR_ONE;
  no_color_blend.alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
  gxm->last_stage = "create GE no-color fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_fragment_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, &no_color_blend, gxm->ge_vertex_gxp,
           &gxm->ge_fragment_no_color_program)) < 0)
    goto fail;
  gxm->ge_vertices = vitamips_vita_gxm_alloc(
      VITAMIPS_GXM_GE_VERTEX_ARENAS * VITAMIPS_GXM_GE_VERTEX_CAPACITY *
          sizeof(VitaMipsGeVertex),
      SCE_GXM_MEMORY_ATTRIB_READ, &gxm->ge_vertex_uid);
  gxm->ge_texture_memory = vitamips_vita_gxm_alloc(
      VITAMIPS_GXM_GE_TEXTURE_CAPACITY, SCE_GXM_MEMORY_ATTRIB_READ,
      &gxm->ge_texture_uid);
  if (!gxm->ge_vertices || !gxm->ge_texture_memory) {
    result = -1;
    goto fail;
  }
  {
    uint32_t arena;
    volatile unsigned int *notification_region =
        sceGxmGetNotificationRegion();
    vitamips_gpu_arena_pool_init(&gxm->ge_vertex_arena_pool,
                                 VITAMIPS_GXM_GE_VERTEX_ARENAS,
                                 VITAMIPS_GXM_GE_VERTEX_CAPACITY);
    gxm->ge_fence_next = 1u;
    gxm->ge_vertex_arena_stalls = 0u;
    gxm->ge_vertex_high_water = 0u;
    for (arena = 0u; arena < VITAMIPS_GXM_GE_VERTEX_ARENAS; arena++) {
      gxm->ge_vertex_notifications[arena].address =
          notification_region + arena;
      gxm->ge_vertex_notifications[arena].value = 0u;
    }
  }
  {
    SceGxmRenderTargetParams target;
    void *depth;
    void *stencil;
    memset(&target, 0, sizeof(target));
    /* GXM render targets want 32-aligned dimensions; 272 is not. Create
       the target one tile taller and restrict every scene to the real
       272 rows through the valid region, so fragment processing never
       touches memory past the framebuffer. */
    target.width = VITAMIPS_GXM_PSP_WIDTH;
    target.height = 288u;
    target.scenesPerFrame = 1;
    target.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
    target.driverMemBlock = -1;
    gxm->last_stage = "create PSP render target";
    if ((result = sceGxmCreateRenderTarget(&target, &gxm->psp_target)) < 0)
      goto fail;
    depth = vitamips_vita_gxm_alloc(
        VITAMIPS_GXM_PSP_WIDTH * 288u * 4u,
        SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE,
        &gxm->psp_depth_uid);
    stencil = vitamips_vita_gxm_alloc(
        VITAMIPS_GXM_PSP_WIDTH * 288u * 4u,
        SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE,
        &gxm->psp_stencil_uid);
    if (!depth || !stencil) {
      result = -1;
      goto fail;
    }
    gxm->last_stage = "init PSP depth surface";
    if ((result = sceGxmDepthStencilSurfaceInit(
             &gxm->psp_depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
             SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, VITAMIPS_GXM_PSP_WIDTH,
             depth, stencil)) < 0)
      goto fail;
    /* PSP depth/stencil is persistent memory: contents survive every list
       segmentation (stall/resume, target switch, arena rotation). Without
       force load/store GXM discards tile depth at each scene boundary --
       which is exactly how the depth-tested draws after 8182108's real
       mid-list stalls silently vanished (bisected on hardware). */
    sceGxmDepthStencilSurfaceSetForceLoadMode(
        &gxm->psp_depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(
        &gxm->psp_depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
  }
  {
    SceGxmRenderTargetParams target;
    void *depth;
    void *stencil;
    memset(&target, 0, sizeof(target));
    /* 544 is already 32-aligned, so unlike the PSP target no padding row
       block is needed. See gxm_internal.h for why extended GE scenes must
       not share gxm->target with the scanout/presenter. */
    target.width = VITAMIPS_GXM_WIDTH;
    target.height = VITAMIPS_GXM_HEIGHT;
    target.scenesPerFrame = 1;
    target.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
    target.driverMemBlock = -1;
    gxm->last_stage = "create extended render target";
    if ((result = sceGxmCreateRenderTarget(&target, &gxm->ext_target)) < 0)
      goto fail;
    depth = vitamips_vita_gxm_alloc(
        VITAMIPS_GXM_WIDTH * VITAMIPS_GXM_HEIGHT * 4u,
        SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE,
        &gxm->ext_depth_uid);
    stencil = vitamips_vita_gxm_alloc(
        VITAMIPS_GXM_WIDTH * VITAMIPS_GXM_HEIGHT * 4u,
        SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE,
        &gxm->ext_stencil_uid);
    if (!depth || !stencil) {
      result = -1;
      goto fail;
    }
    gxm->last_stage = "init extended depth surface";
    if ((result = sceGxmDepthStencilSurfaceInit(
             &gxm->ext_depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
             SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, VITAMIPS_GXM_STRIDE,
             depth, stencil)) < 0)
      goto fail;
    /* Same persistence contract as psp_depth_surface: contents must survive
       every mid-list scene break (stall/resume, target switch, arena
       rotation). */
    sceGxmDepthStencilSurfaceSetForceLoadMode(
        &gxm->ext_depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
    sceGxmDepthStencilSurfaceSetForceStoreMode(
        &gxm->ext_depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
  }
  gxm->ge_initialized = 1;
  gxm->last_stage = "GE dynamic shader ready";
  return 0;

fail:
  /* Undo exactly what this attempt allocated/registered so a retried
     vitamips_vita_gxm_ge_init() (or vitamips_vita_gxm_destroy() on the
     surrounding gxm) starts from a clean slate instead of leaking the
     compiled shaders, patcher registrations, programs, mapped memory or
     the PSP render target this attempt already produced. */
  ge_init_rollback(gxm);
  return result;
}

/* Signal the fence protecting the vertex arena that is about to stop being
   current, and return the SceGxmNotification to hand to sceGxmEndScene() as
   the fragment notification. Must run at every real end-of-scene event
   (list end, suspend, and the mid-list target switch in ge_begin_scene) so
   the GPU marks the arena's fence complete only once it has actually
   finished reading it -- this is what replaces the previous "presentation
   calls sceGxmFinish" assumption, which was false. */
static SceGxmNotification *ge_vertex_arena_signal(VitaMipsVitaGxm *gxm)
{
  uint32_t arena =
      vitamips_gpu_arena_pool_current(&gxm->ge_vertex_arena_pool);
  uint32_t fence;
  SceGxmNotification *notification;
  if (arena == VITAMIPS_GPU_ARENA_FULL)
    return NULL;
  fence = gxm->ge_fence_next++;
  notification = &gxm->ge_vertex_notifications[arena];
  notification->value = fence;
  vitamips_gpu_arena_pool_retire(&gxm->ge_vertex_arena_pool, fence);
  return notification;
}

/* begin_list boundary: rotate to the next vertex arena in the fixed
   VITAMIPS_GXM_GE_VERTEX_ARENAS rotation, blocking on that arena's own
   notification only if the GPU has not yet finished the scene that last
   used it. This is never called by resume_list: a suspended list keeps
   writing into the arena the top-level begin_list already acquired, so the
   cursor (and the arena's identity) survives suspend/resume exactly like
   the old monotonic ge_vertex_cursor did, and an in-flight arena can never
   be reset mid-list. */
static int ge_vertex_arena_acquire(VitaMipsVitaGxm *gxm)
{
  uint32_t next =
      vitamips_gpu_arena_pool_peek_next(&gxm->ge_vertex_arena_pool);
  const SceGxmNotification *pending = &gxm->ge_vertex_notifications[next];
  uint32_t completed = pending->address ? *pending->address : 0u;
  uint32_t wait_fence;
  if (vitamips_gpu_arena_pool_acquire(&gxm->ge_vertex_arena_pool, completed,
                                      &wait_fence) == 0)
    return 0;
  gxm->ge_vertex_arena_stalls++;
  {
    SceGxmNotification wait_copy = *pending;
    wait_copy.value = wait_fence;
    sceGxmNotificationWait(&wait_copy);
  }
  return vitamips_gpu_arena_pool_acquire(&gxm->ge_vertex_arena_pool,
                                         wait_fence, NULL);
}

int vitamips_vita_gxm_ge_begin_list(VitaMipsVitaGxm *gxm)
{
  if (!gxm || !gxm->ge_initialized ||
      vitamips_vita_gxm_lock(gxm) < 0)
    return -1;
  if (gxm->ge_list_active) {
    vitamips_vita_gxm_unlock(gxm);
    return -1;
  }
  if (ge_vertex_arena_acquire(gxm) < 0) {
    vitamips_vita_gxm_unlock(gxm);
    return -1;
  }
  gxm->ge_list_active = 1;
  gxm->ge_scene_active = 0;
  return 0;
}

uint32_t vitamips_vita_gxm_ge_vertex_arena_stalls(const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_vertex_arena_stalls : 0u;
}

uint32_t vitamips_vita_gxm_ge_vertex_high_water(const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_vertex_high_water : 0u;
}

uint32_t vitamips_vita_gxm_ge_texture_cache_hits(
    const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_texture_cache_hits : 0u;
}

uint32_t vitamips_vita_gxm_ge_texture_cache_misses(
    const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_texture_cache_misses : 0u;
}

uint32_t vitamips_vita_gxm_ge_texture_cache_revalidated(
    const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_texture_cache_revalidated : 0u;
}

uint32_t vitamips_vita_gxm_ge_texture_cache_resets(
    const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_texture_cache_resets : 0u;
}

uint32_t vitamips_vita_gxm_ge_depth_target_switches(
    const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_depth_target_switches : 0u;
}

static VitaMipsGeVertex *ge_reserve_vertices(VitaMipsVitaGxm *gxm,
                                             uint32_t count)
{
  uint32_t arena =
      vitamips_gpu_arena_pool_current(&gxm->ge_vertex_arena_pool);
  uint32_t offset;
  if (arena == VITAMIPS_GPU_ARENA_FULL)
    return NULL;
  offset = vitamips_gpu_arena_pool_reserve(&gxm->ge_vertex_arena_pool, count);
  if (offset == VITAMIPS_GPU_ARENA_FULL)
    return NULL;
  if (offset + count > gxm->ge_vertex_high_water)
    gxm->ge_vertex_high_water = offset + count;
  return gxm->ge_vertices + arena * VITAMIPS_GXM_GE_VERTEX_CAPACITY + offset;
}

/* The current arena cannot satisfy count more vertices: retire its scene
   exactly like the mid-list target switch in ge_begin_scene() does (a real
   sceGxmEndScene() with the outgoing arena's completion notification, so the
   GPU marks it complete only once it has actually finished reading it),
   rotate to the next fenced arena (vitamips_gpu_arena_pool_acquire() via
   ge_vertex_arena_acquire(), which may stall on that arena's fence - counted
   by ge_vertex_arena_stalls exactly as at begin_list) and retry from a clean
   cursor. The caller's own ge_begin_scene() call (right after this returns)
   reopens the scene against the same render target; every draw already
   reapplies raster/scissor/viewport/programs unconditionally regardless of
   whether the scene is fresh or continuing, so nothing about the open
   target needs special preservation here. */
static VitaMipsGeVertex *ge_reserve_vertices_rotating(VitaMipsVitaGxm *gxm,
                                                      uint32_t count)
{
  VitaMipsGeVertex *destination = ge_reserve_vertices(gxm, count);
  if (destination)
    return destination;
  if (gxm->ge_scene_active) {
    gxm->last_stage = "GE endScene arena rotation";
    sceGxmEndScene(gxm->context, NULL, ge_vertex_arena_signal(gxm));
    gxm->ge_scene_active = 0;
  }
  if (ge_vertex_arena_acquire(gxm) < 0)
    return NULL;
  return ge_reserve_vertices(gxm, count);
}

static SceGxmColorFormat ge_frame_color_format(uint32_t psp_format)
{
  switch (psp_format) {
    case 0u: return SCE_GXM_COLOR_FORMAT_U5U6U5_BGR;
    case 1u: return SCE_GXM_COLOR_FORMAT_U1U5U5U5_ABGR;
    case 2u: return SCE_GXM_COLOR_FORMAT_U4U4U4U4_ABGR;
    default: return SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR;
  }
}

/* Scenes render into the PSP framebuffer and D16 depth bytes themselves.
   A color or depth-target change mid-list flushes the open scene. Stencil is
   the exception: GXM exposes no combined D16+S8 format, so stencil draws keep
   the existing private S8D24 surface until framebuffer-alpha aliasing is
   implemented as a separate fidelity block. */
static int ge_begin_scene(VitaMipsVitaGxm *gxm, void *frame_pixels,
                          uint32_t frame_stride, uint32_t frame_format,
                          void *depth_pixels, uint32_t depth_stride,
                          uint32_t depth_address, int private_stencil)
{
  int result;
  if (!gxm->ge_list_active || !frame_pixels || frame_stride == 0u ||
      frame_stride > VITAMIPS_GXM_PSP_MAX_STRIDE || frame_format > 3u)
    return -1;
  if (gxm->ge_scene_active) {
    if (gxm->ge_frame_pixels == frame_pixels &&
        gxm->ge_frame_stride == frame_stride &&
        gxm->ge_frame_format == frame_format &&
        gxm->ge_depth_pixels == depth_pixels &&
        gxm->ge_depth_stride == depth_stride &&
        gxm->ge_depth_private == private_stencil)
      return 0;
    gxm->last_stage = "GE endScene target switch";
    sceGxmEndScene(gxm->context, NULL, ge_vertex_arena_signal(gxm));
    gxm->ge_scene_active = 0;
  }
  /* An FBW of 960+ signals the Vita-extended 960x544 mode; those scenes
     use the full-resolution render target. Classic strides render at PSP
     resolution. */
  {
    int extended = frame_stride >= VITAMIPS_VITA_STRIDE;
    uint32_t width = extended ? VITAMIPS_GXM_WIDTH : VITAMIPS_GXM_PSP_WIDTH;
    uint32_t height = extended ? VITAMIPS_GXM_HEIGHT
                               : VITAMIPS_GXM_PSP_HEIGHT;
    gxm->last_stage = "GE frame surface";
    result = sceGxmColorSurfaceInit(
        &gxm->ge_frame_surface, ge_frame_color_format(frame_format),
        SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
        SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width, height, frame_stride,
        frame_pixels);
    if (result < 0)
      return result;
    if (!private_stencil && depth_pixels) {
      gxm->last_stage = "GE PSP D16 surface";
      result = sceGxmDepthStencilSurfaceInit(
          &gxm->ge_depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_D16,
          SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, depth_stride,
          depth_pixels, NULL);
      if (result < 0)
        return result;
      sceGxmDepthStencilSurfaceSetForceLoadMode(
          &gxm->ge_depth_surface,
          SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
      sceGxmDepthStencilSurfaceSetForceStoreMode(
          &gxm->ge_depth_surface,
          SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    }
    gxm->last_stage = "GE beginScene";
    {
      const SceGxmValidRegion valid = { width - 1u, height - 1u };
      SceGxmDepthStencilSurface *depth_surface =
          !private_stencil && depth_pixels ? &gxm->ge_depth_surface :
          (extended ? &gxm->ext_depth_surface : &gxm->psp_depth_surface);
      result = sceGxmBeginScene(
          gxm->context, 0, extended ? gxm->ext_target : gxm->psp_target,
          &valid,
          NULL, NULL, &gxm->ge_frame_surface,
          depth_surface);
    }
    gxm->ge_frame_extended = extended;
    {
      static uint32_t logged;
      static uint32_t last_stride;
      if (logged < 12u && frame_stride != last_stride) {
        logged++;
        last_stride = frame_stride;
        sceClibPrintf("[VitaMips] GE scene: stride=%u fmt=%u ext=%d "
                      "fb=%p\n", (unsigned)frame_stride,
                      (unsigned)frame_format, extended, frame_pixels);
      }
    }
  }
  if (result >= 0) {
    gxm->ge_scene_active = 1;
    gxm->ge_frame_pixels = frame_pixels;
    gxm->ge_frame_stride = frame_stride;
    gxm->ge_frame_format = frame_format;
    gxm->ge_depth_pixels = depth_pixels;
    gxm->ge_depth_stride = depth_stride;
    gxm->ge_depth_private = private_stencil;
    if (gxm->ge_depth_address_valid &&
        depth_address != gxm->ge_last_depth_address)
      gxm->ge_depth_target_switches++;
    gxm->ge_last_depth_address = depth_address;
    gxm->ge_depth_address_valid = 1;
  }
  return result;
}

int vitamips_vita_gxm_ge_end_list(VitaMipsVitaGxm *gxm)
{
  int result = 0;
  if (!gxm || !gxm->ge_list_active)
    return -1;
  if (gxm->ge_scene_active) {
    /* The frame lives in the PSP framebuffer memory now; the 60Hz scanout
       presents whatever sceDisplaySetFrameBuf points at, like hardware. The
       fragment notification lets the *next* acquire of this arena (three
       lists from now) know when the GPU is actually done reading it. */
    gxm->last_stage = "GE endScene";
    result = sceGxmEndScene(gxm->context, NULL, ge_vertex_arena_signal(gxm));
  }
  gxm->ge_scene_active = 0;
  gxm->ge_list_active = 0;
  vitamips_vita_gxm_unlock(gxm);
  return result;
}

/* Stall boundary of an incomplete list: flush the scene without presenting
   and release the shared mutex so framebuffer blits can interleave. The
   scene genuinely ends here (sceGxmEndScene is called for real), so the
   arena must be signaled exactly as at list end; resume_list does not
   re-acquire, so the arena stays current and its cursor is untouched. */
int vitamips_vita_gxm_ge_suspend_list(VitaMipsVitaGxm *gxm)
{
  int result = 0;
  if (!gxm || !gxm->ge_list_active)
    return -1;
  if (gxm->ge_scene_active) {
    gxm->last_stage = "GE endScene suspend";
    result = sceGxmEndScene(gxm->context, NULL, ge_vertex_arena_signal(gxm));
    gxm->ge_scene_active = 0;
  }
  gxm->ge_list_active = 0;
  vitamips_vita_gxm_unlock(gxm);
  return result;
}

int vitamips_vita_gxm_ge_resume_list(VitaMipsVitaGxm *gxm)
{
  if (!gxm || !gxm->ge_initialized ||
      vitamips_vita_gxm_lock(gxm) < 0)
    return -1;
  if (gxm->ge_list_active) {
    vitamips_vita_gxm_unlock(gxm);
    return -1;
  }
  gxm->ge_list_active = 1;
  gxm->ge_scene_active = 0;
  /* The list continues: ge_vertex_arena_acquire() is deliberately not
     called here, so the arena (and its bump cursor) acquired by the
     top-level begin_list stays current across the stall. Texture cache
     eviction safety no longer depends on list boundaries at all -- it is
     gated per-entry by VitaMipsGpuFenceTag (see ge_texture.c). */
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

static uint32_t ge_scene_width(const VitaMipsVitaGxm *gxm)
{
  return gxm->ge_frame_extended ? VITAMIPS_GXM_WIDTH
                                : VITAMIPS_GXM_PSP_WIDTH;
}

static uint32_t ge_scene_height(const VitaMipsVitaGxm *gxm)
{
  return gxm->ge_frame_extended ? VITAMIPS_GXM_HEIGHT
                                : VITAMIPS_GXM_PSP_HEIGHT;
}

/* PSP-resolution rendering: region clip is 1:1 with GE coordinates. */
static uint32_t ge_scaled_min(uint16_t value, uint32_t maximum)
{
  return value < maximum ? value : maximum;
}

static uint32_t ge_scaled_max(uint16_t value, uint32_t maximum)
{
  return value < maximum ? value : maximum;
}

static SceGxmStencilFunc ge_stencil_func(uint8_t function)
{
  static const SceGxmStencilFunc functions[8] = {
    SCE_GXM_STENCIL_FUNC_NEVER,
    SCE_GXM_STENCIL_FUNC_ALWAYS,
    SCE_GXM_STENCIL_FUNC_EQUAL,
    SCE_GXM_STENCIL_FUNC_NOT_EQUAL,
    SCE_GXM_STENCIL_FUNC_LESS,
    SCE_GXM_STENCIL_FUNC_LESS_EQUAL,
    SCE_GXM_STENCIL_FUNC_GREATER,
    SCE_GXM_STENCIL_FUNC_GREATER_EQUAL
  };
  return functions[function & 7u];
}

static SceGxmStencilOp ge_stencil_op(uint8_t operation)
{
  static const SceGxmStencilOp operations[6] = {
    SCE_GXM_STENCIL_OP_KEEP,
    SCE_GXM_STENCIL_OP_ZERO,
    SCE_GXM_STENCIL_OP_REPLACE,
    SCE_GXM_STENCIL_OP_INVERT,
    SCE_GXM_STENCIL_OP_INCR,
    SCE_GXM_STENCIL_OP_DECR
  };
  return operations[operation < 6u ? operation : 0u];
}

static void ge_apply_stencil(VitaMipsVitaGxm *gxm,
                             const VitaMipsGeRasterState *raster,
                             uint8_t clear, uint8_t reference)
{
  SceGxmStencilFunc function = SCE_GXM_STENCIL_FUNC_ALWAYS;
  SceGxmStencilOp fail = SCE_GXM_STENCIL_OP_KEEP;
  SceGxmStencilOp depth_fail = SCE_GXM_STENCIL_OP_KEEP;
  SceGxmStencilOp depth_pass = clear ? SCE_GXM_STENCIL_OP_REPLACE :
                                            SCE_GXM_STENCIL_OP_KEEP;
  uint8_t compare_mask = 0xffu;
  uint8_t write_mask = clear ? 0xffu : 0u;
  if (!clear && raster->stencil_test_enabled) {
    function = ge_stencil_func(raster->stencil_func);
    fail = ge_stencil_op(raster->stencil_fail);
    depth_fail = ge_stencil_op(raster->stencil_zfail);
    depth_pass = ge_stencil_op(raster->stencil_zpass);
    reference = raster->stencil_ref;
    compare_mask = raster->stencil_mask;
    write_mask = 0xffu;
  }
  sceGxmSetFrontStencilRef(gxm->context, reference);
  sceGxmSetBackStencilRef(gxm->context, reference);
  sceGxmSetFrontStencilFunc(gxm->context, function,
                            fail, depth_fail, depth_pass, compare_mask,
                            write_mask);
  sceGxmSetBackStencilFunc(gxm->context, function,
                           fail, depth_fail, depth_pass, compare_mask,
                           write_mask);
}

static void ge_apply_raster(VitaMipsVitaGxm *gxm,
                            const VitaMipsGeRasterState *raster,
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

  {
    uint32_t scene_width = gxm->ge_frame_extended ? VITAMIPS_GXM_WIDTH
                                                  : VITAMIPS_GXM_PSP_WIDTH;
    uint32_t scene_height = gxm->ge_frame_extended ? VITAMIPS_GXM_HEIGHT
                                                   : VITAMIPS_GXM_PSP_HEIGHT;
    sceGxmSetDefaultRegionClipAndViewport(gxm->context, scene_width - 1u,
                                          scene_height - 1u);
  }
  if (!transformed_2d) {
    float x_offset = raster->viewport_x_center -
                     (float)raster->offset_x / 16.0f;
    float y_offset = raster->viewport_y_center -
                     (float)raster->offset_y / 16.0f;
    sceGxmSetViewport(gxm->context, x_offset,
                      raster->viewport_x_scale,
                      y_offset, raster->viewport_y_scale,
                      raster->viewport_z_center / 65535.0f,
                      raster->viewport_z_scale / 65535.0f);
  }
  if (x1 <= x2 && y1 <= y2)
    sceGxmSetRegionClip(gxm->context, SCE_GXM_REGION_CLIP_OUTSIDE,
                        ge_scaled_min(x1, ge_scene_width(gxm) - 1u),
                        ge_scaled_min(y1, ge_scene_height(gxm) - 1u),
                        ge_scaled_max(x2, ge_scene_width(gxm) - 1u),
                        ge_scaled_max(y2, ge_scene_height(gxm) - 1u));
  else
    sceGxmSetRegionClip(gxm->context, SCE_GXM_REGION_CLIP_ALL, 0, 0, 0, 0);

  if (clear || !raster->cull_enabled)
    sceGxmSetCullMode(gxm->context, SCE_GXM_CULL_NONE);
  else
    sceGxmSetCullMode(gxm->context, raster->cull_direction ?
                      SCE_GXM_CULL_CCW : SCE_GXM_CULL_CW);
  sceGxmSetFrontDepthFunc(gxm->context, depth_function);
  sceGxmSetBackDepthFunc(gxm->context, depth_function);
  sceGxmSetFrontDepthWriteEnable(gxm->context, depth_write);
  sceGxmSetBackDepthWriteEnable(gxm->context, depth_write);
  ge_apply_stencil(gxm, raster, clear &&
                   (raster->clear_flags & VITAMIPS_GE_CLEAR_STENCIL) != 0u,
                   stencil_reference);
}

static void ge_apply_clear_clip(VitaMipsVitaGxm *gxm,
                                const VitaMipsGeRasterState *raster,
                                uint16_t clear_x1, uint16_t clear_y1,
                                uint16_t clear_x2, uint16_t clear_y2)
{
  uint16_t x1 = clear_x1;
  uint16_t y1 = clear_y1;
  uint16_t x2 = clear_x2 > clear_x1 ? (uint16_t)(clear_x2 - 1u) : clear_x2;
  uint16_t y2 = clear_y2 > clear_y1 ? (uint16_t)(clear_y2 - 1u) : clear_y2;
  if (x1 < raster->scissor_x1)
    x1 = raster->scissor_x1;
  if (y1 < raster->scissor_y1)
    y1 = raster->scissor_y1;
  if (x1 < raster->region_x1)
    x1 = raster->region_x1;
  if (y1 < raster->region_y1)
    y1 = raster->region_y1;
  if (x2 > raster->scissor_x2)
    x2 = raster->scissor_x2;
  if (y2 > raster->scissor_y2)
    y2 = raster->scissor_y2;
  if (x2 > raster->region_x2)
    x2 = raster->region_x2;
  if (y2 > raster->region_y2)
    y2 = raster->region_y2;
  if (x1 <= x2 && y1 <= y2)
    sceGxmSetRegionClip(gxm->context, SCE_GXM_REGION_CLIP_OUTSIDE,
                        ge_scaled_min(x1, ge_scene_width(gxm) - 1u),
                        ge_scaled_min(y1, ge_scene_height(gxm) - 1u),
                        ge_scaled_max(x2, ge_scene_width(gxm) - 1u),
                        ge_scaled_max(y2, ge_scene_height(gxm) - 1u));
  else
    sceGxmSetRegionClip(gxm->context, SCE_GXM_REGION_CLIP_ALL, 0, 0, 0, 0);
}

static void ge_expand_affine(float output[16], const float input[12])
{
  uint32_t column;
  for (column = 0; column < 4u; column++) {
    output[column * 4u] = input[column * 3u];
    output[column * 4u + 1u] = input[column * 3u + 1u];
    output[column * 4u + 2u] = input[column * 3u + 2u];
    output[column * 4u + 3u] = column == 3u ? 1.0f : 0.0f;
  }
}

static int ge_make_normal_matrix(float output[16], const float model[12],
                                 const float view[12])
{
  float matrix[9];
  float maximum = 0.0f;
  float a, b, c, d, e, f, g, h, i;
  float c00, c01, c02, c10, c11, c12, c20, c21, c22;
  float determinant;
  float sign;
  uint32_t column;
  uint32_t row;
  uint32_t inner;

  for (column = 0u; column < 3u; column++) {
    for (row = 0u; row < 3u; row++) {
      float value = 0.0f;
      float magnitude;
      for (inner = 0u; inner < 3u; inner++)
        value += model[inner * 3u + row] *
                 view[column * 3u + inner];
      matrix[column * 3u + row] = value;
      magnitude = value < 0.0f ? -value : value;
      if (magnitude > maximum)
        maximum = magnitude;
    }
  }
  if (!(maximum > 1.0e-20f && maximum < 1.0e20f))
    return -1;
  for (inner = 0u; inner < 9u; inner++)
    matrix[inner] /= maximum;

  a = matrix[0];
  d = matrix[1];
  g = matrix[2];
  b = matrix[3];
  e = matrix[4];
  h = matrix[5];
  c = matrix[6];
  f = matrix[7];
  i = matrix[8];
  c00 = e * i - f * h;
  c01 = f * g - d * i;
  c02 = d * h - e * g;
  c10 = c * h - b * i;
  c11 = a * i - c * g;
  c12 = b * g - a * h;
  c20 = b * f - c * e;
  c21 = c * d - a * f;
  c22 = a * e - b * d;
  determinant = a * c00 + b * c01 + c * c02;
  if (!(determinant > 1.0e-8f || determinant < -1.0e-8f))
    return -1;
  sign = determinant < 0.0f ? -1.0f : 1.0f;

  memset(output, 0, sizeof(float) * 16u);
  output[0] = c00 * sign;
  output[1] = c10 * sign;
  output[2] = c20 * sign;
  output[4] = c01 * sign;
  output[5] = c11 * sign;
  output[6] = c21 * sign;
  output[8] = c02 * sign;
  output[9] = c12 * sign;
  output[10] = c22 * sign;
  output[15] = 1.0f;
  return 0;
}

/* Per-draw vertex uniform for the 2D paths: through-mode coordinates
   normalize by the current scene's PSP-visible size (480x272 classic,
   960x544 extended; a future trick-scaling mode keeps PSP values over a
   larger target). */
static int ge_set_inv_half(VitaMipsVitaGxm *gxm,
                           const SceGxmProgramParameter *parameter)
{
  void *vertex_uniforms;
  float inv_half[2];
  int result;
  if (!parameter)
    return 0;
  if (gxm->ge_frame_extended) {
    inv_half[0] = 1.0f / 480.0f;
    inv_half[1] = 1.0f / 272.0f;
  } else {
    inv_half[0] = 1.0f / 240.0f;
    inv_half[1] = 1.0f / 136.0f;
  }
  if ((result = sceGxmReserveVertexDefaultUniformBuffer(
           gxm->context, &vertex_uniforms)) < 0)
    return result;
  return sceGxmSetUniformDataF(vertex_uniforms, parameter, 0, 2, inv_half);
}

static int ge_set_3d_matrices(VitaMipsVitaGxm *gxm,
                              const VitaMipsGeState *state)
{
  float ambient_light[4];
  float fog[3];
  float fog_color[3];
  float light_attenuation[4][4];
  float light_ambient[4][3];
  float light_cutoff[4];
  float light_diffuse[4][3];
  float light_specular[4][3];
  float light_direction[4][4];
  float light_spot[4][4];
  float lighting_alpha[2];
  float material_ambient[4];
  float material_diffuse[4];
  float material_emissive[4];
  float material_specular[4];
  float model[16];
  float normal_matrix[16];
  float view[16];
  float texture[16];
  float texture_scale_offset[4];
  float texture_matrix_mode;
  float texture_uv_projection;
  const SceGxmProgramParameter *model_parameter;
  const SceGxmProgramParameter *normal_matrix_parameter;
  const SceGxmProgramParameter *view_parameter;
  const SceGxmProgramParameter *projection_parameter;
  const SceGxmProgramParameter *fog_parameter;
  const SceGxmProgramParameter *fog_color_parameter;
  const SceGxmProgramParameter *const *light_direction_parameter;
  const SceGxmProgramParameter *const *light_attenuation_parameter;
  const SceGxmProgramParameter *const *light_spot_parameter;
  const SceGxmProgramParameter *const *light_cutoff_parameter;
  const SceGxmProgramParameter *ambient_light_parameter;
  const SceGxmProgramParameter *lighting_alpha_parameter;
  const SceGxmProgramParameter *material_ambient_parameter;
  const SceGxmProgramParameter *material_diffuse_parameter;
  const SceGxmProgramParameter *const *light_ambient_parameter;
  const SceGxmProgramParameter *const *light_diffuse_parameter;
  const SceGxmProgramParameter *material_specular_parameter;
  const SceGxmProgramParameter *const *light_specular_parameter;
  const SceGxmProgramParameter *material_emissive_parameter;
  void *uniforms;
  int result;
  uint32_t light;

  ge_expand_affine(model, state->model_matrix);
  ge_expand_affine(view, state->view_matrix);
  if (ge_make_normal_matrix(normal_matrix, state->model_matrix,
                            state->view_matrix) < 0)
    return -1;
  model_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_model_parameter : gxm->ge_model_parameter;
  normal_matrix_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_normal_matrix_parameter : gxm->ge_normal_matrix_parameter;
  view_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_view_parameter : gxm->ge_view_parameter;
  projection_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_projection_parameter : gxm->ge_projection_parameter;
  fog_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_fog_parameter : gxm->ge_fog_parameter;
  fog_color_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_fog_color_parameter : gxm->ge_fog_color_parameter;
  light_direction_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_light_direction_parameter :
      gxm->ge_light_direction_parameter;
  light_attenuation_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_light_attenuation_parameter :
      gxm->ge_light_attenuation_parameter;
  light_spot_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_light_spot_parameter : gxm->ge_light_spot_parameter;
  light_cutoff_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_light_cutoff_parameter :
      gxm->ge_light_cutoff_parameter;
  ambient_light_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_ambient_light_parameter :
      gxm->ge_ambient_light_parameter;
  lighting_alpha_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_lighting_alpha_parameter :
      gxm->ge_lighting_alpha_parameter;
  material_ambient_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_material_ambient_parameter :
      gxm->ge_material_ambient_parameter;
  material_diffuse_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_material_diffuse_parameter :
      gxm->ge_material_diffuse_parameter;
  light_ambient_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_light_ambient_parameter :
      gxm->ge_light_ambient_parameter;
  light_diffuse_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_light_diffuse_parameter :
      gxm->ge_light_diffuse_parameter;
  material_specular_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_material_specular_parameter :
      gxm->ge_material_specular_parameter;
  light_specular_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_light_specular_parameter :
      gxm->ge_light_specular_parameter;
  material_emissive_parameter = state->raster.texture_enabled ?
      gxm->ge_texture_material_emissive_parameter :
      gxm->ge_material_emissive_parameter;
  fog[0] = state->raster.fog_far;
  fog[1] = state->raster.fog_slope;
  fog[2] = state->raster.fog_enabled ? 1.0f : 0.0f;
  fog_color[0] = (float)(state->raster.fog_color & 0xffu) / 255.0f;
  fog_color[1] =
      (float)((state->raster.fog_color >> 8) & 0xffu) / 255.0f;
  fog_color[2] =
      (float)((state->raster.fog_color >> 16) & 0xffu) / 255.0f;
  result = sceGxmReserveVertexDefaultUniformBuffer(gxm->context, &uniforms);
  if (result < 0)
    return result;
  if ((result = sceGxmSetUniformDataF(
           uniforms, model_parameter, 0, 16, model)) < 0 ||
      (result = sceGxmSetUniformDataF(
           uniforms, view_parameter, 0, 16, view)) < 0 ||
      (result = sceGxmSetUniformDataF(
           uniforms, projection_parameter, 0, 16,
           state->projection_matrix)) < 0 ||
      (result = sceGxmSetUniformDataF(
           uniforms, normal_matrix_parameter, 0, 16,
           normal_matrix)) < 0 ||
      (result = sceGxmSetUniformDataF(
           uniforms, fog_parameter, 0, 3, fog)) < 0 ||
      (result = sceGxmSetUniformDataF(
           uniforms, fog_color_parameter, 0, 3, fog_color)) < 0)
    return result;
  {
    uint32_t ambient = state->lighting.ambient_color;
    uint32_t material_a = state->lighting.material_ambient;
    uint32_t material_d = state->lighting.material_diffuse;
    uint32_t material_s = state->lighting.material_specular;
    uint32_t emissive = state->lighting.material_emissive;
    for (light = 0u; light < 4u; light++) {
      uint32_t light_ambient_color =
          state->lighting.light[light].ambient_color;
      uint32_t diffuse = state->lighting.light[light].diffuse_color;
      uint32_t specular = state->lighting.light[light].specular_color;
      light_direction[light][0] = state->lighting.light[light].position[0];
      light_direction[light][1] = state->lighting.light[light].position[1];
      light_direction[light][2] = state->lighting.light[light].position[2];
      light_direction[light][3] =
          state->lighting.light[light].enabled ?
          1.0f + (float)state->lighting.light[light].kind : 0.0f;
      light_attenuation[light][0] =
          state->lighting.light[light].attenuation[0];
      light_attenuation[light][1] =
          state->lighting.light[light].attenuation[1];
      light_attenuation[light][2] =
          state->lighting.light[light].attenuation[2];
      light_attenuation[light][3] =
          (float)state->lighting.light[light].type;
      light_spot[light][0] =
          state->lighting.light[light].spot_direction[0];
      light_spot[light][1] =
          state->lighting.light[light].spot_direction[1];
      light_spot[light][2] =
          state->lighting.light[light].spot_direction[2];
      light_spot[light][3] = state->lighting.light[light].spot_exponent;
      light_diffuse[light][0] = (float)(diffuse & 0xffu) / 255.0f;
      light_diffuse[light][1] =
          (float)((diffuse >> 8) & 0xffu) / 255.0f;
      light_diffuse[light][2] =
          (float)((diffuse >> 16) & 0xffu) / 255.0f;
      light_ambient[light][0] =
          (float)(light_ambient_color & 0xffu) / 255.0f;
      light_ambient[light][1] =
          (float)((light_ambient_color >> 8) & 0xffu) / 255.0f;
      light_ambient[light][2] =
          (float)((light_ambient_color >> 16) & 0xffu) / 255.0f;
      light_specular[light][0] = (float)(specular & 0xffu) / 255.0f;
      light_specular[light][1] =
          (float)((specular >> 8) & 0xffu) / 255.0f;
      light_specular[light][2] =
          (float)((specular >> 16) & 0xffu) / 255.0f;
      light_cutoff[light] = state->lighting.light[light].spot_cutoff;
    }
    ambient_light[0] = (float)(ambient & 0xffu) / 255.0f;
    ambient_light[1] = (float)((ambient >> 8) & 0xffu) / 255.0f;
    ambient_light[2] = (float)((ambient >> 16) & 0xffu) / 255.0f;
    ambient_light[3] = state->raster.lighting_enabled ?
        1.0f + (float)state->lighting.mode : 0.0f;
    lighting_alpha[0] = (float)state->lighting.ambient_alpha / 255.0f;
    lighting_alpha[1] = (float)state->lighting.material_alpha / 255.0f;
    material_ambient[0] = (float)(material_a & 0xffu) / 255.0f;
    material_ambient[1] = (float)((material_a >> 8) & 0xffu) / 255.0f;
    material_ambient[2] = (float)((material_a >> 16) & 0xffu) / 255.0f;
    material_ambient[3] =
        (state->lighting.color_material & 1u) != 0u ? 1.0f : 0.0f;
    material_diffuse[0] = (float)(material_d & 0xffu) / 255.0f;
    material_diffuse[1] = (float)((material_d >> 8) & 0xffu) / 255.0f;
    material_diffuse[2] = (float)((material_d >> 16) & 0xffu) / 255.0f;
    material_diffuse[3] =
        (state->lighting.color_material & 2u) != 0u ? 1.0f : 0.0f;
    material_emissive[0] = (float)(emissive & 0xffu) / 255.0f;
    material_emissive[1] = (float)((emissive >> 8) & 0xffu) / 255.0f;
    material_emissive[2] = (float)((emissive >> 16) & 0xffu) / 255.0f;
    material_emissive[3] =
        (state->lighting.color_material & 4u) != 0u ? 1.0f : 0.0f;
    material_specular[0] = (float)(material_s & 0xffu) / 255.0f;
    material_specular[1] =
        (float)((material_s >> 8) & 0xffu) / 255.0f;
    material_specular[2] =
        (float)((material_s >> 16) & 0xffu) / 255.0f;
    material_specular[3] = state->lighting.material_specular_power;
    if ((result = sceGxmSetUniformDataF(
             uniforms, ambient_light_parameter, 0, 4,
             ambient_light)) < 0 ||
        (result = sceGxmSetUniformDataF(
             uniforms, lighting_alpha_parameter, 0, 2,
             lighting_alpha)) < 0 ||
        (result = sceGxmSetUniformDataF(
             uniforms, material_ambient_parameter, 0, 4,
             material_ambient)) < 0 ||
        (result = sceGxmSetUniformDataF(
             uniforms, material_diffuse_parameter, 0, 4,
             material_diffuse)) < 0 ||
        (result = sceGxmSetUniformDataF(
             uniforms, material_specular_parameter, 0, 4,
             material_specular)) < 0 ||
        (result = sceGxmSetUniformDataF(
             uniforms, material_emissive_parameter, 0, 4,
             material_emissive)) < 0)
      return result;
    for (light = 0u; light < 4u; light++) {
      if ((result = sceGxmSetUniformDataF(
               uniforms, light_direction_parameter[light], 0, 4,
               light_direction[light])) < 0 ||
          (result = sceGxmSetUniformDataF(
               uniforms, light_attenuation_parameter[light], 0, 4,
               light_attenuation[light])) < 0 ||
          (result = sceGxmSetUniformDataF(
               uniforms, light_spot_parameter[light], 0, 4,
               light_spot[light])) < 0 ||
          (result = sceGxmSetUniformDataF(
               uniforms, light_cutoff_parameter[light], 0, 1,
               &light_cutoff[light])) < 0 ||
          (result = sceGxmSetUniformDataF(
               uniforms, light_ambient_parameter[light], 0, 3,
               light_ambient[light])) < 0 ||
          (result = sceGxmSetUniformDataF(
               uniforms, light_diffuse_parameter[light], 0, 3,
               light_diffuse[light])) < 0 ||
          (result = sceGxmSetUniformDataF(
               uniforms, light_specular_parameter[light], 0, 3,
               light_specular[light])) < 0)
        return result;
    }
    if (!state->raster.texture_enabled)
      return 0;
  }

  ge_expand_affine(texture, state->texture_matrix);
  texture_scale_offset[0] = state->texture.scale_u;
  texture_scale_offset[1] = state->texture.scale_v;
  texture_scale_offset[2] = state->texture.offset_u;
  texture_scale_offset[3] = state->texture.offset_v;
  texture_matrix_mode = (float)state->texture.map_mode;
  texture_uv_projection = (float)state->texture.projection_mode;
  if ((result = sceGxmSetUniformDataF(
           uniforms, gxm->ge_texture_matrix_parameter, 0, 16,
           texture)) < 0 ||
      (result = sceGxmSetUniformDataF(
           uniforms, gxm->ge_texture_scale_offset_parameter, 0, 4,
           texture_scale_offset)) < 0 ||
      (result = sceGxmSetUniformDataF(
           uniforms, gxm->ge_texture_matrix_mode_parameter, 0, 1,
           &texture_matrix_mode)) < 0 ||
      (result = sceGxmSetUniformDataF(
           uniforms, gxm->ge_texture_uv_projection_parameter, 0, 1,
           &texture_uv_projection)) < 0)
    return result;
  return 0;
}

static int ge_blend_factor(uint8_t factor, uint32_t fixed, int source,
                           SceGxmBlendFactor *result)
{
  static const SceGxmBlendFactor source_factors[6] = {
    SCE_GXM_BLEND_FACTOR_DST_COLOR,
    SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
    SCE_GXM_BLEND_FACTOR_SRC_ALPHA,
    SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
    SCE_GXM_BLEND_FACTOR_DST_ALPHA,
    SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA
  };
  static const SceGxmBlendFactor destination_factors[6] = {
    SCE_GXM_BLEND_FACTOR_SRC_COLOR,
    SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
    SCE_GXM_BLEND_FACTOR_SRC_ALPHA,
    SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
    SCE_GXM_BLEND_FACTOR_DST_ALPHA,
    SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA
  };
  if (!result)
    return -1;
  /* GU_FIX (10) carries an arbitrary constant in FIXA/FIXB. GXM has no
     constant-color blend factor, so only the exactly representable
     constants are accepted; anything else needs a shader path and is
     rejected rather than approximated. */
  if (factor == 10u) {
    if (fixed == 0x000000u) {
      *result = SCE_GXM_BLEND_FACTOR_ZERO;
      return 0;
    }
    if (fixed == 0xffffffu) {
      *result = SCE_GXM_BLEND_FACTOR_ONE;
      return 0;
    }
    return -1;
  }
  if (factor >= 6u)
    return -1;
  *result = source ? source_factors[factor] : destination_factors[factor];
  return 0;
}

static SceGxmFragmentProgram *ge_blend_fragment_program(
    VitaMipsVitaGxm *gxm, const VitaMipsGeState *state,
    int transformed_2d)
{
  static const SceGxmBlendFunc functions[5] = {
    SCE_GXM_BLEND_FUNC_ADD,
    SCE_GXM_BLEND_FUNC_SUBTRACT,
    SCE_GXM_BLEND_FUNC_REVERSE_SUBTRACT,
    SCE_GXM_BLEND_FUNC_MIN,
    SCE_GXM_BLEND_FUNC_MAX
  };
  VitaMipsGxmBlendCacheEntry *entry = NULL;
  SceGxmShaderPatcherId fragment_id;
  const SceGxmProgram *vertex_gxp;
  SceGxmBlendInfo blend;
  SceGxmBlendFactor color_src;
  SceGxmBlendFactor color_dst;
  uint32_t blend_key;
  uint32_t shader_key;
  uint32_t index;
  int result;

  if (!gxm || !state || !state->raster.blend_enabled ||
      state->raster.blend_op >= 5u ||
      ge_blend_factor(state->raster.blend_src,
                      state->raster.blend_fixed_src, 1, &color_src) < 0 ||
      ge_blend_factor(state->raster.blend_dst,
                      state->raster.blend_fixed_dst, 0, &color_dst) < 0)
    return NULL;
  shader_key = state->raster.texture_enabled ?
      (transformed_2d ? 2u : 3u) : (transformed_2d ? 0u : 1u);
  if (state->raster.alpha_test_enabled)
    shader_key |= 4u;
  memset(&blend, 0, sizeof(blend));
  blend.colorMask = SCE_GXM_COLOR_MASK_ALL;
  blend.colorFunc = functions[state->raster.blend_op];
  blend.alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
  blend.colorSrc = color_src;
  blend.colorDst = color_dst;
  /* PSP framebuffer alpha is stencil; ordinary blending preserves it. */
  blend.alphaSrc = SCE_GXM_BLEND_FACTOR_ZERO;
  blend.alphaDst = SCE_GXM_BLEND_FACTOR_ONE;
  /* Key on the mapped GXM factors so the exact GU_FIX ZERO/ONE variants
     get distinct cached programs. */
  blend_key = (uint32_t)state->raster.blend_op |
              ((uint32_t)color_src << 8) |
              ((uint32_t)color_dst << 16);
  for (index = 0u; index < VITAMIPS_GXM_GE_BLEND_CACHE_ENTRIES; index++) {
    VitaMipsGxmBlendCacheEntry *candidate = &gxm->ge_blend_cache[index];
    if (candidate->valid && candidate->shader_key == shader_key &&
        candidate->blend_key == blend_key)
      return candidate->program;
    if (!candidate->valid && !entry)
      entry = candidate;
  }
  if (!entry)
    return NULL;
  if (state->raster.texture_enabled) {
    fragment_id = state->raster.alpha_test_enabled ?
        gxm->ge_texture_alpha_fragment_id : gxm->ge_texture_fragment_id;
    vertex_gxp = transformed_2d ? gxm->ge_texture_vertex_gxp :
                                  gxm->ge_texture_vertex_3d_gxp;
  } else {
    fragment_id = state->raster.alpha_test_enabled ?
        gxm->ge_alpha_fragment_id : gxm->ge_fragment_id;
    vertex_gxp = transformed_2d ? gxm->ge_vertex_gxp :
                                  gxm->ge_vertex_3d_gxp;
  }
  gxm->last_stage = "create GE blend fragment program";
  result = sceGxmShaderPatcherCreateFragmentProgram(
      gxm->patcher, fragment_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
      SCE_GXM_MULTISAMPLE_NONE, &blend, vertex_gxp, &entry->program);
  if (result < 0)
    return NULL;
  entry->blend_key = blend_key;
  entry->shader_key = (uint8_t)shader_key;
  entry->valid = 1u;
  return entry->program;
}

int vitamips_vita_gxm_ge_draw(VitaMipsVitaGxm *gxm,
                              const VitaMipsGeVertex *vertices,
                              uint32_t vertex_count, uint32_t vertex_type,
                              uint32_t primitive_type,
                              const VitaMipsGeState *state,
                              const void *const texture_pixels[8],
                              const void *clut_pixels, void *frame_pixels,
                              void *depth_pixels)
{
  VitaMipsGeVertex *destination;
  SceGxmFragmentProgram *fragment_program;
  SceGxmTexture texture;
  SceGxmPrimitiveType gxm_primitive;
  void *uniforms;
  float alpha_test[4];
  float alpha_mask_weights[8];
  float modulate;
  float texture_alpha;
  int transformed_2d;
  uint32_t index;
  int result;

  transformed_2d = (vertex_type & VITAMIPS_GE_VTYPE_TRANSFORM_2D) != 0u;
  if (!gxm->ge_initialized || !vertices || !state || vertex_count == 0u ||
      vertex_count > VITAMIPS_GE_MAX_LOWERED_VERTICES)
    return -1;
  switch (primitive_type) {
  case VITAMIPS_GE_PRIMITIVE_POINTS:
    gxm_primitive = SCE_GXM_PRIMITIVE_POINTS;
    break;
  case VITAMIPS_GE_PRIMITIVE_LINES:
    if ((vertex_count & 1u) != 0u)
      return -1;
    gxm_primitive = SCE_GXM_PRIMITIVE_LINES;
    break;
  case VITAMIPS_GE_PRIMITIVE_TRIANGLES:
    if (vertex_count % 3u != 0u)
      return -1;
    gxm_primitive = SCE_GXM_PRIMITIVE_TRIANGLES;
    break;
  case VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP:
    if (vertex_count < 3u)
      return -1;
    gxm_primitive = SCE_GXM_PRIMITIVE_TRIANGLE_STRIP;
    break;
  case VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN:
    if (vertex_count < 3u)
      return -1;
    gxm_primitive = SCE_GXM_PRIMITIVE_TRIANGLE_FAN;
    break;
  default:
    return -1;
  }
  destination = ge_reserve_vertices_rotating(gxm, vertex_count);
  if (!destination)
    return -1;
  memcpy(destination, vertices,
         vertex_count * sizeof(VitaMipsGeVertex));
  if (state->raster.texture_enabled) {
    if (vitamips_vita_gxm_ge_stage_texture(
            gxm, &state->texture, texture_pixels, clut_pixels, &texture) < 0)
      return -1;
    if (transformed_2d)
      for (index = 0u; index < vertex_count; index++) {
        destination[index].u /= (float)state->texture.width[0];
        destination[index].v /= (float)state->texture.height[0];
      }
  }
  for (index = 0; index < vertex_count; index++)
    gxm->indices[index] = (uint16_t)index;

  if (state->raster.texture_enabled)
    fragment_program = state->raster.alpha_test_enabled ?
        (transformed_2d ? gxm->ge_texture_alpha_fragment_program :
                          gxm->ge_texture_alpha_fragment_3d_program) :
        (transformed_2d ? gxm->ge_texture_fragment_program :
                          gxm->ge_texture_fragment_3d_program);
  else
    fragment_program = state->raster.alpha_test_enabled ?
        (transformed_2d ? gxm->ge_alpha_fragment_program :
                          gxm->ge_alpha_fragment_3d_program) :
        (transformed_2d ? gxm->ge_fragment_program :
                          gxm->ge_fragment_3d_program);
  if (state->raster.blend_enabled) {
    fragment_program = ge_blend_fragment_program(gxm, state, transformed_2d);
    if (!fragment_program)
      return -1;
  }

  if ((result = ge_begin_scene(gxm, frame_pixels,
                               state->raster.frame_stride,
                               state->raster.frame_format,
                               depth_pixels, state->raster.depth_stride,
                               state->raster.depth_address,
                               state->raster.stencil_test_enabled)) < 0)
    return result;
  ge_apply_raster(gxm, &state->raster, transformed_2d, 0, 0);
  sceGxmSetVertexProgram(
      gxm->context, state->raster.texture_enabled ?
          (transformed_2d ? gxm->ge_texture_vertex_program :
                            gxm->ge_texture_vertex_3d_program) :
          (transformed_2d ? gxm->ge_vertex_program :
                            gxm->ge_vertex_3d_program));
  sceGxmSetFragmentProgram(gxm->context, fragment_program);
  if (state->raster.texture_enabled || state->raster.alpha_test_enabled) {
    if ((result = sceGxmReserveFragmentDefaultUniformBuffer(
             gxm->context, &uniforms)) < 0)
      return result;
  }
  if (state->raster.alpha_test_enabled) {
    const SceGxmProgramParameter *mask_lo_parameter =
        state->raster.texture_enabled ?
            gxm->ge_texture_alpha_mask_lo_parameter :
            gxm->ge_alpha_mask_lo_parameter;
    const SceGxmProgramParameter *mask_hi_parameter =
        state->raster.texture_enabled ?
            gxm->ge_texture_alpha_mask_hi_parameter :
            gxm->ge_alpha_mask_hi_parameter;
    vitamips_ge_alpha_mask_weights(state->raster.alpha_mask,
                                   alpha_mask_weights);
    alpha_test[0] = 1.0f;
    alpha_test[1] = (float)state->raster.alpha_func;
    alpha_test[2] = (float)vitamips_ge_alpha_mask_reference(
        state->raster.alpha_ref, state->raster.alpha_mask);
    alpha_test[3] = (float)state->raster.alpha_mask;
    if ((result = sceGxmSetUniformDataF(
             uniforms, state->raster.texture_enabled ?
                 gxm->ge_texture_alpha_test_parameter :
                 gxm->ge_alpha_test_parameter,
             0, 4, alpha_test)) < 0 ||
        (result = sceGxmSetUniformDataF(
             uniforms, mask_lo_parameter,
             0, 4, alpha_mask_weights)) < 0 ||
        (result = sceGxmSetUniformDataF(
             uniforms, mask_hi_parameter,
             0, 4, alpha_mask_weights + 4)) < 0)
      return result;
  }
  if (state->raster.texture_enabled) {
    const SceGxmProgramParameter *modulate_parameter =
        state->raster.alpha_test_enabled ?
            gxm->ge_texture_alpha_modulate_parameter :
            gxm->ge_texture_modulate_parameter;
    const SceGxmProgramParameter *component_parameter =
        state->raster.alpha_test_enabled ?
            gxm->ge_texture_alpha_component_parameter :
            gxm->ge_texture_alpha_parameter;
    uint32_t sampler = state->raster.alpha_test_enabled ?
        gxm->ge_texture_alpha_sampler : gxm->ge_texture_sampler;
    modulate = state->texture.function == 0u ? 1.0f : 0.0f;
    texture_alpha = state->texture.component ? 1.0f : 0.0f;
    if ((result = sceGxmSetUniformDataF(
             uniforms, modulate_parameter,
             0, 1, &modulate)) < 0 ||
        (result = sceGxmSetUniformDataF(
             uniforms, component_parameter,
             0, 1, &texture_alpha)) < 0 ||
        (result = sceGxmSetFragmentTexture(
             gxm->context, sampler, &texture)) < 0)
      return result;
  }
  if (!transformed_2d && (result = ge_set_3d_matrices(gxm, state)) < 0)
    return result;
  if (transformed_2d &&
      (result = ge_set_inv_half(
           gxm, state->raster.texture_enabled ?
                    gxm->ge_texture_inv_half_parameter :
                    gxm->ge_inv_half_parameter)) < 0)
    return result;
  sceGxmSetVertexStream(gxm->context, 0, destination);
  gxm->last_stage = "GE draw primitive";
  if ((result = sceGxmDraw(gxm->context, gxm_primitive,
                           SCE_GXM_INDEX_FORMAT_U16, gxm->indices,
                           vertex_count)) < 0)
    return result;
  return 0;
}

int vitamips_vita_gxm_ge_clear(VitaMipsVitaGxm *gxm,
                               const VitaMipsGeVertexClear2D *vertices,
                               uint32_t vertex_count,
                               const VitaMipsGeRasterState *raster,
                               void *frame_pixels, void *depth_pixels)
{
  VitaMipsGeVertex *destination;
  uint32_t color;
  uint16_t x1;
  uint16_t y1;
  uint16_t x2;
  uint16_t y2;
  uint32_t index;
  float depth;
  uint32_t pass;
  uint32_t passes;
  int result;

  if (!gxm->ge_initialized || !vertices || !raster || vertex_count < 2u ||
      !raster->clear_enabled || raster->clear_flags == 0u)
    return -1;
  color = vertices[0].color;
  depth = (float)vertices[0].z;
  destination = ge_reserve_vertices_rotating(gxm, 3u);
  if (!destination)
    return -1;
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
  destination[0] = (VitaMipsGeVertex){
      color, x1, y1, depth, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
  destination[1] = (VitaMipsGeVertex){
      color, (float)x1 + 2.0f * (float)(x2 - x1), y1, depth, 0.0f, 0.0f,
      0.0f, 0.0f, 1.0f};
  destination[2] = (VitaMipsGeVertex){
      color, x1, (float)y1 + 2.0f * (float)(y2 - y1), depth, 0.0f, 0.0f,
      0.0f, 0.0f, 1.0f};
  for (index = 0; index < 3u; index++)
    gxm->indices[index] = (uint16_t)index;

  /* D16 and S8 cannot share one GXM surface. A PSP clear that requests both
     therefore becomes two identical draws: color+depth into the PSP-visible
     D16 target, then depth+stencil into the private S8D24 mirror so a later
     combined depth/stencil test also starts from the requested clear value. */
  passes = depth_pixels &&
      (raster->clear_flags & VITAMIPS_GE_CLEAR_DEPTH) != 0u &&
      (raster->clear_flags & VITAMIPS_GE_CLEAR_STENCIL) != 0u ? 2u : 1u;
  for (pass = 0u; pass < passes; pass++) {
    VitaMipsGeRasterState pass_raster = *raster;
    int private_stencil;
    if (passes == 2u) {
      if (pass == 0u)
        pass_raster.clear_flags &= (uint8_t)~VITAMIPS_GE_CLEAR_STENCIL;
      else
        pass_raster.clear_flags = VITAMIPS_GE_CLEAR_DEPTH |
                                  VITAMIPS_GE_CLEAR_STENCIL;
    }
    private_stencil =
        (pass_raster.clear_flags & VITAMIPS_GE_CLEAR_STENCIL) != 0u;
    if ((result = ge_begin_scene(gxm, frame_pixels,
                                 pass_raster.frame_stride,
                                 pass_raster.frame_format,
                                 depth_pixels, pass_raster.depth_stride,
                                 pass_raster.depth_address,
                                 private_stencil)) < 0)
      return result;
    ge_apply_raster(gxm, &pass_raster, 1, 1, (uint8_t)(color >> 24));
    ge_apply_clear_clip(gxm, &pass_raster, x1, y1, x2, y2);
    sceGxmSetVertexProgram(gxm->context, gxm->ge_vertex_program);
    if ((result = ge_set_inv_half(gxm, gxm->ge_inv_half_parameter)) < 0)
      return result;
    sceGxmSetFragmentProgram(
        gxm->context,
        (pass_raster.clear_flags & VITAMIPS_GE_CLEAR_COLOR) != 0u ?
            gxm->ge_fragment_program : gxm->ge_fragment_no_color_program);
    sceGxmSetVertexStream(gxm->context, 0, destination);
    gxm->last_stage = "GE clear draw";
    if ((result = sceGxmDraw(gxm->context, SCE_GXM_PRIMITIVE_TRIANGLES,
                             SCE_GXM_INDEX_FORMAT_U16, gxm->indices, 3)) < 0)
      return result;
  }
  return 0;
}
