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

/* Grow the open scene's drawn rectangle, by the vertices where they are in screen
   space and by the scissor where they are not. */
static void ge_mark_drawn(VitaMipsVitaGxm *gxm, const VitaMipsGeRasterState *raster,
                          const VitaMipsGeVertex *vertices, uint32_t count)
{
  int x1 = raster->scissor_x1;
  int y1 = raster->scissor_y1;
  int x2 = raster->scissor_x2;
  int y2 = raster->scissor_y2;
  if (vertices && count != 0u) {
    float left = vertices[0].x;
    float right = vertices[0].x;
    float top = vertices[0].y;
    float bottom = vertices[0].y;
    uint32_t index;
    for (index = 1u; index < count; index++) {
      left = vertices[index].x < left ? vertices[index].x : left;
      right = vertices[index].x > right ? vertices[index].x : right;
      top = vertices[index].y < top ? vertices[index].y : top;
      bottom = vertices[index].y > bottom ? vertices[index].y : bottom;
    }
    /* One past on each side, for the pixels a point or line reaches. */
    if (left - 1.0f > (float)x1)
      x1 = (int)left - 1;
    if (top - 1.0f > (float)y1)
      y1 = (int)top - 1;
    if (right + 1.0f < (float)x2)
      x2 = (int)right + 1;
    if (bottom + 1.0f < (float)y2)
      y2 = (int)bottom + 1;
  }
  if (!gxm->ge_scene_drawn) {
    gxm->ge_scene_drawn = 1;
    gxm->ge_dirty_x1 = x1;
    gxm->ge_dirty_y1 = y1;
    gxm->ge_dirty_x2 = x2;
    gxm->ge_dirty_y2 = y2;
    return;
  }
  gxm->ge_dirty_x1 = x1 < gxm->ge_dirty_x1 ? x1 : gxm->ge_dirty_x1;
  gxm->ge_dirty_y1 = y1 < gxm->ge_dirty_y1 ? y1 : gxm->ge_dirty_y1;
  gxm->ge_dirty_x2 = x2 > gxm->ge_dirty_x2 ? x2 : gxm->ge_dirty_x2;
  gxm->ge_dirty_y2 = y2 > gxm->ge_dirty_y2 ? y2 : gxm->ge_dirty_y2;
}

static SceGxmFragmentProgram *ge_clear_program(VitaMipsVitaGxm *gxm,
                                               uint8_t flags)
{
  int writes_color = (flags & VITAMIPS_GE_CLEAR_COLOR) != 0u;
  int writes_alpha = (flags & VITAMIPS_GE_CLEAR_STENCIL) != 0u;
  return writes_color && writes_alpha ? gxm->ge_fragment_clear_all_program :
         writes_color ? gxm->ge_fragment_clear_rgb_program :
         writes_alpha ? gxm->ge_fragment_clear_alpha_program :
                        gxm->ge_fragment_no_color_program;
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
  float alpha_step;
  uint32_t special_key;
  int fast_kind = -1;
  int clear;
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
    uint32_t stage_start = sceKernelGetProcessTimeLow();
    int stage_result = vitamips_vita_gxm_ge_stage_texture(
        gxm, &state->texture, texture_pixels, clut_pixels, &texture);
    gxm->ge_stage_us += sceKernelGetProcessTimeLow() - stage_start;
    if (stage_result < 0)
      return -1;
    if (transformed_2d)
      for (index = 0u; index < vertex_count; index++) {
        destination[index].u /= (float)state->texture.width[0];
        destination[index].v /= (float)state->texture.height[0];
      }
  }
  clear = state->raster.clear_enabled != 0u;
  /* A masked clear needs the destination; see the sprite path in the clear below. */
  special_key = clear ? (state->raster.mask_rgb != 0u ? GE_SPECIAL_KEY_MASKED : 0u) :
      ge_special_key(state);
  fragment_program = NULL;
  if (clear) {
    fragment_program = ge_clear_program(gxm, state->raster.clear_flags);
  } else if (!special_key) {
    fast_kind = ge_fast_kind(state);
    if (fast_kind >= 0)
      fragment_program = ge_fast_program(gxm, fast_kind, transformed_2d);
    /* The fixed programs do everything the fast ones do. */
    if (!fragment_program) {
      fast_kind = -1;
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
    }
    if (state->raster.blend_enabled) {
      fragment_program = ge_blend_fragment_program(gxm, state, transformed_2d);
      if (!fragment_program)
        return -1;
    }
  }

  /* A blend that reads destination alpha reads the stencil. */
  if (state->raster.blend_enabled && gxm->ge_stencil_dirty &&
      ((state->raster.blend_src >= 4u && state->raster.blend_src <= 5u) ||
       (state->raster.blend_src >= 8u && state->raster.blend_src <= 9u) ||
       (state->raster.blend_dst >= 4u && state->raster.blend_dst <= 5u) ||
       (state->raster.blend_dst >= 8u && state->raster.blend_dst <= 9u)))
    vitamips_vita_gxm_ge_sync_stencil_alpha(gxm);
  /* With fewer alpha bits the stored stencil is not what was written: 5551 reads
     back as 0 or 255 and 4444 as a doubled nibble. The plane holds whole bytes,
     so it round-trips through alpha before anything compares against it. */
  if (state->raster.stencil_test_enabled && gxm->ge_stencil_dirty &&
      gxm->ge_stencil_unkept &&
      (state->raster.frame_format == 1u || state->raster.frame_format == 2u)) {
    vitamips_vita_gxm_ge_sync_stencil_alpha(gxm);
    gxm->ge_stencil_valid = 0;
  }
  if (state->raster.stencil_test_enabled) {
    int stepped =
        (state->raster.frame_format == 1u || state->raster.frame_format == 2u) &&
        (state->raster.stencil_fail >= 4u || state->raster.stencil_zfail >= 4u ||
         state->raster.stencil_zpass >= 4u);
    /* REPLACE stores the reference, which 5551 keeps only as 0 or 255 and 4444 only
       as a doubled nibble. Anything else needs the round trip before a compare. */
    int replace = state->raster.stencil_fail == 2u ||
        state->raster.stencil_zfail == 2u || state->raster.stencil_zpass == 2u;
    uint8_t reference = state->raster.stencil_ref;
    int kept = state->raster.frame_format == 1u ?
        reference == 0u || reference == 255u :
        (reference >> 4) * 17u == reference;
    gxm->ge_stencil_stepped = stepped;
    gxm->ge_stencil_unkept = stepped || (replace && !kept);
  }
  if ((result = ge_begin_scene(gxm, frame_pixels,
                               state->raster.frame_stride,
                               state->raster.frame_format,
                               depth_pixels, state->raster.depth_stride,
                               state->raster.depth_address,
                               clear ?
                                   (state->raster.clear_flags &
                                    VITAMIPS_GE_CLEAR_STENCIL) != 0u &&
                                   state->raster.frame_format != 0u :
                                   state->raster.stencil_test_enabled,
                               vitamips_vita_gxm_ge_target_height(
                                   &state->raster),
                               clear ?
                                   (state->raster.clear_flags &
                                    (VITAMIPS_GE_CLEAR_DEPTH |
                                     VITAMIPS_GE_CLEAR_STENCIL)) != 0u :
                                   state->raster.depth_test_enabled ||
                                   state->raster.stencil_test_enabled)) < 0)
    return result;
  ge_apply_raster(gxm, &state->raster, transformed_2d, clear,
                  (uint8_t)(vertices[0].color >> 24));
  sceGxmSetVertexProgram(
      gxm->context, state->raster.texture_enabled ?
          (transformed_2d ? gxm->ge_texture_vertex_program :
                            gxm->ge_texture_vertex_3d_program) :
          (transformed_2d ? gxm->ge_vertex_program :
                            gxm->ge_vertex_3d_program));
  if (special_key) {
    if ((result = ge_special_bind(gxm, special_key, state, transformed_2d,
                                  &texture)) < 0)
      return result;
  } else {
  sceGxmSetFragmentProgram(gxm->context, fragment_program);
  if (fast_kind >= 0) {
    if (state->raster.texture_enabled &&
        (result = sceGxmSetFragmentTexture(gxm->context, 0u, &texture)) < 0)
      return result;
    if (state->raster.alpha_test_enabled) {
      ge_alpha_uniforms(&state->raster, alpha_test, &alpha_step);
      if ((result = sceGxmReserveFragmentDefaultUniformBuffer(
               gxm->context, &uniforms)) < 0 ||
          (result = sceGxmSetUniformDataF(
               uniforms, gxm->ge_fast_alpha_test[fast_kind], 0, 4,
               alpha_test)) < 0 ||
          (result = sceGxmSetUniformDataF(
               uniforms, gxm->ge_fast_alpha_step[fast_kind], 0, 1,
               &alpha_step)) < 0)
        return result;
    }
  } else {
  if (state->raster.texture_enabled || state->raster.alpha_test_enabled) {
    if ((result = sceGxmReserveFragmentDefaultUniformBuffer(
             gxm->context, &uniforms)) < 0)
      return result;
  }
  if (state->raster.alpha_test_enabled) {
    ge_alpha_uniforms(&state->raster, alpha_test, &alpha_step);
    if ((result = sceGxmSetUniformDataF(
             uniforms, state->raster.texture_enabled ?
                 gxm->ge_texture_alpha_test_parameter :
                 gxm->ge_alpha_test_parameter,
             0, 4, alpha_test)) < 0 ||
        (result = sceGxmSetUniformDataF(
             uniforms, state->raster.texture_enabled ?
                 gxm->ge_texture_alpha_step_parameter :
                 gxm->ge_alpha_step_parameter,
             0, 1, &alpha_step)) < 0)
      return result;
  }
  if (state->raster.texture_enabled) {
    uint32_t variant = state->raster.alpha_test_enabled ? 1u : 0u;
    uint32_t sampler = state->raster.alpha_test_enabled ?
        gxm->ge_texture_alpha_sampler : gxm->ge_texture_sampler;
    float tfx_a[4];
    float tfx_b[4];
    float tfx_c[3];
    float tex_env[3];
    ge_tfx_coefficients(state, tfx_a, tfx_b, tfx_c, tex_env);
    if ((result = sceGxmSetUniformDataF(
             uniforms, gxm->ge_tfx_a_parameter[variant], 0, 4, tfx_a)) < 0 ||
        (result = sceGxmSetUniformDataF(
             uniforms, gxm->ge_tfx_b_parameter[variant], 0, 4, tfx_b)) < 0 ||
        (result = sceGxmSetUniformDataF(
             uniforms, gxm->ge_tfx_c_parameter[variant], 0, 3, tfx_c)) < 0 ||
        (result = sceGxmSetUniformDataF(
             uniforms, gxm->ge_tex_env_parameter[variant], 0, 3, tex_env)) < 0 ||
        (result = sceGxmSetFragmentTexture(
             gxm->context, sampler, &texture)) < 0)
      return result;
  }
  }
  }
  if (!transformed_2d && (result = ge_set_3d_matrices(gxm, state)) < 0)
    return result;
  if (transformed_2d &&
      (result = ge_set_inv_half(
           gxm, state->raster.texture_enabled ?
                    gxm->ge_texture_inv_half_parameter :
                    gxm->ge_inv_half_parameter,
           state->raster.texture_enabled ?
               gxm->ge_texture_fog_color_2d_parameter :
               gxm->ge_fog_color_2d_parameter,
           state->raster.fog_color)) < 0)
    return result;
  sceGxmSetVertexStream(gxm->context, 0, destination);
  /* From the caller's copy: the arena is uncached, so reading it back is slow. */
  ge_mark_drawn(gxm, &state->raster, transformed_2d ? vertices : NULL,
                vertex_count);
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
      color, x1, y1, depth, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0u, 0.0f};
  destination[1] = (VitaMipsGeVertex){
      color, (float)x1 + 2.0f * (float)(x2 - x1), y1, depth, 0.0f, 0.0f,
      0.0f, 0.0f, 1.0f, 1.0f, 0u, 0.0f};
  destination[2] = (VitaMipsGeVertex){
      color, x1, (float)y1 + 2.0f * (float)(y2 - y1), depth, 0.0f, 0.0f,
      0.0f, 0.0f, 1.0f, 1.0f, 0u, 0.0f};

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
    /* 5650 has no stencil to clear. */
    private_stencil =
        (pass_raster.clear_flags & VITAMIPS_GE_CLEAR_STENCIL) != 0u &&
        pass_raster.frame_format != 0u;
    /* A clear stores its value as is, kept or not. */
    if (private_stencil) {
      uint8_t reference = (uint8_t)(color >> 24);
      gxm->ge_stencil_unkept = pass_raster.frame_format == 1u ?
          reference != 0u && reference != 255u :
          (reference >> 4) * 17u != reference;
      gxm->ge_stencil_stepped = 0;
    }
    if (private_stencil)
      gxm->ge_stencil_overwrite = x1 == 0u && y1 == 0u &&
          pass_raster.scissor_x1 == 0u && pass_raster.scissor_y1 == 0u &&
          (uint32_t)x2 + 1u >= (pass_raster.frame_stride == VITAMIPS_VITA_STRIDE ?
                                VITAMIPS_GXM_WIDTH : VITAMIPS_GXM_PSP_WIDTH) &&
          (uint32_t)pass_raster.scissor_x2 + 1u >=
              (pass_raster.frame_stride == VITAMIPS_VITA_STRIDE ?
               VITAMIPS_GXM_WIDTH : VITAMIPS_GXM_PSP_WIDTH) &&
          (uint32_t)y2 + 1u >= vitamips_vita_gxm_ge_target_height(&pass_raster) &&
          (uint32_t)pass_raster.scissor_y2 + 1u >=
              vitamips_vita_gxm_ge_target_height(&pass_raster);
    if ((result = ge_begin_scene(gxm, frame_pixels,
                                 pass_raster.frame_stride,
                                 pass_raster.frame_format,
                                 depth_pixels, pass_raster.depth_stride,
                                 pass_raster.depth_address,
                                 private_stencil,
                                 vitamips_vita_gxm_ge_target_height(
                                     &pass_raster),
                                 (pass_raster.clear_flags &
                                  (VITAMIPS_GE_CLEAR_DEPTH |
                                   VITAMIPS_GE_CLEAR_STENCIL)) != 0u)) < 0)
      return result;
    gxm->ge_stencil_overwrite = 0;
    ge_apply_raster(gxm, &pass_raster, 1, 1, (uint8_t)(color >> 24));
    ge_apply_clear_clip(gxm, &pass_raster, x1, y1, x2, y2);
    sceGxmSetVertexProgram(gxm->context, gxm->ge_vertex_program);
    if ((result = ge_set_inv_half(gxm, gxm->ge_inv_half_parameter,
                                  gxm->ge_fog_color_2d_parameter, 0u)) < 0)
      return result;
    /* The pixel mask applies to clears too, and only a program reading the
       destination can honour it bit by bit. */
    if ((pass_raster.clear_flags & VITAMIPS_GE_CLEAR_COLOR) != 0u &&
        pass_raster.mask_rgb != 0u) {
      static VitaMipsGeState masked;
      masked.raster = pass_raster;
      if ((result = ge_special_bind(gxm, GE_SPECIAL_KEY_MASKED, &masked, 1, NULL)) < 0)
        return result;
    } else {
      sceGxmSetFragmentProgram(gxm->context,
                               ge_clear_program(gxm, pass_raster.clear_flags));
    }
    sceGxmSetVertexStream(gxm->context, 0, destination);
    ge_mark_drawn(gxm, &pass_raster, NULL, 0u);
    gxm->last_stage = "GE clear draw";
    if ((result = sceGxmDraw(gxm->context, SCE_GXM_PRIMITIVE_TRIANGLES,
                             SCE_GXM_INDEX_FORMAT_U16, gxm->indices, 3)) < 0)
      return result;
  }
  return 0;
}
