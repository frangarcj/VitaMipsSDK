#include <vitamips/ge_transform.h>
#include <vitamips/ge_primitive.h>

#include <math.h>
#include <string.h>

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
  INTERPOLATE(fog);
#undef INTERPOLATE
  output.vertex.specular = interpolate_color(first->vertex.specular,
                                             second->vertex.specular, t);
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
  output->w = input->clip[3];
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

static int screen_vertex_in_range(const VitaMipsGeState *state,
                                     const VitaMipsGeClipVertex *input)
{
  const VitaMipsGeRasterState *raster = &state->raster;
  float w = input->clip[3];
  float x;
  float y;
  float z;
  if (!(w >= 1.0e-8f))
    return 0;
  x = raster->viewport_x_center + raster->viewport_x_scale * input->clip[0] / w;
  y = raster->viewport_y_center + raster->viewport_y_scale * input->clip[1] / w;
  z = raster->viewport_z_center + raster->viewport_z_scale * input->clip[2] / w;
  /* With depth clamp, a vertex past the near plane is exempt from the range check. */
  if (raster->depth_clamp_enabled && input->clip[2] / w < -1.0f)
    return 1;
  if (!(x >= 0.0f && y >= 0.0f && y < 4096.0f && x < 4096.0f))
    return 0;
  return raster->depth_clamp_enabled || (z >= 0.0f && z < 65536.0f);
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
  /* The GE does not clip rectangles: one with a vertex behind the camera or outside
     the screen range is dropped whole. */
  if (primitive_type == VITAMIPS_GE_PRIMITIVE_SPRITES) {
    *output_type = VITAMIPS_GE_PRIMITIVE_SPRITES;
    for (index = 0u; index + 1u < input_count; index += 2u) {
      if (!screen_vertex_in_range(state, &transformed[index]) ||
          !screen_vertex_in_range(state, &transformed[index + 1u]))
        continue;
      if (output_capacity - emitted < 2u ||
          project_clip_vertex(state, &transformed[index], &output[emitted]) < 0 ||
          project_clip_vertex(state, &transformed[index + 1u],
                              &output[emitted + 1u]) < 0)
        return -1;
      emitted += 2u;
    }
    *output_count = emitted;
    return 0;
  }
  *output_type = VITAMIPS_GE_PRIMITIVE_LINES;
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

int vitamips_ge_keep_triangles_in_range(
    const VitaMipsGeState *state, uint32_t primitive_type,
    const VitaMipsGeVertex *input, uint32_t input_count,
    VitaMipsGeVertex *output, uint32_t output_capacity,
    uint32_t *output_count)
{
  uint8_t in_range[VITAMIPS_GE_MAX_PRIMITIVE_VERTICES];
  float model[16];
  float view[16];
  uint32_t triangles;
  uint32_t index;
  uint32_t emitted = 0u;
  if (!state || !input || !output || !output_count ||
      input_count > VITAMIPS_GE_MAX_PRIMITIVE_VERTICES)
    return -1;
  if (primitive_type != VITAMIPS_GE_PRIMITIVE_TRIANGLES &&
      primitive_type != VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP &&
      primitive_type != VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN)
    return -1;
  expand_affine(model, state->model_matrix);
  expand_affine(view, state->view_matrix);
  for (index = 0u; index < input_count; index++) {
    VitaMipsGeClipVertex clip;
    if (transform_clip_vertex(model, view, state->projection_matrix,
                              &input[index], &clip) < 0)
      return -1;
    in_range[index] = (uint8_t)screen_vertex_in_range(state, &clip);
  }
  triangles = primitive_type == VITAMIPS_GE_PRIMITIVE_TRIANGLES ? input_count / 3u :
              input_count >= 3u ? input_count - 2u : 0u;
  for (index = 0u; index < triangles; index++) {
    uint32_t a = primitive_type == VITAMIPS_GE_PRIMITIVE_TRIANGLES ? index * 3u :
                 primitive_type == VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN ? 0u : index;
    uint32_t b = primitive_type == VITAMIPS_GE_PRIMITIVE_TRIANGLES ? a + 1u : index + 1u;
    uint32_t c = b + 1u;
    /* Odd strip triangles run backwards; swapping keeps their facing. */
    if (primitive_type == VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP && (index & 1u)) {
      uint32_t swap = a;
      a = b;
      b = swap;
    }
    if (!in_range[a] || !in_range[b] || !in_range[c])
      continue;
    if (output_capacity - emitted < 3u)
      return -1;
    output[emitted++] = input[a];
    output[emitted++] = input[b];
    output[emitted++] = input[c];
  }
  *output_count = emitted;
  return 0;
}

int vitamips_ge_bounding_box_visible(const VitaMipsGeState *state,
                                     const VitaMipsGeVertex *vertices,
                                     uint32_t count)
{
  float model[16];
  float view[16];
  uint32_t outside = 0x3fu;
  uint32_t index;
  if (!state || !vertices || count == 0u)
    return 0;
  expand_affine(model, state->model_matrix);
  expand_affine(view, state->view_matrix);
  for (index = 0u; index < count; index++) {
    VitaMipsGeClipVertex clip;
    uint32_t mask = 0u;
    if (transform_clip_vertex(model, view, state->projection_matrix,
                              &vertices[index], &clip) < 0)
      return 1;
    if (clip.clip[0] > -clip.clip[3])
      mask |= 1u;
    if (clip.clip[0] < clip.clip[3])
      mask |= 2u;
    if (clip.clip[1] > -clip.clip[3])
      mask |= 4u;
    if (clip.clip[1] < clip.clip[3])
      mask |= 8u;
    if (clip.clip[2] > -clip.clip[3])
      mask |= 16u;
    if (clip.clip[2] < clip.clip[3])
      mask |= 32u;
    /* A plane stays in the mask only while every vertex is outside it. */
    outside &= ~mask;
  }
  return outside == 0u;
}

static float dot3(const float a[3], const float b[3])
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* The GE's lighting pow: exp2(e * log2(x)) with log2 and exp2 each a straight line
   between powers of two, which is what a float's bits read as an integer give. */
static float ge_pow(float x, float e)
{
  union { float f; int32_t i; } bits;
  double t;
  if (e <= 0.0f)
    return 1.0f;
  if (!(x > 0.0f))
    return 0.0f;
  bits.f = x;
  t = (double)e * (double)(bits.i - 1065353216) + 1065353216.0;
  if (t <= 0.0)
    return 0.0f;
  bits.i = t >= 2139095039.0 ? 2139095039 : (int32_t)t;
  return bits.f;
}

static float normalize3(float v[3])
{
  float length = sqrtf(dot3(v, v));
  if (length > 0.0f) {
    v[0] /= length;
    v[1] /= length;
    v[2] /= length;
  }
  return length;
}

static void unpack_color(uint32_t color, float out[3])
{
  out[0] = (float)(color & 0xffu) / 255.0f;
  out[1] = (float)((color >> 8) & 0xffu) / 255.0f;
  out[2] = (float)((color >> 16) & 0xffu) / 255.0f;
}

static uint32_t pack_color(const float rgb[3], uint32_t alpha)
{
  uint32_t color = alpha << 24;
  uint32_t channel;
  for (channel = 0u; channel < 3u; channel++) {
    float value = rgb[channel];
    value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
    color |= (uint32_t)(value * 255.0f + 0.5f) << (channel * 8u);
  }
  return color;
}

static void transform_affine(const float m[12], const float in[3], float w,
                             float out[3])
{
  uint32_t axis;
  for (axis = 0u; axis < 3u; axis++)
    out[axis] = in[0] * m[axis] + in[1] * m[3u + axis] + in[2] * m[6u + axis] +
                w * m[9u + axis];
}

/* The same world-space lighting as the 3D vertex shader. */
/* The viewer is at infinity along view space +z: in world space, where lighting
   happens, that is the view matrix's third column. */
static void viewer_direction(const VitaMipsGeState *state, float viewer[3])
{
  viewer[0] = state->view_matrix[2];
  viewer[1] = state->view_matrix[5];
  viewer[2] = state->view_matrix[8];
  if (normalize3(viewer) <= 0.0f) {
    viewer[0] = viewer[1] = 0.0f;
    viewer[2] = 1.0f;
  }
}

static void light_vertex(const VitaMipsGeState *state, const float world[3],
                         const float normal[3], VitaMipsGeVertex *vertex)
{
  const VitaMipsGeLightingState *lighting = &state->lighting;
  float vertex_color[3];
  float material_ambient[3];
  float material_diffuse[3];
  float material_specular[3];
  float base[3];
  float specular[3] = {0.0f, 0.0f, 0.0f};
  float vertex_alpha = (float)(vertex->color >> 24) / 255.0f;
  /* A zero normal stays zero, and gets no diffuse or specular from any light. */
  int has_normal = dot3(normal, normal) > 0.0f;
  float viewer[3];
  float alpha;
  uint32_t index;
  uint32_t axis;
  viewer_direction(state, viewer);
  unpack_color(vertex->color, vertex_color);
  unpack_color(lighting->material_ambient, material_ambient);
  unpack_color(lighting->material_diffuse, material_diffuse);
  unpack_color(lighting->material_specular, material_specular);
  for (axis = 0u; axis < 3u; axis++) {
    if (lighting->color_material & 1u)
      material_ambient[axis] = vertex_color[axis];
    if (lighting->color_material & 2u)
      material_diffuse[axis] = vertex_color[axis];
    if (lighting->color_material & 4u)
      material_specular[axis] = vertex_color[axis];
  }
  unpack_color(lighting->material_emissive, base);
  {
    float ambient[3];
    unpack_color(lighting->ambient_color, ambient);
    for (axis = 0u; axis < 3u; axis++)
      base[axis] += ambient[axis] * material_ambient[axis];
  }
  for (index = 0u; index < 4u; index++) {
    const VitaMipsGeLightState *light = &lighting->light[index];
    float direction[3];
    float factor = 1.0f;
    float dot;
    float colors[3][3];
    if (!light->enabled)
      continue;
    memcpy(direction, light->position, sizeof(direction));
    if (light->type != 0u) {
      float distance;
      float denominator;
      for (axis = 0u; axis < 3u; axis++)
        direction[axis] -= world[axis];
      distance = sqrtf(dot3(direction, direction));
      denominator = light->attenuation[0] + light->attenuation[1] * distance +
          light->attenuation[2] * distance * distance;
      factor = denominator > 0.0f ? 1.0f / denominator : 0.0f;
      factor = factor > 1.0f ? 1.0f : factor;
    }
    normalize3(direction);
    if (light->type >= 2u) {
      float spot[3];
      float angle;
      memcpy(spot, light->spot_direction, sizeof(spot));
      normalize3(spot);
      angle = dot3(direction, spot);
      factor *= angle >= light->spot_cutoff ?
          ge_pow(angle, light->spot_exponent) : 0.0f;
    }
    unpack_color(light->ambient_color, colors[0]);
    unpack_color(light->diffuse_color, colors[1]);
    unpack_color(light->specular_color, colors[2]);
    dot = dot3(normal, direction);
    {
      float diffuse = dot > 0.0f ? dot : 0.0f;
      float power = lighting->material_specular_power;
      if (light->kind >= 2u)
        diffuse = ge_pow(dot, power);
      if (!has_normal)
        diffuse = 0.0f;
      for (axis = 0u; axis < 3u; axis++)
        base[axis] += factor * (colors[0][axis] * material_ambient[axis] +
                                diffuse * colors[1][axis] *
                                    material_diffuse[axis]);
      if (light->kind == 1u && dot >= 0.0f && has_normal) {
        float half[3] = {direction[0] + viewer[0], direction[1] + viewer[1],
                         direction[2] + viewer[2]};
        float shine;
        normalize3(half);
        shine = ge_pow(dot3(normal, half), power);
        for (axis = 0u; axis < 3u; axis++)
          specular[axis] += factor * shine * colors[2][axis] *
              material_specular[axis];
      }
    }
  }
  alpha = (float)lighting->ambient_alpha / 255.0f *
      ((lighting->color_material & 1u) ? vertex_alpha :
                                         (float)lighting->material_alpha / 255.0f);
  if (lighting->mode) {
    vertex->specular = pack_color(specular, 0u);
  } else {
    for (axis = 0u; axis < 3u; axis++)
      base[axis] += specular[axis];
  }
  vertex->color = pack_color(base, (uint32_t)(alpha * 255.0f + 0.5f));
}

static void texture_coordinates(const VitaMipsGeState *state, const float world[3],
                                const float normal[3], const float position[3],
                                const float model_normal[3],
                                VitaMipsGeVertex *vertex)
{
  const VitaMipsGeTextureState *texture = &state->texture;
  float u = vertex->u;
  float v = vertex->v;
  if (texture->map_mode == 0u) {
    u = u * texture->scale_u + texture->offset_u;
    v = v * texture->scale_v + texture->offset_v;
  } else if (texture->map_mode == 1u) {
    float source[3] = {u, v, 0.0f};
    float w = 1.0f;
    float out[3];
    if (texture->projection_mode == 0u) {
      memcpy(source, position, sizeof(source));
    } else if (texture->projection_mode >= 2u) {
      memcpy(source, model_normal, sizeof(source));
      if (texture->projection_mode == 2u)
        normalize3(source);
    }
    transform_affine(state->texture_matrix, source, w, out);
    /* The GE does not divide by q <= 0: it samples the last texel. */
    u = out[2] > 0.0f ? out[0] * texture->scale_u / out[2] : 0.99998474f;
    v = out[2] > 0.0f ? out[1] * texture->scale_v / out[2] : 0.99998474f;
  } else {
    uint32_t axis;
    float coordinates[2];
    uint32_t pick;
    for (pick = 0u; pick < 2u; pick++) {
      const VitaMipsGeLightState *light = &state->lighting.light[
          pick == 0u ? texture->shade_u_light : texture->shade_v_light];
      float direction[3];
      memcpy(direction, light->position, sizeof(direction));
      if (light->type != 0u)
        for (axis = 0u; axis < 3u; axis++)
          direction[axis] -= world[axis];
      normalize3(direction);
      /* A light that does specular maps with its half vector. */
      if (light->kind == 1u) {
        float viewer[3];
        viewer_direction(state, viewer);
        for (axis = 0u; axis < 3u; axis++)
          direction[axis] += viewer[axis];
        normalize3(direction);
      }
      coordinates[pick] = (dot3(direction, normal) + 1.0f) * 0.5f;
    }
    u = coordinates[0];
    v = coordinates[1];
  }
  vertex->u = u * (float)texture->width[0];
  vertex->v = v * (float)texture->height[0];
}

void vitamips_ge_light_vertex_color(const VitaMipsGeState *state,
                                    VitaMipsGeVertex *vertex)
{
  float position[3] = {vertex->x, vertex->y, vertex->z};
  float model_normal[3] = {vertex->nx, vertex->ny, vertex->nz};
  float world[3];
  float normal[3];
  uint32_t color;
  uint32_t shift;
  transform_affine(state->model_matrix, position, 1.0f, world);
  transform_affine(state->model_matrix, model_normal, 0.0f, normal);
  normalize3(normal);
  light_vertex(state, world, normal, vertex);
  /* A texture modulates the colour only; the textured shaders add this after. */
  if (state->raster.texture_enabled)
    return;
  color = vertex->color & 0xff000000u;
  for (shift = 0u; shift < 24u; shift += 8u) {
    uint32_t sum = ((vertex->color >> shift) & 0xffu) +
        ((vertex->specular >> shift) & 0xffu);
    color |= (sum > 255u ? 255u : sum) << shift;
  }
  vertex->color = color;
  vertex->specular = 0u;
}

void vitamips_ge_shade_screen_vertex(const VitaMipsGeState *state,
                                     VitaMipsGeVertex *vertex)
{
  float position[3] = {vertex->x, vertex->y, vertex->z};
  float model_normal[3] = {vertex->nx, vertex->ny, vertex->nz};
  float world[3];
  float normal[3];
  float eye[3];
  transform_affine(state->model_matrix, position, 1.0f, world);
  transform_affine(state->model_matrix, model_normal, 0.0f, normal);
  normalize3(normal);
  transform_affine(state->view_matrix, world, 1.0f, eye);
  if (state->raster.texture_enabled)
    texture_coordinates(state, world, normal, position, model_normal, vertex);
  if (state->raster.lighting_enabled)
    light_vertex(state, world, normal, vertex);
  vertex->fog = vitamips_ge_fog_factor(eye[2], state->raster.fog_far,
                                       state->raster.fog_slope,
                                       state->raster.fog_enabled);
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
