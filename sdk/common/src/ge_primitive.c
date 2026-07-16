#include <vitamips/ge_primitive.h>

#include <math.h>
#include <string.h>

static int copy_vertices(const VitaMipsGeVertexBasic2D *input,
                         uint32_t count,
                         VitaMipsGeVertexBasic2D *output,
                         uint32_t output_capacity,
                         uint32_t primitive_type,
                         uint32_t *output_type,
                         uint32_t *output_count)
{
  if (count > output_capacity)
    return -1;
  memmove(output, input, count * sizeof(*output));
  *output_type = primitive_type;
  *output_count = count;
  return 0;
}

static void emit_point(const VitaMipsGeVertexBasic2D *input,
                       VitaMipsGeVertexBasic2D *output)
{
  VitaMipsGeVertexBasic2D bottom_right = *input;
  VitaMipsGeVertexBasic2D top_right = *input;
  VitaMipsGeVertexBasic2D bottom_left = *input;

  bottom_right.x += 1.0f;
  bottom_right.y += 1.0f;
  top_right.x += 1.0f;
  bottom_left.y += 1.0f;
  output[0] = bottom_right;
  output[1] = top_right;
  output[2] = *input;
  output[3] = bottom_left;
  output[4] = bottom_right;
  output[5] = *input;
}

static void emit_line(const VitaMipsGeVertexBasic2D *first,
                      const VitaMipsGeVertexBasic2D *second,
                      VitaMipsGeVertexBasic2D *output)
{
  const VitaMipsGeVertexBasic2D *top;
  const VitaMipsGeVertexBasic2D *bottom;
  const VitaMipsGeVertexBasic2D *top_left;
  const VitaMipsGeVertexBasic2D *bottom_left;
  VitaMipsGeVertexBasic2D offset_top;
  VitaMipsGeVertexBasic2D offset_bottom;
  float horizontal;
  float vertical;
  float length;
  float x_offset;
  float y_offset;

  top = first->y <= second->y ? first : second;
  bottom = first->y <= second->y ? second : first;
  top_left = top->y != bottom->y || top->x > bottom->x ? top : bottom;
  bottom_left = top_left == top ? bottom : top;
  horizontal = top_left->x - bottom_left->x;
  vertical = top_left->y - bottom_left->y;
  length = sqrtf(horizontal * horizontal + vertical * vertical);
  if (length == 0.0f) {
    emit_point(first, output);
    return;
  }
  x_offset = -vertical / length;
  y_offset = horizontal / length;
  offset_bottom = *bottom_left;
  offset_bottom.x += x_offset;
  offset_bottom.y += y_offset;
  offset_top = *top_left;
  offset_top.x += x_offset;
  offset_top.y += y_offset;
  output[0] = offset_bottom;
  output[1] = offset_top;
  output[2] = *top_left;
  output[3] = *bottom_left;
  output[4] = offset_bottom;
  output[5] = *top_left;
}

int vitamips_ge_primitive_lower(
    uint32_t primitive_type, int transformed_2d,
    const VitaMipsGeVertexBasic2D *input, uint32_t input_count,
    VitaMipsGeVertexBasic2D *output, uint32_t output_capacity,
    uint32_t *output_type, uint32_t *output_count)
{
  uint32_t complete_count;
  uint32_t index;

  if (!input || !output || !output_type || !output_count ||
      input_count == 0u ||
      input_count > VITAMIPS_GE_MAX_PRIMITIVE_VERTICES)
    return -1;
  *output_count = 0u;

  switch (primitive_type) {
  case VITAMIPS_GE_PRIMITIVE_POINTS:
    if (!transformed_2d || input_count > output_capacity / 6u)
      return -1;
    for (index = 0u; index < input_count; index++)
      emit_point(&input[index], &output[index * 6u]);
    *output_type = VITAMIPS_GE_PRIMITIVE_TRIANGLES;
    *output_count = input_count * 6u;
    return 0;
  case VITAMIPS_GE_PRIMITIVE_LINES:
    if (!transformed_2d)
      return -1;
    complete_count = input_count & ~1u;
    if (complete_count == 0u || complete_count / 2u > output_capacity / 6u)
      return -1;
    for (index = 0u; index < complete_count; index += 2u)
      emit_line(&input[index], &input[index + 1u], &output[index * 3u]);
    *output_type = VITAMIPS_GE_PRIMITIVE_TRIANGLES;
    *output_count = complete_count * 3u;
    return 0;
  case VITAMIPS_GE_PRIMITIVE_LINE_STRIP:
    if (!transformed_2d || input_count < 2u ||
        input_count - 1u > output_capacity / 6u)
      return -1;
    for (index = 0u; index + 1u < input_count; index++)
      emit_line(&input[index], &input[index + 1u], &output[index * 6u]);
    *output_type = VITAMIPS_GE_PRIMITIVE_TRIANGLES;
    *output_count = (input_count - 1u) * 6u;
    return 0;
  case VITAMIPS_GE_PRIMITIVE_TRIANGLES:
    complete_count = input_count - input_count % 3u;
    if (complete_count == 0u)
      return -1;
    return copy_vertices(input, complete_count, output, output_capacity,
                         VITAMIPS_GE_PRIMITIVE_TRIANGLES,
                         output_type, output_count);
  case VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP:
  case VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN:
    if (input_count < 3u)
      return -1;
    return copy_vertices(input, input_count, output, output_capacity,
                         primitive_type, output_type, output_count);
  case VITAMIPS_GE_PRIMITIVE_SPRITES:
    if (!transformed_2d)
      return -1;
    complete_count = input_count & ~1u;
    if (complete_count == 0u ||
        complete_count / 2u > output_capacity / 6u)
      return -1;
    for (index = 0u; index < complete_count; index += 2u) {
      const VitaMipsGeVertexBasic2D *top_left = &input[index];
      VitaMipsGeVertexBasic2D bottom_right = input[index + 1u];
      VitaMipsGeVertexBasic2D bottom_left;
      VitaMipsGeVertexBasic2D top_right;
      uint32_t destination = index * 3u;

      if (bottom_right.z < 0.0f)
        bottom_right.z = 0.0f;
      else if (bottom_right.z > 65535.0f)
        bottom_right.z = 65535.0f;
      bottom_left = bottom_right;
      top_right = bottom_right;
      top_right.y = top_left->y;
      bottom_left.x = top_left->x;
      output[destination] = bottom_right;
      output[destination + 1u] = top_right;
      output[destination + 2u] = (VitaMipsGeVertexBasic2D){
          bottom_right.color, top_left->x, top_left->y, bottom_right.z};
      output[destination + 3u] = bottom_left;
      output[destination + 4u] = bottom_right;
      output[destination + 5u] = output[destination + 2u];
    }
    *output_type = VITAMIPS_GE_PRIMITIVE_TRIANGLES;
    *output_count = complete_count * 3u;
    return 0;
  default:
    return -1;
  }
}
