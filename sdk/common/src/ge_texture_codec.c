#include <vitamips/ge_texture_codec.h>

#include <limits.h>
#include <stdint.h>
#include <string.h>

uint64_t vitamips_ge_texture_content_hash_seed(uint64_t seed,
                                               const void *data,
                                               uint32_t size)
{
  const uint8_t *bytes = data;
  uint64_t hash = seed;
  uint32_t index = 0u;

  if (!bytes && size != 0u)
    return 0u;
  /* One FNV-1a round per 8-byte lane instead of per byte: the revalidation
   * gate hashes complete texture sources on the frame path, where the
   * byte-at-a-time form costs a 64-bit multiply per byte -- milliseconds on
   * a 512x512 source. Weaker per-byte diffusion is irrelevant here: the
   * hash only answers "did these exact bytes change since last stage", and
   * any changed lane still changes the value. */
  for (; index + 8u <= size; index += 8u) {
    uint64_t lane;
    memcpy(&lane, bytes + index, sizeof(lane));
    hash ^= lane;
    hash *= UINT64_C(1099511628211);
  }
  for (; index < size; index++) {
    hash ^= bytes[index];
    hash *= UINT64_C(1099511628211);
  }
  return hash;
}

uint64_t vitamips_ge_texture_content_hash(const void *data, uint32_t size)
{
  return vitamips_ge_texture_content_hash_seed(
      UINT64_C(14695981039346656037), data, size);
}

int vitamips_ge_texture_descriptor_matches(
    const VitaMipsGeTextureState *cached,
    const VitaMipsGeTextureState *candidate)
{
  if (!cached || !candidate)
    return 0;
  /* flush_sequence PARTICIPATES in the match: TFLUSH is the PSP's own
   * cache-coherency contract, and titles are required to issue it after any
   * CPU write to texture memory a later draw will sample. Treating
   * flush_sequence as the texture-cache generation lets address+descriptor+
   * generation prove a cache entry's source bytes are unchanged with zero
   * content reads on the hit path -- the O(1) lookup this cache needs. A
   * conservative extra TFLUSH just costs one superfluous restage, never a
   * correctness bug, which is the accepted trade. (This reverses the
   * previous deliberate exclusion of flush_sequence; see
   * ARCHITECTURE_PERFORMANCE_REVIEW.md P2 "Texture cache hits still scan
   * and invalidate complete textures".) */
  return memcmp(cached, candidate, sizeof(*cached)) == 0;
}

int vitamips_ge_texture_descriptor_matches_ignoring_flush(
    const VitaMipsGeTextureState *cached,
    const VitaMipsGeTextureState *candidate)
{
  VitaMipsGeTextureState masked;

  if (!cached || !candidate)
    return 0;
  /* Same descriptor, any TFLUSH generation: the shape of a stale cache
   * entry that a conservative per-frame TFLUSH (gpSP) keeps invalidating.
   * The backend uses this to find the entry whose staged content can be
   * revalidated by hash instead of unconditionally re-decoded -- the strict
   * generation match above stays the only zero-content-read hit proof. */
  masked = *candidate;
  masked.flush_sequence = cached->flush_sequence;
  return memcmp(cached, &masked, sizeof(masked)) == 0;
}

int vitamips_ge_unswizzle_texture(const void *source, uint32_t source_stride,
                                  uint32_t height, void *destination,
                                  uint32_t destination_stride,
                                  uint32_t copied_bytes)
{
  const uint8_t *input = source;
  uint8_t *output = destination;
  uint32_t blocks_per_row;
  uint32_t row;
  uint32_t column;

  /* PSPSDK's reference swizzle_fast() stores 16-byte by 8-row tiles. */
  if (!input || !output || source_stride == 0u || height == 0u ||
      (source_stride & 15u) != 0u || (height & 7u) != 0u ||
      copied_bytes > source_stride || destination_stride < copied_bytes ||
      source_stride > UINT32_MAX / height ||
      destination_stride > UINT32_MAX / height)
    return -1;
  blocks_per_row = source_stride / 16u;
  for (row = 0u; row < height; row++) {
    memset(output + row * destination_stride, 0, destination_stride);
    for (column = 0u; column < copied_bytes; column++) {
      uint32_t block = (row / 8u) * blocks_per_row + column / 16u;
      uint32_t offset = block * 128u + (row & 7u) * 16u +
          (column & 15u);
      output[row * destination_stride + column] = input[offset];
    }
  }
  return 0;
}

int vitamips_ge_linear_mip_layout(const VitaMipsGeTextureState *state,
                                  uint32_t offsets[8], uint32_t strides[8],
                                  uint32_t *total_size)
{
  uint32_t base_width;
  uint32_t base_height;
  uint32_t total = 0u;
  uint32_t level;

  if (!state || !offsets || !strides || !total_size ||
      state->pixel_format > 3u || state->max_mip_level > 7u ||
      state->width[0] == 0u || state->height[0] == 0u)
    return -1;
  base_width = state->width[0];
  base_height = state->height[0];
  for (level = 0u; level <= state->max_mip_level; level++) {
    uint32_t expected_width = base_width >> level;
    uint32_t expected_height = base_height >> level;
    uint32_t storage_width;
    uint32_t size;
    if (expected_width == 0u)
      expected_width = 1u;
    if (expected_height == 0u)
      expected_height = 1u;
    if (state->width[level] != expected_width ||
        state->height[level] != expected_height)
      return -1;
    storage_width = expected_width < 8u ? 8u : expected_width;
    strides[level] = vitamips_ge_texture_row_bytes(
        storage_width, state->pixel_format);
    if (strides[level] == 0u ||
        strides[level] > UINT32_MAX / expected_height)
      return -1;
    size = strides[level] * expected_height;
    if (total > UINT32_MAX - size)
      return -1;
    offsets[level] = total;
    total += size;
  }
  *total_size = total;
  return 0;
}

uint32_t vitamips_ge_texture_row_bytes(uint32_t pixels, uint32_t format)
{
  if (format <= 2u || format == 6u)
    return pixels <= UINT32_MAX / 2u ? pixels * 2u : 0u;
  if (format == 3u || format == 7u)
    return pixels <= UINT32_MAX / 4u ? pixels * 4u : 0u;
  if (format == 4u)
    return pixels <= UINT32_MAX - 1u ? (pixels + 1u) / 2u : 0u;
  if (format == 5u)
    return pixels;
  if (format >= 8u && format <= 10u) {
    uint32_t blocks;
    uint32_t block_size = format == 8u ? 8u : 16u;
    if (pixels > UINT32_MAX - 3u)
      return 0u;
    blocks = (pixels + 3u) / 4u;
    return blocks <= UINT32_MAX / block_size ? blocks * block_size : 0u;
  }
  return 0u;
}

uint32_t vitamips_ge_texture_rows(uint32_t height, uint32_t format)
{
  if (format >= 8u && format <= 10u)
    return height <= UINT32_MAX - 3u ? (height + 3u) / 4u : 0u;
  return format <= 10u ? height : 0u;
}

uint32_t vitamips_ge_clut_index(uint32_t raw, uint32_t shift,
                               uint32_t mask, uint32_t start,
                               uint32_t clut_format)
{
  uint32_t wrap_mask = clut_format == 3u ? 0xffu : 0x1ffu;
  return (((raw >> shift) & mask) | (start << 4)) & wrap_mask;
}

static void reorder_dxt1_block(const uint8_t *source, uint8_t *destination)
{
  memcpy(destination, source + 4u, 4u);
  memcpy(destination + 4u, source, 4u);
}

int vitamips_ge_reorder_dxt(uint32_t format, const void *source,
                           uint32_t source_width, uint32_t width,
                           uint32_t height, void *destination,
                           uint32_t destination_size)
{
  const uint8_t *source_bytes = source;
  uint8_t *destination_bytes = destination;
  uint32_t source_stride;
  uint32_t destination_stride;
  uint32_t rows;
  uint32_t columns;
  uint32_t block_size;
  uint32_t tile_size;
  uint32_t tile_mask;
  uint32_t x_twiddle_mask;
  uint32_t y_twiddle_mask;
  uint32_t y_twiddle = 0u;
  uint32_t row;
  uint32_t column;

  if (!source || !destination || format < 8u || format > 10u ||
      source_width == 0u || width == 0u || height == 0u)
    return -1;
  source_stride = vitamips_ge_texture_row_bytes(source_width, format);
  destination_stride = vitamips_ge_texture_row_bytes(width, format);
  rows = vitamips_ge_texture_rows(height, format);
  block_size = format == 8u ? 8u : 16u;
  columns = destination_stride / block_size;
  if (source_stride == 0u || destination_stride == 0u || rows == 0u ||
      destination_stride > destination_size / rows)
    return -1;
  tile_size = columns < rows ? columns : rows;
  if ((tile_size & (tile_size - 1u)) != 0u)
    return -1;
  tile_mask = tile_size * tile_size - 1u;
  x_twiddle_mask = 0xaaaaaaaau | ~tile_mask;
  y_twiddle_mask = 0x55555555u | ~tile_mask;
  for (row = 0u; row < rows; row++) {
    uint32_t x_twiddle = 0u;
    for (column = 0u; column < destination_stride; column += block_size) {
      const uint8_t *input;
      uint32_t destination_block = x_twiddle + y_twiddle;
      uint8_t *output;
      if (destination_block >= columns * rows)
        return -1;
      output = destination_bytes + destination_block * block_size;
      if (column >= source_stride) {
        memset(output, 0, block_size);
        x_twiddle = (x_twiddle - x_twiddle_mask) & x_twiddle_mask;
        continue;
      }
      input = source_bytes + row * source_stride + column;
      if (format == 8u)
        reorder_dxt1_block(input, output);
      else if (format == 9u) {
        memcpy(output, input + 8u, 8u);
        reorder_dxt1_block(input, output + 8u);
      } else {
        output[0] = input[14];
        output[1] = input[15];
        memcpy(output + 2u, input + 8u, 6u);
        reorder_dxt1_block(input, output + 8u);
      }
      x_twiddle = (x_twiddle - x_twiddle_mask) & x_twiddle_mask;
    }
    y_twiddle = (y_twiddle - y_twiddle_mask) & y_twiddle_mask;
  }
  return 0;
}
