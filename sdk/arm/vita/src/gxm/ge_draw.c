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
