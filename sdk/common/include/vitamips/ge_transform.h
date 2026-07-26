#ifndef VITAMIPS_GE_TRANSFORM_H
#define VITAMIPS_GE_TRANSFORM_H

#include <stdint.h>

#include <vitamips/ge.h>

/* Project decoded 3D vertices into PSP through-mode screen coordinates. */
int vitamips_ge_project_to_screen(
    const VitaMipsGeState *state,
    const VitaMipsGeVertex *input, uint32_t count,
    VitaMipsGeVertex *output);

/* PSP fog factor for a vertex in view space (forward points toward -Z). */
float vitamips_ge_fog_factor(float view_z, float fog_far, float fog_slope,
                             int enabled);

#endif
