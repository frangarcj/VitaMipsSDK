#include <vitamips/ge_transform.h>
#include <vitamips/ge_primitive.h>

#include <assert.h>
#include <math.h>
#include <stdio.h>

static int close_enough(float left, float right)
{
  return fabsf(left - right) < 0.0001f;
}

static void test_default_viewport(void)
{
  VitaMipsGeState state;
  VitaMipsGeVertex input[3] = {
    {0xff010203u, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f},
    {0xff040506u, 1.0f, -1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f},
    {0xff070809u, -1.0f, 1.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f}
  };
  VitaMipsGeVertex output[3];

  vitamips_ge_state_init(&state);
  assert(vitamips_ge_project_to_screen(&state, input, 3u, output) == 0);
  assert(output[0].color == input[0].color);
  assert(output[1].u == 1.0f && output[2].v == 1.0f);
  assert(close_enough(output[0].x, 240.0f));
  assert(close_enough(output[0].y, 136.0f));
  assert(close_enough(output[0].z, 32767.5f));
  assert(close_enough(output[1].x, 480.0f));
  assert(close_enough(output[1].y, 272.0f));
  assert(close_enough(output[1].z, 65535.0f));
  assert(close_enough(output[2].x, 0.0f));
  assert(close_enough(output[2].y, 0.0f));
  assert(close_enough(output[2].z, 0.0f));
}

static void test_affine_and_perspective_divide(void)
{
  VitaMipsGeState state;
  VitaMipsGeVertex input = {
    0xffffffffu, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f
  };
  VitaMipsGeVertex output;

  vitamips_ge_state_init(&state);
  state.model_matrix[9] = 1.0f;
  state.projection_matrix[10] = 0.5f;
  state.projection_matrix[11] = 1.0f;
  state.projection_matrix[15] = 0.0f;
  assert(vitamips_ge_project_to_screen(&state, &input, 1u, &output) == 0);
  assert(close_enough(output.x, 360.0f));
  assert(close_enough(output.y, 136.0f));
  assert(close_enough(output.z, 49151.25f));
}

static void test_zero_w_rejected(void)
{
  VitaMipsGeState state;
  VitaMipsGeVertex input = {
    0xffffffffu, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f
  };
  VitaMipsGeVertex output;

  vitamips_ge_state_init(&state);
  state.projection_matrix[15] = 0.0f;
  assert(vitamips_ge_project_to_screen(&state, &input, 1u, &output) < 0);
}

/* A vertex behind the eye has negative clip w. The old absolute-value
   check divided by it and projected mirrored geometry. */
static void test_negative_w_rejected(void)
{
  VitaMipsGeState state;
  VitaMipsGeVertex input = {
    0xffffffffu, 0.0f, 0.0f, -2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f
  };
  VitaMipsGeVertex output;

  vitamips_ge_state_init(&state);
  /* w = z: the vertex at z = -2 lands at clip w = -2. */
  state.projection_matrix[11] = 1.0f;
  state.projection_matrix[15] = 0.0f;
  assert(vitamips_ge_project_to_screen(&state, &input, 1u, &output) < 0);
}

static void test_homogeneous_point_clip(void)
{
  VitaMipsGeState state;
  VitaMipsGeVertex input[3] = {
    {0xffffffffu, -0.5f, 0.0f, 0.0f, 0, 0, 0, 0, 1},
    {0xffffffffu, 0.0f, 0.0f, -2.0f, 0, 0, 0, 0, 1},
    {0xffffffffu, 0.5f, 0.0f, 2.0f, 0, 0, 0, 0, 1}
  };
  VitaMipsGeVertex output[3];
  uint32_t type;
  uint32_t count;
  vitamips_ge_state_init(&state);
  assert(vitamips_ge_clip_project_to_screen(
             &state, VITAMIPS_GE_PRIMITIVE_POINTS, input, 3u,
             output, 3u, &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_POINTS && count == 1u);
  assert(close_enough(output[0].x, 120.0f));
}

static void test_homogeneous_line_clip(void)
{
  VitaMipsGeState state;
  VitaMipsGeVertex input[2] = {
    {0xff000000u, -1.0f, 0.0f, -2.0f, 0, 0, 0, 0, 1},
    {0xffffffffu, 1.0f, 0.0f, 0.0f, 0, 0, 0, 0, 1}
  };
  VitaMipsGeVertex output[2];
  uint32_t type;
  uint32_t count;
  vitamips_ge_state_init(&state);
  assert(vitamips_ge_clip_project_to_screen(
             &state, VITAMIPS_GE_PRIMITIVE_LINES, input, 2u,
             output, 2u, &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_LINES && count == 2u);
  assert(close_enough(output[0].x, 240.0f));
  assert(close_enough(output[0].z, 0.0f));
  assert(close_enough(output[1].x, 480.0f));
  assert(output[0].color == 0xff808080u);
}

static void test_homogeneous_line_strip_split(void)
{
  VitaMipsGeState state;
  VitaMipsGeVertex input[3] = {
    {0xffffffffu, -1.0f, 0.0f, -2.0f, 0, 0, 0, 0, 1},
    {0xffffffffu, 0.0f, 0.0f, 0.0f, 0, 0, 0, 0, 1},
    {0xffffffffu, 1.0f, 0.0f, 2.0f, 0, 0, 0, 0, 1}
  };
  VitaMipsGeVertex output[4];
  uint32_t type;
  uint32_t count;
  vitamips_ge_state_init(&state);
  assert(vitamips_ge_clip_project_to_screen(
             &state, VITAMIPS_GE_PRIMITIVE_LINE_STRIP, input, 3u,
             output, 4u, &type, &count) == 0);
  assert(type == VITAMIPS_GE_PRIMITIVE_LINES && count == 4u);
  assert(close_enough(output[0].z, 0.0f));
  assert(close_enough(output[3].z, 65535.0f));
}

static void test_negative_w_point_is_culled(void)
{
  VitaMipsGeState state;
  VitaMipsGeVertex input = {
    0xffffffffu, 0.0f, 0.0f, -2.0f, 0, 0, 0, 0, 1
  };
  VitaMipsGeVertex output;
  uint32_t type;
  uint32_t count;
  vitamips_ge_state_init(&state);
  state.projection_matrix[11] = 1.0f;
  state.projection_matrix[15] = 0.0f;
  assert(vitamips_ge_clip_project_to_screen(
             &state, VITAMIPS_GE_PRIMITIVE_POINTS, &input, 1u,
             &output, 1u, &type, &count) == 0);
  assert(count == 0u);
}

static void test_fog_factor(void)
{
  assert(close_enough(vitamips_ge_fog_factor(-20.0f, 9.0f, 1.0f / 6.0f,
                                             0), 1.0f));
  assert(close_enough(vitamips_ge_fog_factor(-2.0f, 9.0f, 1.0f / 6.0f,
                                             1), 1.0f));
  assert(close_enough(vitamips_ge_fog_factor(-3.0f, 9.0f, 1.0f / 6.0f,
                                             1), 1.0f));
  assert(close_enough(vitamips_ge_fog_factor(-6.0f, 9.0f, 1.0f / 6.0f,
                                             1), 0.5f));
  assert(close_enough(vitamips_ge_fog_factor(-9.0f, 9.0f, 1.0f / 6.0f,
                                             1), 0.0f));
  assert(close_enough(vitamips_ge_fog_factor(-10.0f, 9.0f, 1.0f / 6.0f,
                                             1), 0.0f));
}

int main(void)
{
  test_default_viewport();
  test_affine_and_perspective_divide();
  test_zero_w_rejected();
  test_negative_w_rejected();
  test_homogeneous_point_clip();
  test_homogeneous_line_clip();
  test_homogeneous_line_strip_split();
  test_negative_w_point_is_culled();
  test_fog_factor();
  puts("ge transform tests: PASS");
  return 0;
}
