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

/* With the clip flag off the GE doesn't clip triangles: one with a vertex outside the screen
   range, depth included, is dropped whole (measured on Sony's path under Adrenaline). Writes
   the triangles that stay, in order, as an independent list. */
int vitamips_ge_keep_triangles_in_range(
    const VitaMipsGeState *state, uint32_t primitive_type,
    const VitaMipsGeVertex *input, uint32_t input_count,
    VitaMipsGeVertex *output, uint32_t output_capacity,
    uint32_t *output_count);

/* PSP fog factor for a vertex in view space (forward points toward -Z). */
/* For a 3D point, line or sprite, which the CPU expands: do on the model-space
   vertex what the 3D vertex shader does for triangles (lighting, UV generation
   and fog). UVs come out in texels, as the 2D path expects. */
/* Lights one vertex on the CPU. Flat triangles need this: a shader would light
   each corner at its own position. Untextured, specular joins the colour. */
void vitamips_ge_light_vertex_color(const VitaMipsGeState *state,
                                    VitaMipsGeVertex *vertex);
void vitamips_ge_shade_screen_vertex(const VitaMipsGeState *state,
                                     VitaMipsGeVertex *vertex);
/* Nonzero unless every model-space vertex is outside the same clip plane. */
int vitamips_ge_bounding_box_visible(const VitaMipsGeState *state,
                                     const VitaMipsGeVertex *vertices,
                                     uint32_t count);
float vitamips_ge_fog_factor(float view_z, float fog_far, float fog_slope,
                             int enabled);

#endif
