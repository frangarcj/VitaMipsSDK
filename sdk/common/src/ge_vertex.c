#include <vitamips/ge_vertex.h>

#include <string.h>

static uint32_t align_up(uint32_t value, uint32_t alignment)
{
  return (value + alignment - 1u) & ~(alignment - 1u);
}

int vitamips_ge_vertex_layout(uint32_t vertex_type,
                              VitaMipsGeVertexLayout *layout)
{
  const uint32_t known = VITAMIPS_GE_VTYPE_WEIGHT_MASK |
      VITAMIPS_GE_VTYPE_WEIGHTS_MASK | VITAMIPS_GE_VTYPE_MORPH_MASK |
      VITAMIPS_GE_VTYPE_TEXTURE_MASK |
      VITAMIPS_GE_VTYPE_NORMAL_MASK | VITAMIPS_GE_VTYPE_COLOR_MASK |
      VITAMIPS_GE_VTYPE_VERTEX_MASK | VITAMIPS_GE_VTYPE_INDEX_MASK |
      VITAMIPS_GE_VTYPE_TRANSFORM_2D;
  uint32_t weight = (vertex_type & VITAMIPS_GE_VTYPE_WEIGHT_MASK) >> 9;
  uint32_t texture = vertex_type & VITAMIPS_GE_VTYPE_TEXTURE_MASK;
  uint32_t color = vertex_type & VITAMIPS_GE_VTYPE_COLOR_MASK;
  uint32_t normal = vertex_type & VITAMIPS_GE_VTYPE_NORMAL_MASK;
  uint32_t position = vertex_type & VITAMIPS_GE_VTYPE_VERTEX_MASK;
  uint32_t offset = 0;
  uint32_t biggest;

  if (!layout || (vertex_type & ~known) != 0u ||
      (color != 0u && (color < VITAMIPS_GE_VTYPE_COLOR_5650 ||
                       color > VITAMIPS_GE_VTYPE_COLOR_8888)) ||
      position < VITAMIPS_GE_VTYPE_VERTEX_S8 ||
      position > VITAMIPS_GE_VTYPE_VERTEX_F32)
    return -1;
  memset(layout, 0, sizeof(*layout));
  layout->vertex_type = vertex_type;
  layout->weight_size = weight == 1u ? 1u : weight == 2u ? 2u :
                        weight == 3u ? 4u : 0u;
  layout->weight_count = (uint8_t)
      (((vertex_type & VITAMIPS_GE_VTYPE_WEIGHTS_MASK) >> 14) + 1u);
  layout->morph_count = (uint8_t)
      (((vertex_type & VITAMIPS_GE_VTYPE_MORPH_MASK) >> 18) + 1u);
  layout->texture_size = texture == 1u ? 1u : texture == 2u ? 2u :
                         texture == 3u ? 4u : 0u;
  layout->color_size = color == 0u ? 0u :
                       color == VITAMIPS_GE_VTYPE_COLOR_8888 ? 4u : 2u;
  layout->normal_size = normal == (1u << 5) ? 1u :
                        normal == (2u << 5) ? 2u :
                        normal == (3u << 5) ? 4u : 0u;
  layout->position_size = position == VITAMIPS_GE_VTYPE_VERTEX_S8 ? 1u :
                          position == VITAMIPS_GE_VTYPE_VERTEX_S16 ? 2u : 4u;
  layout->transformed_2d =
      (vertex_type & VITAMIPS_GE_VTYPE_TRANSFORM_2D) != 0u;
  if (layout->weight_size != 0u)
    offset = (uint32_t)layout->weight_size * layout->weight_count;
  biggest = layout->position_size;
  if (layout->weight_size > biggest)
    biggest = layout->weight_size;
  if (layout->texture_size > biggest)
    biggest = layout->texture_size;
  if (layout->color_size > biggest)
    biggest = layout->color_size;
  if (layout->normal_size > biggest)
    biggest = layout->normal_size;
  if (layout->texture_size != 0u) {
    offset = align_up(offset, layout->texture_size);
    layout->texture_offset = (uint16_t)offset;
    offset += 2u * layout->texture_size;
  }
  if (layout->color_size != 0u) {
    offset = align_up(offset, layout->color_size);
    layout->color_offset = (uint16_t)offset;
    offset += layout->color_size;
  }
  if (layout->normal_size != 0u) {
    offset = align_up(offset, layout->normal_size);
    layout->normal_offset = (uint16_t)offset;
    offset += 3u * layout->normal_size;
  }
  offset = align_up(offset, layout->position_size);
  layout->position_offset = (uint16_t)offset;
  offset += 3u * layout->position_size;
  layout->frame_stride = (uint16_t)align_up(offset, biggest);
  layout->stride = (uint16_t)(layout->frame_stride * layout->morph_count);
  return 0;
}

static uint8_t expand4(uint32_t value) { return (uint8_t)(value * 17u); }
static uint8_t expand5(uint32_t value)
{
  return (uint8_t)((value << 3) | (value >> 2));
}
static uint8_t expand6(uint32_t value)
{
  return (uint8_t)((value << 2) | (value >> 4));
}

static uint32_t decode_color(uint32_t format, const uint8_t *source)
{
  uint32_t r;
  uint32_t g;
  uint32_t b;
  uint32_t a;
  uint16_t packed16;
  uint32_t packed32;

  if (format == VITAMIPS_GE_VTYPE_COLOR_8888) {
    memcpy(&packed32, source, sizeof(packed32));
    return packed32;
  }
  memcpy(&packed16, source, sizeof(packed16));
  if (format == VITAMIPS_GE_VTYPE_COLOR_5650) {
    r = expand5(packed16 & 0x1fu);
    g = expand6((packed16 >> 5) & 0x3fu);
    b = expand5((packed16 >> 11) & 0x1fu);
    a = 0xffu;
  } else if (format == VITAMIPS_GE_VTYPE_COLOR_5551) {
    r = expand5(packed16 & 0x1fu);
    g = expand5((packed16 >> 5) & 0x1fu);
    b = expand5((packed16 >> 10) & 0x1fu);
    a = (packed16 & 0x8000u) != 0u ? 0xffu : 0u;
  } else {
    r = expand4(packed16 & 0x0fu);
    g = expand4((packed16 >> 4) & 0x0fu);
    b = expand4((packed16 >> 8) & 0x0fu);
    a = expand4((packed16 >> 12) & 0x0fu);
  }
  return r | (g << 8) | (b << 16) | (a << 24);
}

static float decode_s8(int8_t value, int transformed_2d)
{
  return transformed_2d ? (float)value : (float)value / 128.0f;
}

static float decode_s16(int16_t value, int transformed_2d)
{
  return transformed_2d ? (float)value : (float)value / 32768.0f;
}

int vitamips_ge_vertex_decode(const VitaMipsGeVertexLayout *layout,
                              const void *source,
                              VitaMipsGeVertex *vertex)
{
  const uint8_t *bytes = source;
  const uint8_t *normal;
  const uint8_t *position;
  const uint8_t *texture;
  uint32_t format;
  uint32_t component;

  if (!layout || !source || !vertex || layout->stride == 0u)
    return -1;
  format = layout->vertex_type & VITAMIPS_GE_VTYPE_VERTEX_MASK;
  position = bytes + layout->position_offset;
  normal = bytes + layout->normal_offset;
  texture = bytes + layout->texture_offset;
  vertex->u = 0.0f;
  vertex->v = 0.0f;
  vertex->nx = 0.0f;
  vertex->ny = 0.0f;
  vertex->nz = 1.0f;
  vertex->fog = 1.0f;
  vertex->w = 1.0f;
  vertex->specular = 0u;
  if (layout->texture_size != 0u) {
    for (component = 0; component < 2u; component++) {
      float value;
      if (layout->texture_size == 1u) {
        uint8_t packed;
        memcpy(&packed, texture + component, sizeof(packed));
        value = layout->transformed_2d ? (float)packed :
                                         (float)packed / 128.0f;
      } else if (layout->texture_size == 2u) {
        uint16_t packed;
        memcpy(&packed, texture + component * 2u, sizeof(packed));
        value = layout->transformed_2d ? (float)packed :
                                         (float)packed / 32768.0f;
      } else {
        memcpy(&value, texture + component * 4u, sizeof(value));
      }
      (&vertex->u)[component] = value;
    }
  }
  vertex->color = layout->color_size == 0u ? 0xffffffffu : decode_color(
      layout->vertex_type & VITAMIPS_GE_VTYPE_COLOR_MASK,
      bytes + layout->color_offset);
  if (layout->normal_size != 0u) {
    for (component = 0; component < 3u; component++) {
      float value;
      if (layout->normal_size == 1u) {
        int8_t packed;
        memcpy(&packed, normal + component, sizeof(packed));
        value = decode_s8(packed, 0);
      } else if (layout->normal_size == 2u) {
        int16_t packed;
        memcpy(&packed, normal + component * 2u, sizeof(packed));
        value = decode_s16(packed, 0);
      } else {
        memcpy(&value, normal + component * 4u, sizeof(value));
      }
      (&vertex->nx)[component] = value;
    }
  }
  for (component = 0; component < 3u; component++) {
    float value;
    if (format == VITAMIPS_GE_VTYPE_VERTEX_S8) {
      int8_t packed;
      memcpy(&packed, position + component, sizeof(packed));
      /* Through-mode depth is unsigned. */
      value = layout->transformed_2d && component == 2u ?
          (float)(uint8_t)packed : decode_s8(packed, layout->transformed_2d);
    } else if (format == VITAMIPS_GE_VTYPE_VERTEX_S16) {
      int16_t packed;
      memcpy(&packed, position + component * 2u, sizeof(packed));
      value = layout->transformed_2d && component == 2u ?
          (float)(uint16_t)packed :
          decode_s16(packed, layout->transformed_2d);
    } else {
      memcpy(&value, position + component * 4u, sizeof(value));
    }
    (&vertex->x)[component] = value;
  }
  return 0;
}

static float decode_weight(const VitaMipsGeVertexLayout *layout,
                           const uint8_t *weights, uint32_t index)
{
  if (layout->weight_size == 1u)
    return (float)weights[index] / 128.0f;
  if (layout->weight_size == 2u) {
    uint16_t packed;
    memcpy(&packed, weights + index * 2u, sizeof(packed));
    return (float)packed / 32768.0f;
  }
  {
    float value;
    memcpy(&value, weights + index * 4u, sizeof(value));
    return value;
  }
}

/* Blend one float channel set and each colour channel over the morph frames. */
static int decode_morph(const VitaMipsGeVertexLayout *layout,
                        const VitaMipsGeState *state, const uint8_t *bytes,
                        VitaMipsGeVertex *vertex)
{
  float channels[8] = {0.0f};
  float color[4] = {0.0f};
  uint32_t frame;
  uint32_t index;
  vertex->fog = 1.0f;
  vertex->w = 1.0f;
  vertex->specular = 0u;
  for (frame = 0u; frame < layout->morph_count; frame++) {
    VitaMipsGeVertex one;
    float weight = state->morph_weight[frame];
    if (vitamips_ge_vertex_decode(layout, bytes + frame * layout->frame_stride,
                                  &one) < 0)
      return -1;
    for (index = 0u; index < 8u; index++)
      channels[index] += (&one.x)[index] * weight;
    for (index = 0u; index < 4u; index++)
      color[index] += (float)((one.color >> (index * 8u)) & 0xffu) * weight;
  }
  vertex->color = 0u;
  for (index = 0u; index < 4u; index++) {
    float value = color[index];
    uint32_t channel = value <= 0.0f ? 0u : value >= 255.0f ? 255u :
                                                              (uint32_t)value;
    vertex->color |= channel << (index * 8u);
  }
  for (index = 0u; index < 8u; index++)
    (&vertex->x)[index] = channels[index];
  return 0;
}

int vitamips_ge_vertex_decode_state(const VitaMipsGeVertexLayout *layout,
                                    const VitaMipsGeState *state,
                                    const void *source,
                                    VitaMipsGeVertex *vertex)
{
  const uint8_t *bytes = source;
  int result;
  if (!layout || !state || !source || !vertex)
    return -1;
  result = layout->morph_count > 1u && !layout->transformed_2d ?
      decode_morph(layout, state, bytes, vertex) :
      vitamips_ge_vertex_decode(layout, source, vertex);
  if (result < 0)
    return result;
  /* A vertex without colour takes the one sceGuColor sets. */
  if (layout->color_size == 0u)
    vertex->color = (state->lighting.material_ambient & 0x00ffffffu) |
                    ((uint32_t)state->lighting.material_alpha << 24);
  if (layout->weight_size != 0u && !layout->transformed_2d) {
    float position[3] = {0.0f, 0.0f, 0.0f};
    float normal[3] = {0.0f, 0.0f, 0.0f};
    uint32_t bone;
    uint32_t axis;
    for (bone = 0u; bone < layout->weight_count; bone++) {
      const float *m = &state->bone_matrix[bone * 12u];
      float weight = decode_weight(layout, bytes, bone);
      for (axis = 0u; axis < 3u; axis++) {
        position[axis] += weight *
            (vertex->x * m[axis] + vertex->y * m[3u + axis] +
             vertex->z * m[6u + axis] + m[9u + axis]);
        normal[axis] += weight *
            (vertex->nx * m[axis] + vertex->ny * m[3u + axis] +
             vertex->nz * m[6u + axis]);
      }
    }
    vertex->x = position[0];
    vertex->y = position[1];
    vertex->z = position[2];
    vertex->nx = normal[0];
    vertex->ny = normal[1];
    vertex->nz = normal[2];
  }
  if (state->reverse_normal) {
    vertex->nx = -vertex->nx;
    vertex->ny = -vertex->ny;
    vertex->nz = -vertex->nz;
  }
  return 0;
}
