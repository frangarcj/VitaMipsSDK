#include "gxm_internal.h"
#include "shader_disk_cache.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <vitamips/display.h>
#include <vitashark.h>

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));
#include "ge_internal.h"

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

#include "ge_shaders.h"

SceGxmProgram *ge_compile_shader(const char *source, shark_type type)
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
  {
    uint32_t index;
    for (index = 0u; index < VITAMIPS_GXM_GE_TARGETS; index++) {
      VitaMipsGxmGeTarget *target = &gxm->ge_targets[index];
      if (target->target) {
        sceGxmDestroyRenderTarget(target->target);
        target->target = NULL;
        vitamips_vita_gxm_free(target->depth_uid);
        vitamips_vita_gxm_free(target->stencil_uid);
        target->depth_uid = target->stencil_uid = -1;
        target->width = target->height = 0u;
      }
    }
  }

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
  SceGxmVertexAttribute attributes[3];
  SceGxmVertexAttribute attributes_3d[3];
  SceGxmVertexAttribute texture_attributes[6];
  SceGxmVertexAttribute texture_attributes_3d[5];
  SceGxmVertexStream stream;
  SceGxmBlendInfo rgb_only;
  SceGxmBlendInfo alpha_only;
  SceGxmShaderPatcherId plain_id;
  uint32_t variant;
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
    gxm->ge_vertex_gxp = ge_compile_shader(ge_vertex_cg, SHARK_VERTEX_SHADER);
    vitamips_vita_shader_disk_cache_store("ge_vertex", ge_vertex_cg,
                                          gxm->ge_vertex_gxp);
  }
  if (!gxm->ge_vertex_3d_gxp) {
    gxm->last_stage = "compile GE 3D vertex Cg";
    gxm->ge_vertex_3d_gxp = ge_compile_shader(ge_vertex_3d_cg,
                                              SHARK_VERTEX_SHADER);
    vitamips_vita_shader_disk_cache_store("ge_vertex_3d", ge_vertex_3d_cg,
                                          gxm->ge_vertex_3d_gxp);
  }
  if (!gxm->ge_fragment_gxp) {
    gxm->last_stage = "compile GE fragment Cg";
    gxm->ge_fragment_gxp = ge_compile_shader(ge_fragment_cg,
                                          SHARK_FRAGMENT_SHADER);
    vitamips_vita_shader_disk_cache_store("ge_fragment", ge_fragment_cg,
                                          gxm->ge_fragment_gxp);
  }
  if (!gxm->ge_alpha_fragment_gxp) {
    gxm->last_stage = "compile GE alpha fragment Cg";
    gxm->ge_alpha_fragment_gxp = ge_compile_shader(
        ge_alpha_fragment_cg, SHARK_FRAGMENT_SHADER);
    vitamips_vita_shader_disk_cache_store(
        "ge_alpha_fragment", ge_alpha_fragment_cg,
        gxm->ge_alpha_fragment_gxp);
  }
  if (!gxm->ge_texture_vertex_gxp) {
    gxm->last_stage = "compile GE texture vertex Cg";
    gxm->ge_texture_vertex_gxp = ge_compile_shader(
        ge_texture_vertex_cg, SHARK_VERTEX_SHADER);
    vitamips_vita_shader_disk_cache_store(
        "ge_texture_vertex", ge_texture_vertex_cg,
        gxm->ge_texture_vertex_gxp);
  }
  if (!gxm->ge_texture_vertex_3d_gxp) {
    gxm->last_stage = "compile GE texture 3D vertex Cg";
    gxm->ge_texture_vertex_3d_gxp = ge_compile_shader(
        ge_texture_vertex_3d_cg, SHARK_VERTEX_SHADER);
    vitamips_vita_shader_disk_cache_store(
        "ge_texture_vertex_3d", ge_texture_vertex_3d_cg,
        gxm->ge_texture_vertex_3d_gxp);
  }
  if (!gxm->ge_texture_fragment_gxp) {
    gxm->last_stage = "compile GE texture fragment Cg";
    gxm->ge_texture_fragment_gxp = ge_compile_shader(
        ge_texture_fragment_cg, SHARK_FRAGMENT_SHADER);
    vitamips_vita_shader_disk_cache_store(
        "ge_texture_fragment", ge_texture_fragment_cg,
        gxm->ge_texture_fragment_gxp);
  }
  if (!gxm->ge_texture_alpha_fragment_gxp) {
    gxm->last_stage = "compile GE texture alpha fragment Cg";
    gxm->ge_texture_alpha_fragment_gxp = ge_compile_shader(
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
  for (variant = 0u; variant < 2u; variant++) {
    const SceGxmProgram *program = variant ?
        gxm->ge_texture_alpha_fragment_gxp : gxm->ge_texture_fragment_gxp;
    gxm->ge_tfx_a_parameter[variant] =
        sceGxmProgramFindParameterByName(program, "uTfxA");
    gxm->ge_tfx_b_parameter[variant] =
        sceGxmProgramFindParameterByName(program, "uTfxB");
    gxm->ge_tfx_c_parameter[variant] =
        sceGxmProgramFindParameterByName(program, "uTfxC");
    gxm->ge_tex_env_parameter[variant] =
        sceGxmProgramFindParameterByName(program, "uTexEnv");
  }
  gxm->ge_alpha_test_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_alpha_fragment_gxp, "uAlphaTest");
  gxm->ge_alpha_step_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_alpha_fragment_gxp, "uAlphaStep");
  gxm->ge_texture_alpha_test_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_alpha_fragment_gxp, "uAlphaTest");
  gxm->ge_texture_alpha_step_parameter =
      sceGxmProgramFindParameterByName(
          gxm->ge_texture_alpha_fragment_gxp, "uAlphaStep");
  gxm->ge_model_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uModel");
  gxm->ge_view_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uView");
  gxm->ge_projection_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uProjection");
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
      !gxm->ge_tfx_a_parameter[0] || !gxm->ge_tfx_a_parameter[1] ||
      !gxm->ge_tfx_b_parameter[0] || !gxm->ge_tfx_b_parameter[1] ||
      !gxm->ge_tfx_c_parameter[0] || !gxm->ge_tfx_c_parameter[1] ||
      !gxm->ge_tex_env_parameter[0] || !gxm->ge_tex_env_parameter[1] ||
      !gxm->ge_alpha_test_parameter ||
      !gxm->ge_alpha_step_parameter ||
      !gxm->ge_texture_alpha_test_parameter ||
      !gxm->ge_texture_alpha_step_parameter ||
      !gxm->ge_model_parameter ||
      !gxm->ge_view_parameter || !gxm->ge_projection_parameter ||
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
  attributes[2].streamIndex = 0;
  attributes[2].offset = offsetof(VitaMipsGeVertex, fog);
  attributes[2].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
  attributes[2].componentCount = 1;
  attributes[2].regIndex = sceGxmProgramParameterGetResourceIndex(
      sceGxmProgramFindParameterByName(gxm->ge_vertex_gxp, "aFog"));
  memcpy(attributes_3d, attributes, 2u * sizeof(attributes[0]));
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
  texture_attributes[3] = attributes[2];
  texture_attributes[3].regIndex = sceGxmProgramParameterGetResourceIndex(
      sceGxmProgramFindParameterByName(gxm->ge_texture_vertex_gxp, "aFog"));
  texture_attributes[4].streamIndex = 0;
  texture_attributes[4].offset = offsetof(VitaMipsGeVertex, specular);
  texture_attributes[4].format = SCE_GXM_ATTRIBUTE_FORMAT_U8N;
  texture_attributes[4].componentCount = 4;
  texture_attributes[4].regIndex = sceGxmProgramParameterGetResourceIndex(
      sceGxmProgramFindParameterByName(gxm->ge_texture_vertex_gxp, "aSpecular"));
  texture_attributes[5] = texture_attributes[3];
  texture_attributes[5].offset = offsetof(VitaMipsGeVertex, w);
  texture_attributes[5].regIndex = sceGxmProgramParameterGetResourceIndex(
      sceGxmProgramFindParameterByName(gxm->ge_texture_vertex_gxp, "aW"));
  memcpy(texture_attributes_3d, texture_attributes,
         sizeof(texture_attributes_3d));
  texture_attributes_3d[4] = texture_attributes[4];
  texture_attributes_3d[4].regIndex = sceGxmProgramParameterGetResourceIndex(
      sceGxmProgramFindParameterByName(gxm->ge_texture_vertex_3d_gxp,
                                       "aSpecular"));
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
  gxm->ge_depth_clamp_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_3d_gxp, "uDepthClamp");
  gxm->ge_texture_depth_clamp_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uDepthClamp");
  gxm->ge_fog_color_2d_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_vertex_gxp, "uFogColor2D");
  gxm->ge_texture_fog_color_2d_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_gxp, "uFogColor2D");
  gxm->ge_texture_env_u_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uEnvU");
  gxm->ge_texture_env_v_parameter = sceGxmProgramFindParameterByName(
      gxm->ge_texture_vertex_3d_gxp, "uEnvV");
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
           gxm->patcher, gxm->ge_vertex_id, attributes, 3, &stream, 1,
           &gxm->ge_vertex_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE texture vertex program";
  if ((result = sceGxmShaderPatcherCreateVertexProgram(
           gxm->patcher, gxm->ge_texture_vertex_id, texture_attributes, 6,
           &stream, 1, &gxm->ge_texture_vertex_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE texture 3D vertex program";
  if ((result = sceGxmShaderPatcherCreateVertexProgram(
           gxm->patcher, gxm->ge_texture_vertex_3d_id,
           texture_attributes_3d, 5, &stream, 1,
           &gxm->ge_texture_vertex_3d_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE 3D vertex program";
  if ((result = sceGxmShaderPatcherCreateVertexProgram(
           gxm->patcher, gxm->ge_vertex_3d_id, attributes_3d, 3, &stream, 1,
           &gxm->ge_vertex_3d_program)) < 0)
    goto fail;
  /* Framebuffer alpha is stencil on a PSP: ordinary draws leave it alone. */
  memset(&rgb_only, 0, sizeof(rgb_only));
  rgb_only.colorMask = SCE_GXM_COLOR_MASK_R | SCE_GXM_COLOR_MASK_G |
                       SCE_GXM_COLOR_MASK_B;
  rgb_only.colorFunc = SCE_GXM_BLEND_FUNC_NONE;
  rgb_only.alphaFunc = SCE_GXM_BLEND_FUNC_NONE;
  rgb_only.colorSrc = SCE_GXM_BLEND_FACTOR_ONE;
  rgb_only.colorDst = SCE_GXM_BLEND_FACTOR_ZERO;
  rgb_only.alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
  rgb_only.alphaDst = SCE_GXM_BLEND_FACTOR_ZERO;
  alpha_only = rgb_only;
  alpha_only.colorMask = SCE_GXM_COLOR_MASK_A;
  /* A clear never fogs. */
  plain_id = ge_fast_id(gxm, GE_FAST_PLAIN);
  if (!plain_id)
    plain_id = gxm->ge_fragment_id;
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, plain_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE,
           NULL, gxm->ge_vertex_gxp, &gxm->ge_fragment_clear_all_program)) < 0)
    goto fail;
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, plain_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE,
           &alpha_only, gxm->ge_vertex_gxp,
           &gxm->ge_fragment_clear_alpha_program)) < 0)
    goto fail;
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, plain_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE,
           &rgb_only, gxm->ge_vertex_gxp,
           &gxm->ge_fragment_clear_rgb_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_fragment_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, &rgb_only, gxm->ge_vertex_gxp,
           &gxm->ge_fragment_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE alpha fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_alpha_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, &rgb_only, gxm->ge_vertex_gxp,
           &gxm->ge_alpha_fragment_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE texture fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_texture_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, &rgb_only, gxm->ge_texture_vertex_gxp,
           &gxm->ge_texture_fragment_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE texture alpha fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_texture_alpha_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, &rgb_only, gxm->ge_texture_vertex_gxp,
           &gxm->ge_texture_alpha_fragment_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE texture 3D fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_texture_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, &rgb_only, gxm->ge_texture_vertex_3d_gxp,
           &gxm->ge_texture_fragment_3d_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE texture alpha 3D fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_texture_alpha_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, &rgb_only, gxm->ge_texture_vertex_3d_gxp,
           &gxm->ge_texture_alpha_fragment_3d_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE 3D fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, &rgb_only, gxm->ge_vertex_3d_gxp,
           &gxm->ge_fragment_3d_program)) < 0)
    goto fail;
  gxm->last_stage = "create GE alpha 3D fragment program";
  if ((result = sceGxmShaderPatcherCreateFragmentProgram(
           gxm->patcher, gxm->ge_alpha_fragment_id,
           SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
           SCE_GXM_MULTISAMPLE_NONE, &rgb_only, gxm->ge_vertex_3d_gxp,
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
           gxm->patcher, plain_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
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
    gxm->ge_last_fence = 0u;
    gxm->ge_last_fence_arena = 0u;
    gxm->ge_gpu_idle_waits = 0u;
    gxm->ge_scene_count = 0u;
    gxm->ge_list_count = 0u;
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
             SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, VITAMIPS_GXM_PSP_WIDTH,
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
             SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, VITAMIPS_GXM_STRIDE,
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
  ge_special_preload(gxm);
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
