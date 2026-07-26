#include <vitamips/ge_vertex.h>

#include <string.h>

static uint32_t align_up(uint32_t value, uint32_t alignment)
{
  return (value + alignment - 1u) & ~(alignment - 1u);
}

int vitamips_ge_vertex_layout(uint32_t vertex_type,
                              VitaMipsGeVertexLayout *layout)
{
  const uint32_t unsupported = VITAMIPS_GE_VTYPE_WEIGHT_MASK |
      VITAMIPS_GE_VTYPE_WEIGHTS_MASK | VITAMIPS_GE_VTYPE_MORPH_MASK;
  const uint32_t known = unsupported | VITAMIPS_GE_VTYPE_TEXTURE_MASK |
      VITAMIPS_GE_VTYPE_NORMAL_MASK | VITAMIPS_GE_VTYPE_COLOR_MASK |
      VITAMIPS_GE_VTYPE_VERTEX_MASK | VITAMIPS_GE_VTYPE_INDEX_MASK |
      VITAMIPS_GE_VTYPE_TRANSFORM_2D;
  uint32_t texture = vertex_type & VITAMIPS_GE_VTYPE_TEXTURE_MASK;
  uint32_t color = vertex_type & VITAMIPS_GE_VTYPE_COLOR_MASK;
  uint32_t normal = vertex_type & VITAMIPS_GE_VTYPE_NORMAL_MASK;
  uint32_t position = vertex_type & VITAMIPS_GE_VTYPE_VERTEX_MASK;
  uint32_t offset = 0;

  if (!layout || (vertex_type & ~known) != 0u ||
      (vertex_type & unsupported) != 0u ||
      (color != 0u && (color < VITAMIPS_GE_VTYPE_COLOR_5650 ||
                       color > VITAMIPS_GE_VTYPE_COLOR_8888)) ||
      position < VITAMIPS_GE_VTYPE_VERTEX_S8 ||
      position > VITAMIPS_GE_VTYPE_VERTEX_F32)
    return -1;
  memset(layout, 0, sizeof(*layout));
  layout->vertex_type = vertex_type;
  layout->texture_size = texture == 1u ? 1u : texture == 2u ? 2u :
                         texture == 3u ? 4u : 0u;
  /* Colorless vertices (gpSP's textured present sprite) decode as opaque
     white; TFX_REPLACE ignores it and other modes match Sony's default. */
  layout->color_size = color == 0u ? 0u :
                       color == VITAMIPS_GE_VTYPE_COLOR_8888 ? 4u : 2u;
  layout->normal_size = normal == (1u << 5) ? 1u :
                        normal == (2u << 5) ? 2u :
                        normal == (3u << 5) ? 4u : 0u;
  layout->position_size = position == VITAMIPS_GE_VTYPE_VERTEX_S8 ? 1u :
                          position == VITAMIPS_GE_VTYPE_VERTEX_S16 ? 2u : 4u;
  layout->transformed_2d =
      (vertex_type & VITAMIPS_GE_VTYPE_TRANSFORM_2D) != 0u;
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
  layout->stride = (uint16_t)align_up(offset, 4u);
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
  if (transformed_2d)
    return (float)value;
  return value == INT8_MIN ? -1.0f : (float)value / 127.0f;
}

static float decode_s16(int16_t value, int transformed_2d)
{
  if (transformed_2d)
    return (float)value;
  return value == INT16_MIN ? -1.0f : (float)value / 32767.0f;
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
  if (layout->texture_size != 0u) {
    for (component = 0; component < 2u; component++) {
      float value;
      if (layout->texture_size == 1u) {
        uint8_t packed;
        memcpy(&packed, texture + component, sizeof(packed));
        value = (float)packed;
      } else if (layout->texture_size == 2u) {
        uint16_t packed;
        memcpy(&packed, texture + component * 2u, sizeof(packed));
        value = (float)packed;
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
      value = decode_s8(packed, layout->transformed_2d);
    } else if (format == VITAMIPS_GE_VTYPE_VERTEX_S16) {
      int16_t packed;
      memcpy(&packed, position + component * 2u, sizeof(packed));
      value = decode_s16(packed, layout->transformed_2d);
    } else {
      memcpy(&value, position + component * 4u, sizeof(value));
    }
    (&vertex->x)[component] = value;
  }
  return 0;
}
