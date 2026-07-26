#ifndef VITAMIPS_GE_TRANSFORM_H
#define VITAMIPS_GE_TRANSFORM_H

#include <stdint.h>

#include <vitamips/ge.h>

/* Project decoded 3D vertices into PSP through-mode screen coordinates. */
int vitamips_ge_project_to_screen(
    const VitaMipsGeState *state,
    const VitaMipsGeVertex *input, uint32_t count,
    VitaMipsGeVertex *output);

/* Homogeneously clip one 3D point/line/line-strip/sprite chunk against the
   near, far and positive-W planes, then project it into PSP through-mode
   coordinates. Line strips become independent line pairs because clipping
   can split their continuity. A fully clipped chunk succeeds with count 0. */
int vitamips_ge_clip_project_to_screen(
    const VitaMipsGeState *state, uint32_t primitive_type,
    const VitaMipsGeVertex *input, uint32_t input_count,
    VitaMipsGeVertex *output, uint32_t output_capacity,
    uint32_t *output_type, uint32_t *output_count);

/* PSP fog factor for a vertex in view space (forward points toward -Z). */
float vitamips_ge_fog_factor(float view_z, float fog_far, float fog_slope,
                             int enabled);

#endif
