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
  VitaMipsGeVertex vertex;
  uint8_t packed8888_f32[16];
  uint32_t color = 0x44332211u;
  float position[3] = {1.25f, -2.5f, 4.0f};
  uint8_t composite[20] = {0};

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
        layout.stride == 6u);
  CHECK(vitamips_ge_vertex_decode(&layout, packed565_s8, &vertex) == 0);
  CHECK(vertex.color == 0xffff00ffu && vertex.x == -1.0f &&
        vertex.y == 0.0f && vertex.z == 127.0f / 128.0f);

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
  /* Colorless vertices are valid (gpSP's textured present sprite) and
     decode with an opaque white default. */
  CHECK(vitamips_ge_vertex_layout(VITAMIPS_GE_VTYPE_VERTEX_F32,
                                   &layout) == 0);
  CHECK(layout.color_size == 0u && layout.position_offset == 0u &&
        layout.stride == 12u);
  {
    float bare_position[3] = {2.0f, 3.0f, 4.0f};
    CHECK(vitamips_ge_vertex_decode(&layout, bare_position, &vertex) == 0);
    CHECK(vertex.color == 0xffffffffu && vertex.x == 2.0f &&
          vertex.y == 3.0f && vertex.z == 4.0f);
  }
  CHECK(vitamips_ge_vertex_layout(
            VITAMIPS_GE_VTYPE_COLOR_8888 |
            VITAMIPS_GE_VTYPE_VERTEX_F32 | (1u << 17), &layout) < 0);
  CHECK(vitamips_ge_vertex_layout(
            VITAMIPS_GE_VTYPE_COLOR_8888 |
            VITAMIPS_GE_VTYPE_VERTEX_F32 | (1u << 21), &layout) < 0);

  color = 0xffccbbaau;
  {
    uint16_t texture[2] = {64u, 128u};
    int16_t compact_position[3] = {-32768, 0, 32767};
    memcpy(composite, texture, sizeof(texture));
    memcpy(composite + 4u, &color, sizeof(color));
    composite[8] = 0x7f;
    composite[9] = 0;
    composite[10] = 0x80;
    memcpy(composite + 12u, compact_position, sizeof(compact_position));
  }
  CHECK(vitamips_ge_vertex_layout(
            2u | VITAMIPS_GE_VTYPE_COLOR_8888 | (1u << 5) |
            VITAMIPS_GE_VTYPE_VERTEX_S16, &layout) == 0);
  CHECK(layout.texture_offset == 0u && layout.texture_size == 2u &&
        layout.color_offset == 4u && layout.normal_offset == 8u &&
        layout.normal_size == 1u && layout.position_offset == 12u &&
        layout.stride == 20u);
  CHECK(vitamips_ge_vertex_decode(&layout, composite, &vertex) == 0);
  CHECK(vertex.color == color && vertex.x == -1.0f && vertex.y == 0.0f &&
        vertex.z == 32767.0f / 32768.0f &&
        vertex.u == 64.0f / 32768.0f && vertex.v == 128.0f / 32768.0f &&
        vertex.nx == 127.0f / 128.0f && vertex.ny == 0.0f &&
        vertex.nz == -1.0f);

  /* Stride aligns to the largest component: S16 alone is 6 bytes. */
  CHECK(vitamips_ge_vertex_layout(VITAMIPS_GE_VTYPE_VERTEX_S16, &layout) == 0);
  CHECK(layout.stride == 6u);

  /* Two morph frames blended by MORPHWEIGHT. */
  {
    VitaMipsGeState state;
    float frames[6] = {0.0f, 2.0f, 4.0f, 2.0f, 4.0f, 8.0f};
    vitamips_ge_state_init(&state);
    state.morph_weight[0] = 0.5f;
    state.morph_weight[1] = 0.5f;
    CHECK(vitamips_ge_vertex_layout(VITAMIPS_GE_VTYPE_VERTEX_F32 | (1u << 18),
                                    &layout) == 0);
    CHECK(layout.morph_count == 2u && layout.stride == 24u);
    CHECK(vitamips_ge_vertex_decode_state(&layout, &state, frames,
                                          &vertex) == 0);
    CHECK(vertex.x == 1.0f && vertex.y == 3.0f && vertex.z == 6.0f);
    state.lighting.material_ambient = 0x00112233u;
    state.lighting.material_alpha = 0x44u;
    CHECK(vitamips_ge_vertex_decode_state(&layout, &state, frames,
                                          &vertex) == 0);
    CHECK(vertex.color == 0x44112233u);
    state.reverse_normal = 1u;
    CHECK(vitamips_ge_vertex_decode_state(&layout, &state, frames,
                                          &vertex) == 0);
    CHECK(vertex.nz == -1.0f);
  }

  /* Two bones weighted half each: the second translates x by 4. */
  {
    VitaMipsGeState state;
    float skinned[5] = {0.5f, 0.5f, 1.0f, 2.0f, 3.0f};
    vitamips_ge_state_init(&state);
    state.bone_matrix[12u + 9u] = 4.0f;
    CHECK(vitamips_ge_vertex_layout(
              VITAMIPS_GE_VTYPE_VERTEX_F32 | (3u << 9) | (1u << 14),
              &layout) == 0);
    CHECK(layout.weight_size == 4u && layout.weight_count == 2u &&
          layout.position_offset == 8u && layout.stride == 20u);
    CHECK(vitamips_ge_vertex_decode_state(&layout, &state, skinned,
                                          &vertex) == 0);
    CHECK(vertex.x == 3.0f && vertex.y == 2.0f && vertex.z == 3.0f);
  }

  puts("ok: PSP GE compact vertex layout and canonical decode");
  return 0;
}
