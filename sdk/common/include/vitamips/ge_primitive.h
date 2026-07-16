#ifndef VITAMIPS_GE_PRIMITIVE_H
#define VITAMIPS_GE_PRIMITIVE_H

#include <stdint.h>

#include <vitamips/ge.h>

#define VITAMIPS_GE_MAX_PRIMITIVE_VERTICES 96u
#define VITAMIPS_GE_MAX_LOWERED_VERTICES \
  (VITAMIPS_GE_MAX_PRIMITIVE_VERTICES * 6u)

enum VitaMipsGePrimitiveType {
  VITAMIPS_GE_PRIMITIVE_POINTS = 0,
  VITAMIPS_GE_PRIMITIVE_LINES = 1,
  VITAMIPS_GE_PRIMITIVE_LINE_STRIP = 2,
  VITAMIPS_GE_PRIMITIVE_TRIANGLES = 3,
  VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP = 4,
  VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN = 5,
  VITAMIPS_GE_PRIMITIVE_SPRITES = 6
};

/*
 * Convert PSP GE topology to the subset consumed by the Vita GXM backend.
 * Points, lines, line strips and sprites must already be in PSP through/2D
 * coordinates: the real GE expands them after projection, not in object
 * space. Triangle lists/strips/fans retain either 2D or 3D coordinates.
 */
int vitamips_ge_primitive_lower(
    uint32_t primitive_type, int transformed_2d,
    const VitaMipsGeVertexBasic2D *input, uint32_t input_count,
    VitaMipsGeVertexBasic2D *output, uint32_t output_capacity,
    uint32_t *output_type, uint32_t *output_count);

#endif
