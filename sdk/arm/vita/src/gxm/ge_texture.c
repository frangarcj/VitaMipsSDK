#include "gxm_internal.h"

#include <string.h>

#include <vitamips/arm/vita/platform.h>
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
                               uint32_t height, uint32_t psp_format,
                               uint32_t mip_count)
{
  uint32_t *words;

  if (psp_format < 8u)
    return sceGxmTextureInitLinear(
        texture, data, format, width, height, mip_count);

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

static int copy_texture_level(const VitaMipsGeTextureState *state,
                              uint32_t level, const uint8_t *source,
                              uint8_t *destination,
                              uint32_t destination_stride)
{
  uint32_t width = state->width[level];
  uint32_t height = state->height[level];
  uint32_t copied_pixels = state->buffer_width[level] < width ?
      state->buffer_width[level] : width;
  uint32_t source_stride = vitamips_ge_texture_row_bytes(
      state->buffer_width[level], state->pixel_format);
  uint32_t copied_bytes = vitamips_ge_texture_row_bytes(
      copied_pixels, state->pixel_format);
  uint32_t row;

  if (state->swizzled) {
    if (vitamips_ge_unswizzle_texture(
            source, source_stride, height, destination,
            destination_stride, copied_bytes) < 0)
      return -1;
    if (state->pixel_format == 4u && copied_pixels < width &&
        (copied_pixels & 1u) != 0u) {
      for (row = 0u; row < height; row++)
        destination[row * destination_stride + copied_bytes - 1u] &= 0x0fu;
    }
    return 0;
  }
  for (row = 0u; row < height; row++) {
    memset(destination + row * destination_stride, 0, destination_stride);
    memcpy(destination + row * destination_stride,
           source + row * source_stride, copied_bytes);
    if (state->pixel_format == 4u && copied_pixels < width &&
        (copied_pixels & 1u) != 0u)
      destination[row * destination_stride + copied_bytes - 1u] &= 0x0fu;
  }
  return 0;
}

static int build_native_palette(const VitaMipsGeTextureState *state,
                                const uint8_t *clut,
                                uint32_t *destination,
                                uint32_t destination_entries)
{
  uint32_t entry_size = state->clut_format == 3u ? 4u : 2u;
  uint32_t index_mask = state->clut_format == 3u ? 0xffu : 0x1ffu;
  uint32_t raw;

  if (!clut || state->clut_format > 3u)
    return -1;
  for (raw = 0u; raw < destination_entries; raw++) {
    uint32_t palette_index = vitamips_ge_clut_index(
        raw, state->clut_shift, state->clut_mask, state->clut_start,
        state->clut_format) & index_mask;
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
  uint32_t index_mask = state->clut_format == 3u ? 0xffu : 0x1ffu;
  uint32_t source_stride = vitamips_ge_texture_row_bytes(
      state->buffer_width[0], state->pixel_format);
  uint32_t source_pixels = state->buffer_width[0] < state->width[0] ?
      state->buffer_width[0] : state->width[0];
  uint32_t input_size = state->pixel_format == 6u ? 2u : 4u;
  uint32_t next = 0u;
  uint32_t row;
  uint32_t column;

  if (!source || !clut || !destination || !palette ||
      state->clut_format > 3u)
    return -1;
  memset(remap, 0xff, sizeof(remap));
  memset(palette, 0, 256u * sizeof(*palette));
  for (row = 0u; row < state->height[0]; row++) {
    for (column = 0u; column < state->width[0]; column++) {
      uint32_t raw = 0u;
      uint32_t palette_index;
      if (column < source_pixels) {
        if (state->swizzled) {
          uint32_t byte;
          uint32_t blocks_per_row = source_stride / 16u;
          for (byte = 0u; byte < input_size; byte++) {
            uint32_t source_column = column * input_size + byte;
            uint32_t block = (row / 8u) * blocks_per_row +
                source_column / 16u;
            uint32_t source_offset = block * 128u + (row & 7u) * 16u +
                (source_column & 15u);
            raw |= (uint32_t)source[source_offset] << (byte * 8u);
          }
        } else {
          memcpy(&raw, source + row * source_stride + column * input_size,
                 input_size);
        }
      }
      palette_index = vitamips_ge_clut_index(
          raw, state->clut_shift, state->clut_mask, state->clut_start,
          state->clut_format) & index_mask;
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

/* A direct texture whose TBW exceeds its width is a window into a wider
   surface - typically a render target sampled back, like an emulator's
   VRAM. GXM samples it in place through a strided linear descriptor, which
   exists only for unpaletted 16/32-bit texels. */
static int strided_texture(const VitaMipsGeTextureState *state)
{
  return state->buffer_width[0] != state->width[0];
}

static uint32_t direct_texel_bytes(uint32_t psp_format)
{
  return psp_format == 3u ? 4u : 2u;
}

/* GE textures sampled straight from shared CDRAM run in GPU order: they
   see every earlier draw of the same list, as on the GE. Copied textures
   are read by the CPU at decode time, before queued draws have run. */
static int shared_texture_usable(const VitaMipsVitaGxm *gxm,
                                 const VitaMipsGeTextureState *state,
                                 const void *pixels, uint32_t bytes)
{
  if (!gxm->shared_cdram_mapped || state->pixel_format > 5u ||
      state->swizzled ||
      (state->width[0] & 7u) != 0u || ((uintptr_t)pixels & 3u) != 0u)
    return 0;
  if (strided_texture(state)) {
    uint32_t texel = direct_texel_bytes(state->pixel_format);
    if (state->pixel_format > 3u ||
        state->buffer_width[0] < state->width[0] ||
        ((state->buffer_width[0] * texel) & 3u) != 0u)
      return 0;
    bytes = state->buffer_width[0] * texel * (state->height[0] - 1u) +
        state->width[0] * texel;
    /* A strided descriptor has one filter, set through the mag call, and only
       clamps. GXM has no way to sample the rest in place, so those get copied. */
    if (!state->wrap_u || !state->wrap_v ||
        (state->min_filter & 1u) != state->mag_filter) {
      static uint32_t logged;
      if (logged < 4u) {
        logged++;
        sceClibPrintf("[VitaMips] GE strided texture copied: wrap=%u/%u "
                      "filter=%u/%u\n", state->wrap_u, state->wrap_v,
                      state->min_filter, state->mag_filter);
      }
      return 0;
    }
  }
  return vitamips_vita_gxm_shared_contains(gxm, pixels, bytes);
}

static uint32_t align_texture_offset(uint32_t offset)
{
  return (offset + 63u) & ~63u;
}

static int texture_cache_all_evictable(const VitaMipsVitaGxm *gxm,
                                       uint32_t completed_fence)
{
  uint32_t index;
  for (index = 0u; index < gxm->ge_texture_cache_count; index++) {
    const VitaMipsGxmTextureCacheEntry *entry = &gxm->ge_texture_cache[index];
    if (entry->valid &&
        !vitamips_gpu_fence_tag_evictable(&entry->fence, completed_fence))
      return 0;
  }
  return 1;
}

/* O(1)-ish lookup: address+full-descriptor+flush_sequence (folded into
 * vitamips_ge_texture_descriptor_matches()) fully decides a hit with a
 * single struct compare per entry -- no source pixel or CLUT bytes are
 * read to reach this decision. A linear scan over the small, fixed entry
 * count is the only remaining cost. */
static int texture_cache_lookup(VitaMipsVitaGxm *gxm,
                                const VitaMipsGeTextureState *state,
                                SceGxmTexture *texture)
{
  uint32_t index;
  for (index = 0u; index < gxm->ge_texture_cache_count; index++) {
    VitaMipsGxmTextureCacheEntry *entry = &gxm->ge_texture_cache[index];
    if (entry->valid &&
        vitamips_ge_texture_descriptor_matches(&entry->state, state)) {
      *texture = entry->texture;
      /* Re-tag with the fence the current in-flight scene will retire
         with, extending protection past whatever scene originally staged
         this entry. */
      vitamips_gpu_fence_tag_set(&entry->fence, gxm->ge_fence_next);
      gxm->ge_texture_cache_hits++;
      return 1;
    }
  }
  gxm->ge_texture_cache_misses++;
  return 0;
}

static void texture_cache_reset(VitaMipsVitaGxm *gxm)
{
  memset(gxm->ge_texture_cache, 0, sizeof(gxm->ge_texture_cache));
  gxm->ge_texture_cache_count = 0u;
  gxm->ge_texture_cursor = 0u;
  gxm->ge_texture_cache_resets++;
}

/* The entry a per-frame TFLUSH keeps invalidating: same descriptor in every
   field except the TFLUSH generation. At most one can exist, because
   texture_cache_store() supersedes it in place instead of appending. */
static VitaMipsGxmTextureCacheEntry *texture_cache_find_generation_stale(
    VitaMipsVitaGxm *gxm, const VitaMipsGeTextureState *state)
{
  uint32_t index;
  for (index = 0u; index < gxm->ge_texture_cache_count; index++) {
    VitaMipsGxmTextureCacheEntry *entry = &gxm->ge_texture_cache[index];
    if (entry->valid &&
        vitamips_ge_texture_descriptor_matches_ignoring_flush(
            &entry->state, state))
      return entry;
  }
  return NULL;
}

/* Hash of exactly the source bytes staging consumes for this descriptor:
   every mip level the CPU will copy/decode, plus the CLUT bytes. Direct
   textures sample their pixels straight from shared CDRAM -- staging never
   reads them -- so only their CLUT participates. Callers must have
   invalidated the CPU cache over these ranges first. */
static uint64_t texture_source_hash(const VitaMipsGeTextureState *state,
                                    const void *const pixels[8],
                                    const void *clut_pixels,
                                    const uint32_t source_bytes[8],
                                    uint32_t palette_entries, int direct)
{
  uint64_t hash = vitamips_ge_texture_content_hash(NULL, 0u);
  uint32_t level;
  if (!direct) {
    for (level = 0u; level <= state->max_mip_level; level++)
      hash = vitamips_ge_texture_content_hash_seed(
          hash, pixels[level], source_bytes[level]);
  }
  if (palette_entries != 0u)
    hash = vitamips_ge_texture_content_hash_seed(
        hash, clut_pixels, 1024u);
  return hash;
}

static void texture_cache_store(VitaMipsVitaGxm *gxm,
                                const VitaMipsGeTextureState *state,
                                const SceGxmTexture *texture,
                                uint64_t content_hash)
{
  /* Supersede the generation-stale entry for this descriptor instead of
     appending a duplicate: without this, a per-frame TFLUSH fills all
     entry slots with dead generations of the same few textures and forces
     full cache resets. The superseded entry's ge_texture_memory slice is
     abandoned until the next reset, exactly like every other retired
     allocation from the monotonic cursor. */
  VitaMipsGxmTextureCacheEntry *entry =
      texture_cache_find_generation_stale(gxm, state);
  if (!entry) {
    if (gxm->ge_texture_cache_count >=
        VITAMIPS_GXM_GE_TEXTURE_CACHE_ENTRIES)
      return;
    entry = &gxm->ge_texture_cache[gxm->ge_texture_cache_count++];
  }
  entry->state = *state;
  entry->texture = *texture;
  entry->valid = 1;
  entry->content_hash = content_hash;
  /* Protected until the scene that is about to consume this texture
     retires -- see ge_vertex_arena_signal() in gxm/ge.c, which assigns
     gxm->ge_fence_next to the arena's fence at the matching end-of-scene
     and only then increments it. */
  vitamips_gpu_fence_tag_set(&entry->fence, gxm->ge_fence_next);
}

/* LOD CONST picks a fixed level. The GE can blend two; this samples the nearest,
   which keeps the picture right and only loses that blend. */
static int stage_constant_level(VitaMipsVitaGxm *gxm,
                                const VitaMipsGeTextureState *state,
                                const void *const pixels[8],
                                const void *clut_pixels, SceGxmTexture *texture)
{
  VitaMipsGeTextureState selected = *state;
  const void *selected_pixels[8] = {0};
  int level = (state->level_bias_16 + 8) / 16;
  if (level < 0)
    level = 0;
  if (level > state->max_mip_level)
    level = state->max_mip_level;
  selected.address[0] = state->address[level];
  selected.buffer_width[0] = state->buffer_width[level];
  selected.width[0] = state->width[level];
  selected.height[0] = state->height[level];
  selected.max_mip_level = 0u;
  selected.level_mode = 0u;
  selected.level_bias_16 = 0;
  selected_pixels[0] = pixels[level];
  return vitamips_vita_gxm_ge_stage_texture(gxm, &selected, selected_pixels,
                                            clut_pixels, texture);
}

/* A chain GXM cannot sample as stored (CLUT, DXT or swizzled levels) is expanded
   to RGBA8888 in a store copy. */
static int stage_expanded_chain(VitaMipsVitaGxm *gxm,
                                const VitaMipsGeTextureState *state,
                                const void *const pixels[8],
                                const void *clut_pixels, SceGxmTexture *texture)
{
  VitaMipsGeTextureState layout_state = *state;
  uint32_t offsets[8];
  uint32_t strides[8];
  uint32_t total = 0u;
  uint32_t offset;
  uint32_t level;
  uint8_t *destination;
  int result;
  layout_state.pixel_format = 3u;
  layout_state.swizzled = 0u;
  if (vitamips_ge_linear_mip_layout(&layout_state, offsets, strides, &total) < 0)
    return -1;
  if (texture_cache_lookup(gxm, state, texture))
    return 0;
  offset = align_texture_offset(gxm->ge_texture_cursor);
  if (offset > VITAMIPS_GXM_GE_TEXTURE_CAPACITY ||
      total > VITAMIPS_GXM_GE_TEXTURE_CAPACITY - offset) {
    if (!texture_cache_all_evictable(gxm,
                                     vitamips_vita_gxm_ge_completed_fence(gxm)))
      vitamips_vita_gxm_ge_finish_gpu(gxm);
    texture_cache_reset(gxm);
    offset = 0u;
    if (total > VITAMIPS_GXM_GE_TEXTURE_CAPACITY)
      return -1;
  }
  destination = gxm->ge_texture_memory + offset;
  for (level = 0u; level <= state->max_mip_level; level++) {
    uint32_t bytes = vitamips_ge_texture_row_bytes(state->buffer_width[level],
                                                   state->pixel_format) *
        vitamips_ge_texture_rows(state->height[level], state->pixel_format);
    if (!pixels[level])
      return -1;
    vitamips_vita_gxm_ge_flush_for_read(gxm, pixels[level], bytes);
    vitamips_vita_cache_invalidate((void *)pixels[level], bytes);
    if (vitamips_ge_decode_level_rgba(state, level, pixels[level], clut_pixels,
                                      destination + offsets[level],
                                      strides[level]) < 0)
      return -1;
  }
  gxm->ge_texture_cursor = offset + total;
  result = sceGxmTextureInitLinear(texture, destination,
                                   SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,
                                   state->width[0], state->height[0],
                                   state->max_mip_level + 1u);
  if (result < 0 ||
      (result = sceGxmTextureSetMinFilter(
           texture, (state->min_filter & 1u) ? SCE_GXM_TEXTURE_FILTER_LINEAR :
                                               SCE_GXM_TEXTURE_FILTER_POINT)) < 0 ||
      (result = sceGxmTextureSetMipFilter(
           texture, state->min_filter >= 6u ?
               SCE_GXM_TEXTURE_MIP_FILTER_ENABLED :
               SCE_GXM_TEXTURE_MIP_FILTER_DISABLED)) < 0 ||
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
  texture_cache_store(gxm, state, texture, 0u);
  return 0;
}

int vitamips_vita_gxm_ge_stage_texture(
    VitaMipsVitaGxm *gxm, const VitaMipsGeTextureState *state,
    const void *const pixels[8], const void *clut_pixels,
    SceGxmTexture *texture)
{
  uint32_t width = state->width[0];
  uint32_t height = state->height[0];
  uint32_t source_width = state->buffer_width[0];
  VitaMipsGeTextureState dxt_state;
  uint32_t bytes;
  uint32_t source_bytes[8] = {0};
  uint32_t level_offset[8] = {0};
  uint32_t destination_stride[8] = {0};
  uint32_t source_row_bytes;
  uint32_t source_rows;
  uint32_t level;
  uint32_t offset;
  uint32_t palette_entries;
  uint32_t palette_bytes;
  uint32_t palette_offset;
  uint32_t next_cursor;
  uint64_t content_hash;
  uint8_t *destination;
  uint32_t *palette;
  SceGxmTextureFormat gxm_format;
  int direct;
  int cacheable;
  int result;

  /* DXT blocks are never swizzled; the mode bit is ignored for them. */
  if (state->swizzled && state->pixel_format >= 8u) {
    dxt_state = *state;
    dxt_state.swizzled = 0u;
    state = &dxt_state;
  }
  if (state->max_mip_level != 0u && state->level_mode == 1u)
    return stage_constant_level(gxm, state, pixels, clut_pixels, texture);
  if (state->max_mip_level != 0u &&
      (state->pixel_format > 3u || state->swizzled))
    return stage_expanded_chain(gxm, state, pixels, clut_pixels, texture);
  if (!pixels || !pixels[0] || !texture || width == 0u || height == 0u ||
      width > 1024u || height > 1024u || source_width == 0u ||
      state->pixel_format > 10u ||
      state->mag_filter > 1u ||
      state->wrap_u > 1u || state->wrap_v > 1u)
    return -1;
  bytes = 0u;
  if (state->max_mip_level != 0u &&
      vitamips_ge_linear_mip_layout(
          state, level_offset, destination_stride, &bytes) < 0)
    return -1;
  for (level = 0u; level <= state->max_mip_level; level++) {
    uint32_t level_width = state->width[level];
    uint32_t level_height = state->height[level];
    uint32_t expected_width = width >> level;
    uint32_t expected_height = height >> level;
    uint32_t level_bytes;
    if (expected_width == 0u)
      expected_width = 1u;
    if (expected_height == 0u)
      expected_height = 1u;
    if (!pixels[level] || level_width != expected_width ||
        level_height != expected_height ||
        state->buffer_width[level] == 0u)
      return -1;
    source_row_bytes = vitamips_ge_texture_row_bytes(
        state->buffer_width[level], state->pixel_format);
    source_rows = vitamips_ge_texture_rows(
        level_height, state->pixel_format);
    if (source_row_bytes == 0u || source_rows == 0u ||
        source_row_bytes > UINT32_MAX / source_rows)
      return -1;
    if (state->swizzled &&
        (state->pixel_format > 7u || (source_row_bytes & 15u) != 0u ||
         (level_height & 7u) != 0u))
      return -1;
    source_bytes[level] = source_row_bytes * source_rows;
    if (state->max_mip_level == 0u) {
      if (state->pixel_format <= 5u)
        level_bytes = vitamips_ge_texture_row_bytes(
            level_width, state->pixel_format) * level_height;
      else if (state->pixel_format <= 7u)
        level_bytes = level_width * level_height;
      else
        level_bytes = vitamips_ge_texture_row_bytes(
            level_width, state->pixel_format) *
            vitamips_ge_texture_rows(level_height, state->pixel_format);
      if (level_bytes == 0u)
        return -1;
      destination_stride[level] = vitamips_ge_texture_row_bytes(
          level_width, state->pixel_format);
      bytes = level_bytes;
    }
  }
  direct = state->max_mip_level == 0u &&
      shared_texture_usable(gxm, state, pixels[0], bytes);
  /* The GPU samples in order, but stencil only reaches alpha by copy. */
  if (direct)
    vitamips_vita_gxm_ge_sync_stencil_for_read(gxm, pixels[0], bytes);
  palette_entries = state->pixel_format == 4u ? 16u :
      (state->pixel_format >= 5u && state->pixel_format <= 7u ? 256u : 0u);
  palette_bytes = palette_entries * 4u;
  cacheable = !direct || palette_entries != 0u;
  /* address+full-descriptor+flush_sequence decides the hit with a single
   * struct compare (see texture_cache_lookup()) -- no source pixel or CLUT
   * bytes are read on the hit path. That stays the only zero-content-read
   * proof. But a title that TFLUSHes conservatively every frame (gpSP)
   * never produces such a hit: each draw arrives with a fresh generation,
   * so without the revalidation below the cache degenerates to a full
   * copy/decode/upload per texture per frame (hits=0, ~180 misses/s on
   * hardware). The middle path is a content-hash revalidation of the
   * generation-stale entry: one read pass over the source bytes proves the
   * staged content is still current and adopts the new generation without
   * re-decoding. A hash read is strictly cheaper than the restage it
   * replaces (which reads the same bytes AND copies/decodes/uploads), so
   * this never loses even when the content did change. */
  if (cacheable && texture_cache_lookup(gxm, state, texture)) {
    return 0;
  }
  /* Below this point is the restage/miss path: the CPU is about to read
   * source bytes (hash, copy, unswizzle, DXT-reorder, palette build), so
   * this is the first point cache maintenance is actually required. Direct
   * GPU-only textures without a palette never reach here needing pixel
   * invalidation -- the GPU samples shared CDRAM directly and the CPU never
   * reads those bytes at all. */
  if (!direct) {
    for (level = 0u; level <= state->max_mip_level; level++) {
      /* The CPU reads now, but earlier draws of this list may target this
         memory and have not run yet. */
      vitamips_vita_gxm_ge_flush_for_read(gxm, pixels[level],
                                          source_bytes[level]);
      vitamips_vita_cache_invalidate((void *)pixels[level], source_bytes[level]);
    }
  }
  content_hash = 0u;
  if (cacheable) {
    VitaMipsGxmTextureCacheEntry *stale =
        texture_cache_find_generation_stale(gxm, state);
    content_hash = texture_source_hash(
        state, pixels, clut_pixels, source_bytes, palette_entries, direct);
    if (stale && stale->content_hash == content_hash) {
      /* Unchanged bytes under a newer TFLUSH generation: adopt the
         generation so draws within it hit with the plain struct compare
         again, and re-tag the fence exactly like a hit. */
      stale->state = *state;
      *texture = stale->texture;
      vitamips_gpu_fence_tag_set(&stale->fence, gxm->ge_fence_next);
      gxm->ge_texture_cache_revalidated++;
      return 0;
    }
  }

  /* Cache entries own monotonically allocated slices of ge_texture_memory.
   * Each entry is tagged with the fence of the scene that last referenced
   * it (see texture_cache_store/texture_cache_lookup); resetting the whole
   * cache and rewinding the cursor is only safe once every currently valid
   * entry's fence has been observed complete, i.e. no GXM scene can still
   * be sampling the memory about to be reused. There is no "presentation
   * calls sceGxmFinish" shortcut here: normal presentation is a later,
   * unrelated scanout scene and never waits for GE scenes to finish. */
  if (cacheable &&
      gxm->ge_texture_cache_count >= VITAMIPS_GXM_GE_TEXTURE_CACHE_ENTRIES &&
      texture_cache_all_evictable(gxm, vitamips_vita_gxm_ge_completed_fence(gxm)))
    texture_cache_reset(gxm);
  next_cursor = gxm->ge_texture_cursor;
  offset = 0u;
  if (!direct) {
    offset = align_texture_offset(next_cursor);
    if (offset > VITAMIPS_GXM_GE_TEXTURE_CAPACITY ||
        bytes > VITAMIPS_GXM_GE_TEXTURE_CAPACITY - offset)
      next_cursor = UINT32_MAX;
    else
      next_cursor = offset + bytes;
  }
  palette_offset = 0u;
  if (next_cursor != UINT32_MAX && palette_bytes != 0u) {
    palette_offset = align_texture_offset(next_cursor);
    if (palette_offset > VITAMIPS_GXM_GE_TEXTURE_CAPACITY ||
        palette_bytes > VITAMIPS_GXM_GE_TEXTURE_CAPACITY - palette_offset)
      next_cursor = UINT32_MAX;
    else
      next_cursor = palette_offset + palette_bytes;
  }
  if (next_cursor == UINT32_MAX) {
    /* Out of room: wait for whatever still samples the store, and start over. */
    if (!texture_cache_all_evictable(gxm,
                                     vitamips_vita_gxm_ge_completed_fence(gxm)))
      vitamips_vita_gxm_ge_finish_gpu(gxm);
    texture_cache_reset(gxm);
    next_cursor = 0u;
    if (!direct) {
      offset = 0u;
      if (bytes > VITAMIPS_GXM_GE_TEXTURE_CAPACITY)
        return -1;
      next_cursor = bytes;
    }
    if (palette_bytes != 0u) {
      palette_offset = align_texture_offset(next_cursor);
      if (palette_offset > VITAMIPS_GXM_GE_TEXTURE_CAPACITY ||
          palette_bytes > VITAMIPS_GXM_GE_TEXTURE_CAPACITY - palette_offset)
        return -1;
      next_cursor = palette_offset + palette_bytes;
    }
  }
  if (next_cursor == UINT32_MAX)
    return -1;
  if (direct) {
    destination = (uint8_t *)pixels[0];
  } else {
    destination = gxm->ge_texture_memory + offset;
  }
  if (!direct && state->pixel_format <= 5u) {
    for (level = 0u; level <= state->max_mip_level; level++) {
      if (copy_texture_level(
              state, level, pixels[level], destination + level_offset[level],
              destination_stride[level]) < 0)
        return -1;
    }
  }
  else if (!direct && state->pixel_format >= 8u &&
           vitamips_ge_reorder_dxt(
               state->pixel_format, pixels[0], source_width, width, height,
               destination, bytes) < 0)
    return -1;
  palette = NULL;
  if (palette_entries != 0u) {
    palette = (uint32_t *)(gxm->ge_texture_memory + palette_offset);
    if (state->pixel_format <= 5u) {
      if (build_native_palette(state, clut_pixels, palette,
                               palette_entries) < 0)
        return -1;
    } else if (stage_wide_indexed(
                   state, pixels[0], clut_pixels, destination, palette) < 0)
      return -1;
  }
  gxm->ge_texture_cursor = next_cursor;
  gxm_format = native_texture_format(state->pixel_format);
  if (direct && strided_texture(state))
    result = sceGxmTextureInitLinearStrided(
        texture, destination, gxm_format, width, height,
        state->buffer_width[0] * direct_texel_bytes(state->pixel_format));
  else
    result = init_linear_texture(
        texture, destination, gxm_format, width, height, state->pixel_format,
        state->max_mip_level == 0u ? 0u :
                                     state->max_mip_level + 1u);
  if (result < 0 || (palette &&
      (result = sceGxmTextureSetPalette(texture, palette)) < 0) ||
      (!(direct && strided_texture(state)) &&
       (result = sceGxmTextureSetMinFilter(
           texture, (state->min_filter & 1u) ?
               SCE_GXM_TEXTURE_FILTER_LINEAR :
               SCE_GXM_TEXTURE_FILTER_POINT)) < 0) ||
      (state->max_mip_level != 0u &&
       (result = sceGxmTextureSetMipFilter(
            texture, state->min_filter >= 6u ?
                SCE_GXM_TEXTURE_MIP_FILTER_ENABLED :
                SCE_GXM_TEXTURE_MIP_FILTER_DISABLED)) < 0) ||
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
  if (state->max_mip_level != 0u && state->level_bias_16 != 0) {
    /* LOD AUTO and SLOPE both go through the sampler's own selection. */
    int bias = 31 + state->level_bias_16 / 2;
    bias = bias < 0 ? 0 : bias > 63 ? 63 : bias;
    sceGxmTextureSetLodBias(texture, (unsigned int)bias);
  }
  if (cacheable)
    texture_cache_store(gxm, state, texture, content_hash);
  return 0;
}
