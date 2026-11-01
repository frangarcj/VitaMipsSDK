#ifndef VITAMIPS_GE_PATCH_H
#define VITAMIPS_GE_PATCH_H

#include <vitamips/ge.h>

/* Evaluate a Bezier (spline == 0) or spline surface on a regular grid. control is
   points_u * points_v canonical vertices, row by row. The output grid has *nu * *nv
   vertices with interpolated position, colour and UV, and a normal from the surface
   tangents, reversed when facing is set. has_uv == 0 generates UVs across each
   patch. Returns -1 for an invalid size or an output that does not fit. */
int vitamips_ge_patch_grid(const VitaMipsGeVertex *control, uint32_t points_u,
                           uint32_t points_v, int spline, uint32_t type_u,
                           uint32_t type_v, uint32_t tess_u, uint32_t tess_v,
                           int has_uv, int facing, VitaMipsGeVertex *output,
                           uint32_t capacity, uint32_t *nu, uint32_t *nv);

#endif
