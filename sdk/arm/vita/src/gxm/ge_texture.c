#include "gxm_internal.h"

#include <string.h>

int vitamips_vita_gxm_ge_stage_texture(
    VitaMipsVitaGxm *gxm, const VitaMipsGeTextureState *state,
    const void *pixels, SceGxmTexture *texture)
{
  uint32_t width = state->width[0];
  uint32_t height = state->height[0];
  uint32_t source_width = state->buffer_width[0];
  uint32_t row_bytes;
  uint32_t copy_bytes;
  uint32_t bytes;
  uint32_t offset;
  uint32_t row;
  uint8_t *destination;
  int result;

  if (!pixels || !texture || width == 0u || height == 0u ||
      width > 512u || height > 512u || source_width == 0u ||
      state->pixel_format != 3u || state->max_mip_level != 0u ||
      state->swizzled || state->min_filter > 1u || state->mag_filter > 1u ||
      state->wrap_u > 1u || state->wrap_v > 1u ||
      (state->function != 0u && state->function != 3u))
    return -1;
  row_bytes = width * 4u;
  copy_bytes = source_width < width ? source_width * 4u : row_bytes;
  bytes = row_bytes * height;
  offset = (gxm->ge_texture_cursor + 63u) & ~63u;
  if (offset > VITAMIPS_GXM_GE_TEXTURE_CAPACITY ||
      bytes > VITAMIPS_GXM_GE_TEXTURE_CAPACITY - offset)
    return -1;
  destination = gxm->ge_texture_memory + offset;
  for (row = 0u; row < height; row++) {
    memcpy(destination + row * row_bytes,
           (const uint8_t *)pixels + row * source_width * 4u, copy_bytes);
    if (copy_bytes < row_bytes)
      memset(destination + row * row_bytes + copy_bytes, 0,
             row_bytes - copy_bytes);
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
