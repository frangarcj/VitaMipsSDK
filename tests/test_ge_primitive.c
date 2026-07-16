#include <vitamips/ge_primitive.h>

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static VitaMipsGeVertex vertex(uint32_t value)
{
  return (VitaMipsGeVertex){
      0xff000000u | value, (float)value, (float)(value + 10u),
      (float)(value + 20u), (float)(value + 30u), (float)(value + 40u)};
}

static void expect_vertex(const VitaMipsGeVertex *actual,
                          uint32_t value)
{
  assert(actual->color == (0xff000000u | value));
  assert(actual->x == (float)value);
  assert(actual->y == (float)(value + 10u));
  assert(actual->z == (float)(value + 20u));
  assert(actual->u == (float)(value + 30u));
  assert(actual->v == (float)(value + 40u));
}

static void test_native_topologies(void)
{
  VitaMipsGeVertex input[5];
  VitaMipsGeVertex output[30];
  uint32_t type;
  uint32_t count;
  uint32_t index;

  for (index = 0u; index < 5u; index++)
    input[index] = vertex(index + 1u);
  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_POINTS, 1,
                                     input, 5u, output, 30u,
                                     &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLES && count == 30u);
  assert(output[0].x == 2.0f && output[0].y == 12.0f);
  expect_vertex(&output[29], 5u);

  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_LINES, 1,
                                     input, 5u, output, 30u,
                                     &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLES && count == 12u);

  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_TRIANGLES, 1,
                                     input, 5u, output, 16u,
                                     &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLES && count == 3u);

  assert(vitamips_ge_primitive_lower(
             VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP, 0,
             input, 5u, output, 16u, &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP && count == 5u);
  assert(vitamips_ge_primitive_lower(
             VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN, 0,
             input, 5u, output, 16u, &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN && count == 5u);
}

static void test_line_strip(void)
{
  VitaMipsGeVertex input[4] = {
    vertex(1u), vertex(2u), vertex(3u), vertex(4u)
  };
  VitaMipsGeVertex output[18];
  uint32_t type;
  uint32_t count;

  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_LINE_STRIP, 1,
                                     input, 4u, output, 18u,
                                     &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLES && count == 18u);
  expect_vertex(&output[2], 1u);
  expect_vertex(&output[8], 2u);
  expect_vertex(&output[14], 3u);
}

static void test_sprite_uses_second_vertex_attributes(void)
{
  VitaMipsGeVertex input[3] = {
    {0x01020304u, 10.0f, 20.0f, 30.0f, 2.0f, 3.0f},
    {0xaabbccddu, 40.0f, 60.0f, 70.0f, 6.0f, 7.0f},
    vertex(99u)
  };
  VitaMipsGeVertex output[6];
  static const float expected_x[6] = {40, 40, 10, 10, 40, 10};
  static const float expected_y[6] = {60, 20, 20, 60, 60, 20};
  static const float expected_u[6] = {6, 6, 2, 2, 6, 2};
  static const float expected_v[6] = {7, 3, 3, 7, 7, 3};
  uint32_t type;
  uint32_t count;
  uint32_t index;

  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_SPRITES, 1,
                                     input, 3u, output, 6u,
                                     &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_TRIANGLES && count == 6u);
  for (index = 0u; index < 6u; index++) {
    assert(output[index].color == input[1].color);
    assert(output[index].x == expected_x[index]);
    assert(output[index].y == expected_y[index]);
    assert(output[index].z == input[1].z);
    assert(output[index].u == expected_u[index]);
    assert(output[index].v == expected_v[index]);
  }
  input[1].z = 70000.0f;
  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_SPRITES, 1,
                                     input, 2u, output, 6u,
                                     &type, &count) == 0);
  assert(output[0].z == 65535.0f && output[5].z == 65535.0f);
  input[1].z = -1.0f;
  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_SPRITES, 1,
                                     input, 2u, output, 6u,
                                     &type, &count) == 0);
  assert(output[0].z == 0.0f && output[5].z == 0.0f);
}

static void test_rejections(void)
{
  VitaMipsGeVertex input[3] = {
    vertex(1u), vertex(2u), vertex(3u)
  };
  VitaMipsGeVertex output[6];
  uint32_t type;
  uint32_t count;

  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_SPRITES, 0,
                                     input, 2u, output, 6u,
                                     &type, &count) < 0);
  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_POINTS, 0,
                                     input, 1u, output, 6u,
                                     &type, &count) < 0);
  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_LINE_STRIP, 1,
                                     input, 3u, output, 6u,
                                     &type, &count) < 0);
  assert(vitamips_ge_primitive_lower(7u, 1, input, 3u, output, 6u,
                                     &type, &count) < 0);
  assert(vitamips_ge_primitive_lower(VITAMIPS_GE_PRIMITIVE_TRIANGLES, 1,
                                     input, 2u, output, 6u,
                                     &type, &count) < 0);
}

int main(void)
{
  test_native_topologies();
  test_line_strip();
  test_sprite_uses_second_vertex_attributes();
  test_rejections();
  puts("ge primitive tests: PASS");
  return 0;
}
