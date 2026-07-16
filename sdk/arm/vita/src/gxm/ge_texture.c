#include "gxm_internal.h"

#include <string.h>

#include <vitamips/ge_texture_codec.h>

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));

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

static SceGxmTextureFormat native_texture_format(uint32_t format)
{
  switch (format) {
    case 0u: return SCE_GXM_TEXTURE_FORMAT_U5U6U5_BGR;
    case 1u: return SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ABGR;
    case 2u: return SCE_GXM_TEXTURE_FORMAT_U4U4U4U4_ABGR;
    case 3u: return SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
    case 4u: return SCE_GXM_TEXTURE_FORMAT_P4_ABGR;
    case 5u:
    case 6u:
    case 7u: return SCE_GXM_TEXTURE_FORMAT_P8_ABGR;
    case 8u: return SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR;
    case 9u: return SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR;
    default: return SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR;
  }
}

static int init_linear_texture(SceGxmTexture *texture, const void *data,
                               SceGxmTextureFormat format, uint32_t width,
                               uint32_t height, uint32_t psp_format)
{
  uint32_t *words;

  if (psp_format < 8u)
    return sceGxmTextureInitLinear(
        texture, data, format, width, height, 0u);

  /* sceGxmTextureInitLinear rejects extended UBC descriptors even when GXM
   * was initialized through the extended VSH entry point.  These are the
   * four documented SceGxmTexture control words used by vitaGL's mature UBC
   * path; UBC blocks use the SWIZZLED_ARBITRARY layout. */
  words = (uint32_t *)texture;
  words[0] = (15u << 17) | 0x03e00090u |
      ((uint32_t)format & 0x80000000u);
  words[1] = (height - 1u) | ((width - 1u) << 12) | 0xa0000000u |
      ((uint32_t)format & 0x1f000000u);
  words[2] = (uint32_t)(uintptr_t)data & 0xfffffffcu;
  words[3] = (((uint32_t)format & 0x7000u) << 16) | 0x80000000u;
  return 0;
}

static void copy_texture_rows(const VitaMipsGeTextureState *state,
                              const uint8_t *source, uint8_t *destination)
{
  uint32_t width = state->width[0];
  uint32_t height = state->height[0];
  uint32_t copied_pixels = state->buffer_width[0] < width ?
      state->buffer_width[0] : width;
  uint32_t source_stride = vitamips_ge_texture_row_bytes(
      state->buffer_width[0], state->pixel_format);
  uint32_t destination_stride = vitamips_ge_texture_row_bytes(
      width, state->pixel_format);
  uint32_t copied_bytes = vitamips_ge_texture_row_bytes(
      copied_pixels, state->pixel_format);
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
    uint32_t palette_index = vitamips_ge_clut_index(
        raw, state->clut_shift, state->clut_mask, state->clut_start,
        state->clut_format) & index_mask;
    if (palette_index >= loaded_entries)
      return -1;
    destination[raw] = decode_clut_color(
        state->clut_format, clut + palette_index * entry_size);
  }
  return 0;
}

static int stage_wide_indexed(const VitaMipsGeTextureState *state,
                              const uint8_t *source, const uint8_t *clut,
                              uint8_t *destination, uint32_t *palette)
{
  uint16_t remap[512];
  uint32_t entry_size = state->clut_format == 3u ? 4u : 2u;
  uint32_t loaded_entries = state->clut_blocks * 32u / entry_size;
  uint32_t source_stride = vitamips_ge_texture_row_bytes(
      state->buffer_width[0], state->pixel_format);
  uint32_t source_pixels = state->buffer_width[0] < state->width[0] ?
      state->buffer_width[0] : state->width[0];
  uint32_t input_size = state->pixel_format == 6u ? 2u : 4u;
  uint32_t next = 0u;
  uint32_t row;
  uint32_t column;

  if (!source || !clut || !destination || !palette ||
      state->clut_format > 3u || loaded_entries == 0u)
    return -1;
  memset(remap, 0xff, sizeof(remap));
  memset(palette, 0, 256u * sizeof(*palette));
  for (row = 0u; row < state->height[0]; row++) {
    for (column = 0u; column < state->width[0]; column++) {
      uint32_t raw = 0u;
      uint32_t palette_index;
      if (column < source_pixels)
        memcpy(&raw, source + row * source_stride + column * input_size,
               input_size);
      palette_index = vitamips_ge_clut_index(
          raw, state->clut_shift, state->clut_mask, state->clut_start,
          state->clut_format);
      if (palette_index >= loaded_entries)
        return -1;
      if (remap[palette_index] == UINT16_MAX) {
        if (next >= 256u)
          return -1;
        remap[palette_index] = (uint16_t)next;
        palette[next++] = decode_clut_color(
            state->clut_format, clut + palette_index * entry_size);
      }
      destination[row * state->width[0] + column] =
          (uint8_t)remap[palette_index];
    }
  }
  return 0;
}

static int shared_texture_usable(const VitaMipsVitaGxm *gxm,
                                 const VitaMipsGeTextureState *state,
                                 const void *pixels, uint32_t bytes)
{
  uintptr_t base;
  uintptr_t address;
  if (!gxm->shared_cdram_mapped || state->pixel_format > 5u ||
      state->buffer_width[0] != state->width[0] ||
      (state->width[0] & 7u) != 0u || ((uintptr_t)pixels & 3u) != 0u)
    return 0;
  base = (uintptr_t)gxm->shared_cdram;
  address = (uintptr_t)pixels;
  return address >= base && bytes <= gxm->shared_cdram_size &&
      address - base <= gxm->shared_cdram_size - bytes;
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
  int direct;
  int result;

  if (!pixels || !texture || width == 0u || height == 0u ||
      width > 512u || height > 512u || source_width == 0u ||
      state->pixel_format > 10u || state->max_mip_level != 0u ||
      state->swizzled || state->min_filter > 1u || state->mag_filter > 1u ||
      state->wrap_u > 1u || state->wrap_v > 1u ||
      (state->function != 0u && state->function != 3u))
    return -1;
  if (state->pixel_format <= 5u)
    bytes = vitamips_ge_texture_row_bytes(width, state->pixel_format) *
        height;
  else if (state->pixel_format <= 7u)
    bytes = width * height;
  else
    bytes = vitamips_ge_texture_row_bytes(width, state->pixel_format) *
        vitamips_ge_texture_rows(height, state->pixel_format);
  direct = shared_texture_usable(gxm, state, pixels, bytes);
  if (direct) {
    destination = (uint8_t *)pixels;
  } else {
    offset = (gxm->ge_texture_cursor + 63u) & ~63u;
    if (offset > VITAMIPS_GXM_GE_TEXTURE_CAPACITY ||
        bytes > VITAMIPS_GXM_GE_TEXTURE_CAPACITY - offset)
      return -1;
    destination = gxm->ge_texture_memory + offset;
  }
  if (!direct && state->pixel_format <= 5u)
    copy_texture_rows(state, pixels, destination);
  else if (!direct && state->pixel_format >= 8u &&
           vitamips_ge_reorder_dxt(
               state->pixel_format, pixels, source_width, width, height,
               destination, bytes) < 0)
    return -1;
  if (!direct)
    gxm->ge_texture_cursor = offset + bytes;
  palette = NULL;
  if (state->pixel_format >= 4u && state->pixel_format <= 7u) {
    palette_entries = state->pixel_format == 4u ? 16u : 256u;
    palette_offset = (gxm->ge_texture_cursor + 63u) & ~63u;
    if (palette_offset > VITAMIPS_GXM_GE_TEXTURE_CAPACITY ||
        palette_entries * 4u >
            VITAMIPS_GXM_GE_TEXTURE_CAPACITY - palette_offset)
      return -1;
    palette = (uint32_t *)(gxm->ge_texture_memory + palette_offset);
    if (state->pixel_format <= 5u) {
      if (build_native_palette(state, clut_pixels, palette,
                               palette_entries) < 0)
        return -1;
    } else if (stage_wide_indexed(
                   state, pixels, clut_pixels, destination, palette) < 0)
      return -1;
    gxm->ge_texture_cursor = palette_offset + palette_entries * 4u;
  }
  gxm_format = native_texture_format(state->pixel_format);
  result = init_linear_texture(
      texture, destination, gxm_format, width, height, state->pixel_format);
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
  if (direct)
    sceClibPrintf("[VitaMips] GE texture format=%u path=shared-cdram\n",
                  state->pixel_format);
  return 0;
}
