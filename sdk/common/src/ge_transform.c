#include <vitamips/ge_transform.h>
#include <vitamips/ge_primitive.h>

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

typedef struct VitaMipsGeClipVertex {
  VitaMipsGeVertex vertex;
  float clip[4];
} VitaMipsGeClipVertex;

static int transform_clip_vertex(const float model[16], const float view[16],
                                 const float projection[16],
                                 const VitaMipsGeVertex *input,
                                 VitaMipsGeClipVertex *output)
{
  float position[4] = {input->x, input->y, input->z, 1.0f};
  float model_position[4];
  float view_position[4];
  uint32_t component;
  multiply(model_position, position, model);
  multiply(view_position, model_position, view);
  multiply(output->clip, view_position, projection);
  for (component = 0u; component < 4u; component++)
    if (!isfinite(output->clip[component]))
      return -1;
  output->vertex = *input;
  return 0;
}

static float clip_plane_value(const VitaMipsGeClipVertex *vertex,
                              uint32_t plane)
{
  if (plane == 0u)
    return vertex->clip[3] - 1.0e-8f;
  if (plane == 1u)
    return vertex->clip[2] + vertex->clip[3];
  return vertex->clip[3] - vertex->clip[2];
}

static uint32_t interpolate_color(uint32_t first, uint32_t second, float t)
{
  uint32_t result = 0u;
  uint32_t shift;
  for (shift = 0u; shift < 32u; shift += 8u) {
    float a = (float)((first >> shift) & 0xffu);
    float b = (float)((second >> shift) & 0xffu);
    uint32_t value = (uint32_t)(a + (b - a) * t + 0.5f);
    if (value > 255u)
      value = 255u;
    result |= value << shift;
  }
  return result;
}

static VitaMipsGeClipVertex interpolate_clip_vertex(
    const VitaMipsGeClipVertex *first,
    const VitaMipsGeClipVertex *second, float t)
{
  VitaMipsGeClipVertex output;
  uint32_t component;
  output.vertex.color = interpolate_color(first->vertex.color,
                                          second->vertex.color, t);
#define INTERPOLATE(field) \
  output.vertex.field = first->vertex.field + \
      (second->vertex.field - first->vertex.field) * t
  INTERPOLATE(x);
  INTERPOLATE(y);
  INTERPOLATE(z);
  INTERPOLATE(u);
  INTERPOLATE(v);
  INTERPOLATE(nx);
  INTERPOLATE(ny);
  INTERPOLATE(nz);
#undef INTERPOLATE
  for (component = 0u; component < 4u; component++)
    output.clip[component] = first->clip[component] +
        (second->clip[component] - first->clip[component]) * t;
  return output;
}

static int clip_point_visible(const VitaMipsGeClipVertex *vertex)
{
  uint32_t plane;
  for (plane = 0u; plane < 3u; plane++)
    if (clip_plane_value(vertex, plane) < 0.0f)
      return 0;
  return 1;
}

static int clip_segment(const VitaMipsGeClipVertex *first,
                        const VitaMipsGeClipVertex *second,
                        VitaMipsGeClipVertex *output_first,
                        VitaMipsGeClipVertex *output_second)
{
  float enter = 0.0f;
  float leave = 1.0f;
  uint32_t plane;
  for (plane = 0u; plane < 3u; plane++) {
    float first_value = clip_plane_value(first, plane);
    float second_value = clip_plane_value(second, plane);
    if (first_value < 0.0f && second_value < 0.0f)
      return 0;
    if ((first_value < 0.0f) != (second_value < 0.0f)) {
      float crossing = first_value / (first_value - second_value);
      if (first_value < 0.0f) {
        if (crossing > enter)
          enter = crossing;
      } else if (crossing < leave)
        leave = crossing;
    }
  }
  if (enter > leave)
    return 0;
  *output_first = interpolate_clip_vertex(first, second, enter);
  *output_second = interpolate_clip_vertex(first, second, leave);
  return 1;
}

static int project_clip_vertex(const VitaMipsGeState *state,
                               const VitaMipsGeClipVertex *input,
                               VitaMipsGeVertex *output)
{
  float reciprocal_w;
  if (input->clip[3] < 1.0e-8f)
    return -1;
  reciprocal_w = 1.0f / input->clip[3];
  *output = input->vertex;
  output->x = state->raster.viewport_x_center -
      (float)state->raster.offset_x / 16.0f +
      state->raster.viewport_x_scale * input->clip[0] * reciprocal_w;
  output->y = state->raster.viewport_y_center -
      (float)state->raster.offset_y / 16.0f +
      state->raster.viewport_y_scale * input->clip[1] * reciprocal_w;
  output->z = state->raster.viewport_z_center +
      state->raster.viewport_z_scale * input->clip[2] * reciprocal_w;
  return isfinite(output->x) && isfinite(output->y) && isfinite(output->z) ?
      0 : -1;
}

int vitamips_ge_clip_project_to_screen(
    const VitaMipsGeState *state, uint32_t primitive_type,
    const VitaMipsGeVertex *input, uint32_t input_count,
    VitaMipsGeVertex *output, uint32_t output_capacity,
    uint32_t *output_type, uint32_t *output_count)
{
  VitaMipsGeClipVertex transformed[VITAMIPS_GE_MAX_PRIMITIVE_VERTICES];
  float model[16];
  float view[16];
  uint32_t index;
  uint32_t emitted = 0u;
  uint32_t step;
  if (!state || !input || !output || !output_type || !output_count ||
      input_count == 0u ||
      input_count > VITAMIPS_GE_MAX_PRIMITIVE_VERTICES)
    return -1;
  if (primitive_type != VITAMIPS_GE_PRIMITIVE_POINTS &&
      primitive_type != VITAMIPS_GE_PRIMITIVE_LINES &&
      primitive_type != VITAMIPS_GE_PRIMITIVE_LINE_STRIP &&
      primitive_type != VITAMIPS_GE_PRIMITIVE_SPRITES)
    return -1;
  expand_affine(model, state->model_matrix);
  expand_affine(view, state->view_matrix);
  for (index = 0u; index < input_count; index++)
    if (transform_clip_vertex(model, view, state->projection_matrix,
                              &input[index], &transformed[index]) < 0)
      return -1;
  if (primitive_type == VITAMIPS_GE_PRIMITIVE_POINTS) {
    *output_type = VITAMIPS_GE_PRIMITIVE_POINTS;
    for (index = 0u; index < input_count; index++) {
      if (!clip_point_visible(&transformed[index]))
        continue;
      if (emitted == output_capacity ||
          project_clip_vertex(state, &transformed[index],
                              &output[emitted++]) < 0)
        return -1;
    }
    *output_count = emitted;
    return 0;
  }
  *output_type = primitive_type == VITAMIPS_GE_PRIMITIVE_SPRITES ?
      VITAMIPS_GE_PRIMITIVE_SPRITES : VITAMIPS_GE_PRIMITIVE_LINES;
  step = primitive_type == VITAMIPS_GE_PRIMITIVE_LINE_STRIP ? 1u : 2u;
  for (index = 0u; index + 1u < input_count; index += step) {
    VitaMipsGeClipVertex clipped_first;
    VitaMipsGeClipVertex clipped_second;
    if (!clip_segment(&transformed[index], &transformed[index + 1u],
                      &clipped_first, &clipped_second))
      continue;
    if (output_capacity - emitted < 2u ||
        project_clip_vertex(state, &clipped_first, &output[emitted]) < 0 ||
        project_clip_vertex(state, &clipped_second,
                            &output[emitted + 1u]) < 0)
      return -1;
    emitted += 2u;
  }
  *output_count = emitted;
  return 0;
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
