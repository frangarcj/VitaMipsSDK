#include "gxm_internal.h"

#include <string.h>

static uint8_t expand4(uint32_t value) { return (uint8_t)(value * 17u); }
static uint8_t expand5(uint32_t value)
{
  return (uint8_t)((value << 3) | (value >> 2));
}
static uint8_t expand6(uint32_t value)
{
  return (uint8_t)((value << 2) | (value >> 4));
}

static uint32_t decode_clut_color(uint32_t format, const uint8_t *source)
{
  uint16_t packed16;
  uint32_t packed32;
  uint32_t red;
  uint32_t green;
  uint32_t blue;
  uint32_t alpha;

  if (format == 3u) {
    memcpy(&packed32, source, sizeof(packed32));
    return packed32;
  }
  memcpy(&packed16, source, sizeof(packed16));
  if (format == 0u) {
    red = expand5(packed16 & 0x1fu);
    green = expand6((packed16 >> 5) & 0x3fu);
    blue = expand5((packed16 >> 11) & 0x1fu);
    alpha = 0xffu;
  } else if (format == 1u) {
    red = expand5(packed16 & 0x1fu);
    green = expand5((packed16 >> 5) & 0x1fu);
    blue = expand5((packed16 >> 10) & 0x1fu);
    alpha = (packed16 & 0x8000u) ? 0xffu : 0u;
  } else {
    red = expand4(packed16 & 0x0fu);
    green = expand4((packed16 >> 4) & 0x0fu);
    blue = expand4((packed16 >> 8) & 0x0fu);
    alpha = expand4((packed16 >> 12) & 0x0fu);
  }
  return red | (green << 8) | (blue << 16) | (alpha << 24);
}

static void expand_direct(const VitaMipsGeTextureState *state,
                          const uint8_t *source, uint32_t *destination)
{
  uint32_t width = state->width[0];
  uint32_t height = state->height[0];
  uint32_t source_width = state->buffer_width[0];
  uint32_t entry_size = state->pixel_format == 3u ? 4u : 2u;
  uint32_t x;
  uint32_t y;

  for (y = 0u; y < height; y++) {
    for (x = 0u; x < width; x++) {
      if (x < source_width) {
        destination[y * width + x] = decode_clut_color(
            state->pixel_format,
            source + (y * source_width + x) * entry_size);
      } else {
        destination[y * width + x] = 0u;
      }
    }
  }
}

static int expand_indexed(const VitaMipsGeTextureState *state,
                          const uint8_t *source, const uint8_t *clut,
                          uint32_t *destination)
{
  uint32_t width = state->width[0];
  uint32_t height = state->height[0];
  uint32_t source_width = state->buffer_width[0];
  uint32_t source_stride = state->pixel_format == 4u ?
      (source_width + 1u) / 2u : source_width;
  uint32_t entry_size = state->clut_format == 3u ? 4u : 2u;
  uint32_t entry_count = state->clut_blocks * 8u;
  uint32_t x;
  uint32_t y;

  if (!clut || state->clut_format > 3u || entry_count == 0u)
    return -1;
  for (y = 0u; y < height; y++) {
    for (x = 0u; x < width; x++) {
      uint32_t raw = 0u;
      uint32_t palette_index;
      if (x < source_width) {
        if (state->pixel_format == 4u) {
          uint8_t packed = source[y * source_stride + x / 2u];
          raw = (x & 1u) ? packed >> 4 : packed & 0x0fu;
        } else {
          raw = source[y * source_stride + x];
        }
      }
      palette_index = ((raw >> state->clut_shift) & state->clut_mask) |
                      ((uint32_t)state->clut_start << 4);
      if (palette_index >= entry_count)
        return -1;
      destination[y * width + x] = decode_clut_color(
          state->clut_format, clut + palette_index * entry_size);
    }
  }
  return 0;
}

int vitamips_vita_gxm_ge_stage_texture(
    VitaMipsVitaGxm *gxm, const VitaMipsGeTextureState *state,
    const void *pixels, const void *clut_pixels, SceGxmTexture *texture)
{
  uint32_t width = state->width[0];
  uint32_t height = state->height[0];
  uint32_t source_width = state->buffer_width[0];
  uint32_t bytes;
  uint32_t offset;
  uint8_t *destination;
  int result;

  if (!pixels || !texture || width == 0u || height == 0u ||
      width > 512u || height > 512u || source_width == 0u ||
      state->pixel_format > 5u || state->max_mip_level != 0u ||
      state->swizzled || state->min_filter > 1u || state->mag_filter > 1u ||
      state->wrap_u > 1u || state->wrap_v > 1u ||
      (state->function != 0u && state->function != 3u))
    return -1;
  bytes = width * height * 4u;
  offset = (gxm->ge_texture_cursor + 63u) & ~63u;
  if (offset > VITAMIPS_GXM_GE_TEXTURE_CAPACITY ||
      bytes > VITAMIPS_GXM_GE_TEXTURE_CAPACITY - offset)
    return -1;
  destination = gxm->ge_texture_memory + offset;
  if (state->pixel_format >= 4u) {
    if (expand_indexed(state, pixels, clut_pixels,
                       (uint32_t *)destination) < 0)
      return -1;
  } else {
    expand_direct(state, pixels, (uint32_t *)destination);
  }
  gxm->ge_texture_cursor = offset + bytes;
  result = sceGxmTextureInitLinear(
      texture, destination, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,
      width, height, 0u);
  if (result < 0 ||
      (result = sceGxmTextureSetMinFilter(
           texture, state->min_filter ? SCE_GXM_TEXTURE_FILTER_LINEAR :
                                       SCE_GXM_TEXTURE_FILTER_POINT)) < 0 ||
      (result = sceGxmTextureSetMagFilter(
           texture, state->mag_filter ? SCE_GXM_TEXTURE_FILTER_LINEAR :
                                       SCE_GXM_TEXTURE_FILTER_POINT)) < 0 ||
      (result = sceGxmTextureSetUAddrMode(
           texture, state->wrap_u ? SCE_GXM_TEXTURE_ADDR_CLAMP :
                                   SCE_GXM_TEXTURE_ADDR_REPEAT)) < 0 ||
      (result = sceGxmTextureSetVAddrMode(
           texture, state->wrap_v ? SCE_GXM_TEXTURE_ADDR_CLAMP :
                                   SCE_GXM_TEXTURE_ADDR_REPEAT)) < 0)
    return result;
  return 0;
}
