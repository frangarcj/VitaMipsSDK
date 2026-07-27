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

void ge_apply_raster(VitaMipsVitaGxm *gxm,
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

void ge_apply_clear_clip(VitaMipsVitaGxm *gxm,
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
int ge_set_inv_half(VitaMipsVitaGxm *gxm,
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

int ge_set_3d_matrices(VitaMipsVitaGxm *gxm,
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

SceGxmFragmentProgram *ge_blend_fragment_program(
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
