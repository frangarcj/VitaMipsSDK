#include <vitamips/ge_primitive.h>

#include <math.h>
#include <string.h>

static int copy_vertices(const VitaMipsGeVertex *input,
                         uint32_t count,
                         VitaMipsGeVertex *output,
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

static void emit_point(const VitaMipsGeVertex *input,
                       VitaMipsGeVertex *output)
{
  VitaMipsGeVertex bottom_right = *input;
  VitaMipsGeVertex top_right = *input;
  VitaMipsGeVertex bottom_left = *input;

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

static void emit_line(const VitaMipsGeVertex *first,
                      const VitaMipsGeVertex *second,
                      VitaMipsGeVertex *output)
{
  const VitaMipsGeVertex *top;
  const VitaMipsGeVertex *bottom;
  const VitaMipsGeVertex *top_left;
  const VitaMipsGeVertex *bottom_left;
  VitaMipsGeVertex offset_top;
  VitaMipsGeVertex offset_bottom;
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
  /* One pixel per step along the major axis, not one pixel across the line. */
  if (fabsf(horizontal) >= fabsf(vertical)) {
    x_offset = 0.0f;
    y_offset = horizontal > 0.0f ? 1.0f : -1.0f;
  } else {
    x_offset = vertical > 0.0f ? -1.0f : 1.0f;
    y_offset = 0.0f;
  }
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

static void emit_flat(const VitaMipsGeVertex *input, uint32_t first,
                      uint32_t second, uint32_t last, uint32_t count,
                      VitaMipsGeVertex *output)
{
  const uint32_t order[3] = {first, second, last};
  uint32_t index;
  for (index = 0u; index < count; index++) {
    output[index] = input[order[index + 3u - count]];
    output[index].color = input[last].color;
    output[index].specular = input[last].specular;
    output[index].nx = input[last].nx;
    output[index].ny = input[last].ny;
    output[index].nz = input[last].nz;
  }
}

int vitamips_ge_primitive_flatten(
    uint32_t primitive_type, const VitaMipsGeVertex *input,
    uint32_t input_count, VitaMipsGeVertex *output, uint32_t output_capacity,
    uint32_t *output_type, uint32_t *output_count)
{
  uint32_t primitives;
  uint32_t size;
  uint32_t index;

  if (!input || !output || !output_type || !output_count)
    return -1;
  *output_count = 0u;
  switch (primitive_type) {
  case VITAMIPS_GE_PRIMITIVE_LINES:
    primitives = input_count / 2u;
    size = 2u;
    break;
  case VITAMIPS_GE_PRIMITIVE_LINE_STRIP:
    primitives = input_count < 2u ? 0u : input_count - 1u;
    size = 2u;
    break;
  case VITAMIPS_GE_PRIMITIVE_TRIANGLES:
    primitives = input_count / 3u;
    size = 3u;
    break;
  case VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP:
  case VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN:
    primitives = input_count < 3u ? 0u : input_count - 2u;
    size = 3u;
    break;
  default:
    return 0;
  }
  if (primitives > output_capacity / size)
    return -1;
  for (index = 0u; index < primitives; index++) {
    VitaMipsGeVertex *out = output + index * size;
    switch (primitive_type) {
    case VITAMIPS_GE_PRIMITIVE_LINES:
      emit_flat(input, 0u, index * 2u, index * 2u + 1u, 2u, out);
      break;
    case VITAMIPS_GE_PRIMITIVE_LINE_STRIP:
      emit_flat(input, 0u, index, index + 1u, 2u, out);
      break;
    case VITAMIPS_GE_PRIMITIVE_TRIANGLES:
      emit_flat(input, index * 3u, index * 3u + 1u, index * 3u + 2u, 3u, out);
      break;
    case VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP:
      /* Odd strip triangles run backwards; swapping keeps their facing. */
      emit_flat(input, (index & 1u) ? index + 1u : index,
                (index & 1u) ? index : index + 1u, index + 2u, 3u, out);
      break;
    default:
      emit_flat(input, 0u, index + 1u, index + 2u, 3u, out);
      break;
    }
  }
  *output_type = size == 2u ? VITAMIPS_GE_PRIMITIVE_LINES :
                              VITAMIPS_GE_PRIMITIVE_TRIANGLES;
  *output_count = primitives * size;
  return 0;
}

static uint8_t lerp_channel(uint32_t a, uint32_t b, uint32_t shift, float t)
{
  float from = (float)((a >> shift) & 0xffu);
  float to = (float)((b >> shift) & 0xffu);
  return (uint8_t)(from + (to - from) * t + 0.5f);
}

static int32_t to_subpixel(float value)
{
  return (int32_t)(value * 16.0f + (value < 0.0f ? -0.5f : 0.5f));
}

static int32_t floor_pixel(int32_t subpixel)
{
  return subpixel >= 0 ? subpixel / 16 : -((15 - subpixel) / 16);
}

/* The GE reads the source in aligned 16-byte blocks, four at a time, into four
   16-byte slots picked by destination address. Reading a block a slot is tagged
   with takes the slot's bytes, stale ones included, so a right shift under 64 bytes
   reads some of what it just wrote. Fitted on a PSP by PPSSPP (exp219, exp220). */
typedef struct {
  uintptr_t block;
  uint16_t written;
  uint8_t used;
  uint8_t data[16];
} OverlapSlot;

static void overlap_slot_flush(const OverlapSlot *slot)
{
  uint8_t *out = (uint8_t *)(slot->block << 4);
  uint32_t k;
  if (slot->used && slot->written)
    for (k = 0u; k < 16u; k++)
      if (slot->written & (1u << k))
        out[k] = slot->data[k];
}

void vitamips_ge_transfer_overlap_row(uint8_t *destination, const uint8_t *source,
                                      uint32_t bytes)
{
  OverlapSlot slots[4];
  uintptr_t start = (uintptr_t)source;
  uintptr_t delta = (uintptr_t)destination - start;
  uintptr_t first = start >> 4;
  uintptr_t last = (start + bytes - 1u) >> 4;
  uintptr_t group;
  uint32_t index;
  memset(slots, 0, sizeof(slots));
  for (group = first; group <= last; group += 4u) {
    uint8_t read[4][16];
    uint32_t count = last - group + 1u < 4u ? (uint32_t)(last - group + 1u) : 4u;
    for (index = 0u; index < count; index++) {
      uintptr_t block = group + index;
      const OverlapSlot *slot = &slots[block & 3u];
      memcpy(read[index], slot->used && slot->block == block && slot->written ?
             slot->data : (const uint8_t *)(block << 4), 16u);
    }
    for (index = 0u; index < count; index++) {
      uint32_t k;
      for (k = 0u; k < 16u; k++) {
        uintptr_t address = ((group + index) << 4) + k;
        uintptr_t out = address + delta;
        OverlapSlot *slot = &slots[(out >> 4) & 3u];
        if (!slot->used || slot->block != out >> 4) {
          overlap_slot_flush(slot);
          slot->used = 1u;
          slot->block = out >> 4;
          slot->written = 0u;
        }
        slot->data[out & 15u] = read[index][k];
        if (address - start < bytes)
          slot->written |= (uint16_t)(1u << (out & 15u));
      }
    }
  }
  for (index = 0u; index < 4u; index++)
    overlap_slot_flush(&slots[index]);
}

uint32_t vitamips_ge_antialias_line(const VitaMipsGeVertex *start,
                                    const VitaMipsGeVertex *end,
                                    VitaMipsGeVertex *output,
                                    uint32_t output_capacity)
{
  int32_t x0 = to_subpixel(start->x);
  int32_t y0 = to_subpixel(start->y);
  int32_t x1 = to_subpixel(end->x);
  int32_t y1 = to_subpixel(end->y);
  /* A diagonal counts as y-major. */
  int x_major = (x1 > x0 ? x1 - x0 : x0 - x1) > (y1 > y0 ? y1 - y0 : y0 - y1);
  int32_t major0 = x_major ? x0 : y0;
  int32_t major1 = x_major ? x1 : y1;
  int32_t minor0 = x_major ? y0 : x0;
  int32_t minor1 = x_major ? y1 : x1;
  int32_t den = major1 - major0;
  int32_t pixel = floor_pixel(major0);
  int32_t stop = floor_pixel(major1);
  int32_t step = den > 0 ? 1 : -1;
  uint32_t count = 0u;
  if (den == 0)
    return 0u;
  for (; pixel != stop && count < output_capacity; pixel += step) {
    int32_t center = pixel * 16 + 8;
    /* The line's minor position under this pixel centre, in 1/256 pixels. */
    int64_t along = (int64_t)(center - major0) * (minor1 - minor0) * 16;
    int32_t line = (int32_t)(along / den) + minor0 * 16;
    int32_t minor_pixel = floor_pixel(line / 16);
    int32_t offset = line - (minor_pixel * 16 + 8) * 16;
    int32_t coverage = 128 - (offset < 0 ? -offset : offset);
    float t = (float)(center - major0) / (float)den;
    VitaMipsGeVertex *v = &output[count++];
    if (t < 0.0f)
      t = 0.0f;
    else if (t > 1.0f)
      t = 1.0f;
    *v = *start;
    v->x = (float)(x_major ? pixel : minor_pixel);
    v->y = (float)(x_major ? minor_pixel : pixel);
    v->z = start->z + (end->z - start->z) * t;
    v->u = start->u + (end->u - start->u) * t;
    v->v = start->v + (end->v - start->v) * t;
    v->fog = start->fog + (end->fog - start->fog) * t;
    /* 1/w is what runs linearly across the screen. */
    v->w = 1.0f / (1.0f / start->w + (1.0f / end->w - 1.0f / start->w) * t);
    /* Coverage replaces the vertex alpha, from 0 to 128. */
    v->color = (uint32_t)lerp_channel(start->color, end->color, 0u, t) |
        ((uint32_t)lerp_channel(start->color, end->color, 8u, t) << 8) |
        ((uint32_t)lerp_channel(start->color, end->color, 16u, t) << 16) |
        ((uint32_t)(coverage < 0 ? 0 : coverage) << 24);
    v->specular = (uint32_t)lerp_channel(start->specular, end->specular, 0u, t) |
        ((uint32_t)lerp_channel(start->specular, end->specular, 8u, t) << 8) |
        ((uint32_t)lerp_channel(start->specular, end->specular, 16u, t) << 16);
  }
  return count;
}

int vitamips_ge_primitive_lower(
    uint32_t primitive_type, int transformed_2d,
    const VitaMipsGeVertex *input, uint32_t input_count,
    VitaMipsGeVertex *output, uint32_t output_capacity,
    uint32_t *output_type, uint32_t *output_count)
{
  uint32_t complete_count;
  uint32_t index;

  if (!input || !output || !output_type || !output_count ||
      input_count == 0u ||
      input_count > VITAMIPS_GE_MAX_PROJECTED_VERTICES)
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
      const VitaMipsGeVertex *top_left = &input[index];
      VitaMipsGeVertex bottom_right = input[index + 1u];
      VitaMipsGeVertex bottom_left;
      VitaMipsGeVertex top_right;
      uint32_t destination = index * 3u;

      if (bottom_right.z < 0.0f)
        bottom_right.z = 0.0f;
      else if (bottom_right.z > 65535.0f)
        bottom_right.z = 65535.0f;
      bottom_left = bottom_right;
      top_right = bottom_right;
      top_right.y = top_left->y;
      top_right.v = top_left->v;
      bottom_left.x = top_left->x;
      bottom_left.u = top_left->u;
      /* Drawn bottom left to top right, or the reverse, the texture turns with it. */
      if ((bottom_right.x < top_left->x && bottom_right.y > top_left->y) ||
          (bottom_right.x > top_left->x && bottom_right.y < top_left->y)) {
        float u = top_right.u;
        float v = top_right.v;
        top_right.u = bottom_left.u;
        top_right.v = bottom_left.v;
        bottom_left.u = u;
        bottom_left.v = v;
      }
      output[destination] = bottom_right;
      output[destination + 1u] = top_right;
      output[destination + 2u] = *top_left;
      output[destination + 2u].color = bottom_right.color;
      output[destination + 2u].z = bottom_right.z;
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

static uint32_t primitive_chunk_unit(uint32_t primitive_type)
{
  switch (primitive_type) {
  case VITAMIPS_GE_PRIMITIVE_POINTS: return 1u;
  case VITAMIPS_GE_PRIMITIVE_LINES: return 2u;
  case VITAMIPS_GE_PRIMITIVE_TRIANGLES: return 3u;
  case VITAMIPS_GE_PRIMITIVE_SPRITES: return 2u;
  default: return 0u;
  }
}

static int primitive_is_strip_like(uint32_t primitive_type)
{
  return primitive_type == VITAMIPS_GE_PRIMITIVE_LINE_STRIP ||
         primitive_type == VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP ||
         primitive_type == VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN;
}

int vitamips_ge_primitive_chunk_begin(VitaMipsGePrimitiveChunker *chunker,
                                      uint32_t primitive_type,
                                      uint32_t total_count,
                                      uint32_t max_chunk_vertices)
{
  uint32_t minimum;

  if (!chunker || total_count == 0u || max_chunk_vertices == 0u)
    return -1;
  if (primitive_is_strip_like(primitive_type))
    minimum = primitive_type == VITAMIPS_GE_PRIMITIVE_LINE_STRIP ? 2u : 3u;
  else {
    minimum = primitive_chunk_unit(primitive_type);
    if (minimum == 0u)
      return -1;
  }
  if (max_chunk_vertices < minimum)
    return -1;
  chunker->primitive_type = primitive_type;
  chunker->total_count = total_count;
  chunker->max_chunk_vertices = max_chunk_vertices;
  chunker->next_start = 0u;
  chunker->emitted = 0u;
  chunker->done = 0;
  return 0;
}

int vitamips_ge_primitive_chunk_next(VitaMipsGePrimitiveChunker *chunker,
                                     VitaMipsGePrimitiveChunk *chunk)
{
  uint32_t start;
  uint32_t remaining;
  uint32_t count;
  uint32_t max_per_chunk;

  if (!chunker || !chunk)
    return -1;
  if (chunker->done || chunker->next_start >= chunker->total_count)
    return 0;
  memset(chunk, 0, sizeof(*chunk));

  if (!primitive_is_strip_like(chunker->primitive_type)) {
    uint32_t unit = primitive_chunk_unit(chunker->primitive_type);
    if (unit == 0u) {
      chunker->done = 1;
      return -1;
    }
    max_per_chunk = chunker->max_chunk_vertices -
        (chunker->max_chunk_vertices % unit);
    if (max_per_chunk == 0u) {
      chunker->done = 1;
      return -1;
    }
    start = chunker->next_start;
    remaining = chunker->total_count - start;
    count = remaining < max_per_chunk ? remaining : max_per_chunk;
    chunk->source_start = start;
    chunk->source_count = count;
  } else {
    int is_fan = chunker->primitive_type == VITAMIPS_GE_PRIMITIVE_TRIANGLE_FAN;
    uint32_t overlap =
        chunker->primitive_type == VITAMIPS_GE_PRIMITIVE_TRIANGLE_STRIP ?
        2u : 1u;
    uint32_t reserved;

    if (chunker->emitted == 0u) {
      start = 0u;
      reserved = 0u;
    } else {
      start = chunker->next_start - overlap;
      reserved = is_fan ? 1u : 0u;
    }
    max_per_chunk = chunker->max_chunk_vertices - reserved;
    remaining = chunker->total_count - start;
    count = remaining < max_per_chunk ? remaining : max_per_chunk;
    if (count <= overlap && remaining > count) {
      /* No forward progress: max_chunk_vertices is too small for this
         topology. chunk_begin's minimum should already have excluded this. */
      chunker->done = 1;
      return -1;
    }
    chunk->source_start = start;
    chunk->source_count = count;
    chunk->has_hub = (uint8_t)(is_fan && chunker->emitted != 0u);
    chunk->hub_source_index = 0u;
  }
  chunker->next_start = chunk->source_start + chunk->source_count;
  chunker->emitted++;
  if (chunker->next_start >= chunker->total_count)
    chunker->done = 1;
  return 1;
}
