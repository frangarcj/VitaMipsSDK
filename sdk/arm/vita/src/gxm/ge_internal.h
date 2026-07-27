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

/* ge_scene.c */
VitaMipsGeVertex *ge_reserve_vertices_rotating(VitaMipsVitaGxm *gxm,
                                               uint32_t count);
int ge_begin_scene(VitaMipsVitaGxm *gxm, void *frame_pixels,
                   uint32_t frame_stride, uint32_t frame_format,
                   void *depth_pixels, uint32_t depth_stride,
                   uint32_t depth_address, int private_stencil);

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
                    const SceGxmProgramParameter *parameter);
int ge_set_3d_matrices(VitaMipsVitaGxm *gxm,
                       const VitaMipsGeState *state);
SceGxmFragmentProgram *ge_blend_fragment_program(
    VitaMipsVitaGxm *gxm, const VitaMipsGeState *state,
    int transformed_2d);

#endif
