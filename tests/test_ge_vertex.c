#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/ge_vertex.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

int main(void)
{
  static const uint8_t packed565_s8[8] = {
    0x1f, 0xf8, 0x80, 0x00, 0x7f, 0x00, 0x00, 0x00
  };
  static const uint8_t packed4444_s16[8] = {
    0x0f, 0xf0, 0x00, 0x80, 0x00, 0x00, 0xff, 0x7f
  };
  VitaMipsGeVertexLayout layout;
  VitaMipsGeVertexBasic2D vertex;
  uint8_t packed8888_f32[16];
  uint32_t color = 0x44332211u;
  float position[3] = {1.25f, -2.5f, 4.0f};

  CHECK(vitamips_ge_vertex_layout(
            VITAMIPS_GE_VTYPE_COLOR_8888 |
            VITAMIPS_GE_VTYPE_VERTEX_F32, &layout) == 0);
  CHECK(layout.color_offset == 0u && layout.position_offset == 4u &&
        layout.stride == 16u && !layout.transformed_2d);
  memcpy(packed8888_f32, &color, sizeof(color));
  memcpy(packed8888_f32 + 4u, position, sizeof(position));
  CHECK(vitamips_ge_vertex_decode(&layout, packed8888_f32, &vertex) == 0);
  CHECK(vertex.color == color && vertex.x == 1.25f &&
        vertex.y == -2.5f && vertex.z == 4.0f);

  CHECK(vitamips_ge_vertex_layout(
            VITAMIPS_GE_VTYPE_COLOR_5650 |
            VITAMIPS_GE_VTYPE_VERTEX_S8, &layout) == 0);
  CHECK(layout.color_offset == 0u && layout.position_offset == 2u &&
        layout.stride == 8u);
  CHECK(vitamips_ge_vertex_decode(&layout, packed565_s8, &vertex) == 0);
  CHECK(vertex.color == 0xffff00ffu && vertex.x == -1.0f &&
        vertex.y == 0.0f && vertex.z == 1.0f);

  CHECK(vitamips_ge_vertex_layout(
            VITAMIPS_GE_VTYPE_COLOR_4444 |
            VITAMIPS_GE_VTYPE_VERTEX_S16 |
            VITAMIPS_GE_VTYPE_TRANSFORM_2D, &layout) == 0);
  CHECK(layout.position_offset == 2u && layout.stride == 8u &&
        layout.transformed_2d);
  CHECK(vitamips_ge_vertex_decode(&layout, packed4444_s16, &vertex) == 0);
  CHECK(vertex.color == 0xff0000ffu && vertex.x == -32768.0f &&
        vertex.y == 0.0f && vertex.z == 32767.0f);

  CHECK(vitamips_ge_vertex_layout(
            VITAMIPS_GE_VTYPE_COLOR_8888 |
            VITAMIPS_GE_VTYPE_VERTEX_S16 |
            VITAMIPS_GE_VTYPE_INDEX_U16, &layout) == 0);
  CHECK(layout.position_offset == 4u && layout.stride == 12u);
  CHECK(vitamips_ge_vertex_layout(VITAMIPS_GE_VTYPE_VERTEX_F32,
                                   &layout) < 0);
  CHECK(vitamips_ge_vertex_layout(
            VITAMIPS_GE_VTYPE_COLOR_8888 |
            VITAMIPS_GE_VTYPE_VERTEX_F32 | 1u, &layout) < 0);
  CHECK(vitamips_ge_vertex_layout(
            VITAMIPS_GE_VTYPE_COLOR_8888 |
            VITAMIPS_GE_VTYPE_VERTEX_F32 | (1u << 21), &layout) < 0);

  puts("ok: PSP GE compact vertex layout and canonical decode");
  return 0;
}
