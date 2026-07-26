#include <vitamips/ge_transform.h>

#include <math.h>

static void expand_affine(float output[16], const float input[12])
{
  uint32_t column;
  for (column = 0u; column < 4u; column++) {
    output[column * 4u] = input[column * 3u];
    output[column * 4u + 1u] = input[column * 3u + 1u];
    output[column * 4u + 2u] = input[column * 3u + 2u];
    output[column * 4u + 3u] = column == 3u ? 1.0f : 0.0f;
  }
}

/* PSP matrices are column-major; this matches mul(rowVector, Cg uniform). */
static void multiply(float output[4], const float input[4],
                     const float matrix[16])
{
  uint32_t column;
  for (column = 0u; column < 4u; column++) {
    output[column] = input[0] * matrix[column] +
                     input[1] * matrix[4u + column] +
                     input[2] * matrix[8u + column] +
                     input[3] * matrix[12u + column];
  }
}

float vitamips_ge_fog_factor(float view_z, float fog_far, float fog_slope,
                             int enabled)
{
  float factor;
  if (!enabled)
    return 1.0f;
  factor = (fog_far + view_z) * fog_slope;
  if (factor < 0.0f)
    return 0.0f;
  if (factor > 1.0f)
    return 1.0f;
  return factor;
}

int vitamips_ge_project_to_screen(
    const VitaMipsGeState *state,
    const VitaMipsGeVertex *input, uint32_t count,
    VitaMipsGeVertex *output)
{
  float model[16];
  float view[16];
  uint32_t index;

  if (!state || !input || !output || count == 0u)
    return -1;
  expand_affine(model, state->model_matrix);
  expand_affine(view, state->view_matrix);
  for (index = 0u; index < count; index++) {
    float position[4] = {input[index].x, input[index].y,
                         input[index].z, 1.0f};
    float model_position[4];
    float view_position[4];
    float clip[4];
    float reciprocal_w;

    multiply(model_position, position, model);
    multiply(view_position, model_position, view);
    multiply(clip, view_position, state->projection_matrix);
    /* A vertex at or behind the eye (w <= 0) must never divide: the old
       absolute-value check let negative w through and projected mirrored
       geometry. Real GE per-primitive culling still needs a hardware
       probe; until then the draw fails loudly. */
    if (!isfinite(clip[0]) || !isfinite(clip[1]) ||
        !isfinite(clip[2]) || !isfinite(clip[3]) ||
        clip[3] < 1.0e-8f)
      return -1;
    reciprocal_w = 1.0f / clip[3];
    output[index] = input[index];
    output[index].x = state->raster.viewport_x_center -
        (float)state->raster.offset_x / 16.0f +
        state->raster.viewport_x_scale * clip[0] * reciprocal_w;
    output[index].y = state->raster.viewport_y_center -
        (float)state->raster.offset_y / 16.0f +
        state->raster.viewport_y_scale * clip[1] * reciprocal_w;
    output[index].z = state->raster.viewport_z_center +
        state->raster.viewport_z_scale * clip[2] * reciprocal_w;
    if (!isfinite(output[index].x) || !isfinite(output[index].y) ||
        !isfinite(output[index].z))
      return -1;
  }
  return 0;
}
