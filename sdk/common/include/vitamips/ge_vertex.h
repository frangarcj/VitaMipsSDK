#ifndef VITAMIPS_GE_VERTEX_H
#define VITAMIPS_GE_VERTEX_H

#include <stdint.h>

#include <vitamips/ge.h>

typedef struct VitaMipsGeVertexLayout {
  uint32_t vertex_type;
  uint16_t stride;
  uint16_t texture_offset;
  uint16_t color_offset;
  uint16_t normal_offset;
  uint16_t position_offset;
  uint8_t texture_size;
  uint8_t color_size;
  uint8_t normal_size;
  uint8_t position_size;
  uint8_t transformed_2d;
  uint8_t reserved[3];
} VitaMipsGeVertexLayout;

int vitamips_ge_vertex_layout(uint32_t vertex_type,
                              VitaMipsGeVertexLayout *layout);
int vitamips_ge_vertex_decode(const VitaMipsGeVertexLayout *layout,
                              const void *source,
                              VitaMipsGeVertexBasic2D *vertex);

#endif
