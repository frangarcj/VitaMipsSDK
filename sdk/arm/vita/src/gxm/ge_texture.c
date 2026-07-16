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

static uint32_t texture_row_bytes(uint32_t pixels, uint32_t format)
{
  if (format <= 2u)
    return pixels * 2u;
  if (format == 3u)
    return pixels * 4u;
  if (format == 4u)
    return (pixels + 1u) / 2u;
  return pixels;
}

static SceGxmTextureFormat native_texture_format(uint32_t format)
{
  switch (format) {
    case 0u: return SCE_GXM_TEXTURE_FORMAT_U5U6U5_BGR;
    case 1u: return SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ABGR;
    case 2u: return SCE_GXM_TEXTURE_FORMAT_U4U4U4U4_ABGR;
    case 3u: return SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
    case 4u: return SCE_GXM_TEXTURE_FORMAT_P4_ABGR;
    default: return SCE_GXM_TEXTURE_FORMAT_P8_ABGR;
  }
}

static void copy_texture_rows(const VitaMipsGeTextureState *state,
                              const uint8_t *source, uint8_t *destination)
{
  uint32_t width = state->width[0];
  uint32_t height = state->height[0];
  uint32_t copied_pixels = state->buffer_width[0] < width ?
      state->buffer_width[0] : width;
  uint32_t source_stride = texture_row_bytes(
      state->buffer_width[0], state->pixel_format);
  uint32_t destination_stride = texture_row_bytes(width, state->pixel_format);
  uint32_t copied_bytes = texture_row_bytes(copied_pixels,
                                             state->pixel_format);
  uint32_t row;

  for (row = 0u; row < height; row++) {
    memset(destination + row * destination_stride, 0, destination_stride);
    memcpy(destination + row * destination_stride,
           source + row * source_stride, copied_bytes);
    if (state->pixel_format == 4u && copied_pixels < width &&
        (copied_pixels & 1u) != 0u)
      destination[row * destination_stride + copied_bytes - 1u] &= 0x0fu;
  }
}

static int build_native_palette(const VitaMipsGeTextureState *state,
                                const uint8_t *clut,
                                uint32_t *destination,
                                uint32_t destination_entries)
{
  uint32_t entry_size = state->clut_format == 3u ? 4u : 2u;
  uint32_t loaded_entries = state->clut_blocks * 32u / entry_size;
  uint32_t index_mask = state->clut_format == 3u ? 0xffu : 0x1ffu;
  uint32_t raw;

  if (!clut || state->clut_format > 3u || loaded_entries == 0u)
    return -1;
  for (raw = 0u; raw < destination_entries; raw++) {
    uint32_t palette_index =
        (((raw >> state->clut_shift) & state->clut_mask) |
         ((uint32_t)state->clut_start << 4)) & index_mask;
    if (palette_index >= loaded_entries)
      return -1;
    destination[raw] = decode_clut_color(
        state->clut_format, clut + palette_index * entry_size);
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
  uint32_t palette_entries;
  uint32_t palette_offset;
  uint8_t *destination;
  uint32_t *palette;
  SceGxmTextureFormat gxm_format;
  int result;

  if (!pixels || !texture || width == 0u || height == 0u ||
      width > 512u || height > 512u || source_width == 0u ||
      state->pixel_format > 5u || state->max_mip_level != 0u ||
      state->swizzled || state->min_filter > 1u || state->mag_filter > 1u ||
      state->wrap_u > 1u || state->wrap_v > 1u ||
      (state->function != 0u && state->function != 3u))
    return -1;
  bytes = texture_row_bytes(width, state->pixel_format) * height;
  offset = (gxm->ge_texture_cursor + 63u) & ~63u;
  if (offset > VITAMIPS_GXM_GE_TEXTURE_CAPACITY ||
      bytes > VITAMIPS_GXM_GE_TEXTURE_CAPACITY - offset)
    return -1;
  destination = gxm->ge_texture_memory + offset;
  copy_texture_rows(state, pixels, destination);
  gxm->ge_texture_cursor = offset + bytes;
  palette = NULL;
  if (state->pixel_format >= 4u) {
    palette_entries = state->pixel_format == 4u ? 16u : 256u;
    palette_offset = (gxm->ge_texture_cursor + 63u) & ~63u;
    if (palette_offset > VITAMIPS_GXM_GE_TEXTURE_CAPACITY ||
        palette_entries * 4u >
            VITAMIPS_GXM_GE_TEXTURE_CAPACITY - palette_offset)
      return -1;
    palette = (uint32_t *)(gxm->ge_texture_memory + palette_offset);
    if (build_native_palette(state, clut_pixels, palette,
                             palette_entries) < 0)
      return -1;
    gxm->ge_texture_cursor = palette_offset + palette_entries * 4u;
  }
  gxm_format = native_texture_format(state->pixel_format);
  result = sceGxmTextureInitLinear(
      texture, destination, gxm_format, width, height, 0u);
  if (result < 0 || (palette &&
      (result = sceGxmTextureSetPalette(texture, palette)) < 0) ||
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
