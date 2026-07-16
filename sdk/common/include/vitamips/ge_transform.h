#ifndef VITAMIPS_GE_TRANSFORM_H
#define VITAMIPS_GE_TRANSFORM_H

#include <stdint.h>

#include <vitamips/ge.h>

/* Project decoded 3D vertices into PSP through-mode screen coordinates. */
int vitamips_ge_project_to_screen(
    const VitaMipsGeState *state,
    const VitaMipsGeVertexBasic2D *input, uint32_t count,
    VitaMipsGeVertexBasic2D *output);

#endif
