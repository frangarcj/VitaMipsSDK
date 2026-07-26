#include <vitamips/ge_texture_codec.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition) do {                                                \
  if (!(condition)) {                                                       \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);    \
    failures++;                                                             \
  }                                                                         \
} while (0)

static void test_layout(void)
{
  CHECK(vitamips_ge_texture_row_bytes(7u, 0u) == 14u);
  CHECK(vitamips_ge_texture_row_bytes(7u, 3u) == 28u);
  CHECK(vitamips_ge_texture_row_bytes(7u, 4u) == 4u);
  CHECK(vitamips_ge_texture_row_bytes(7u, 5u) == 7u);
  CHECK(vitamips_ge_texture_row_bytes(7u, 6u) == 14u);
  CHECK(vitamips_ge_texture_row_bytes(7u, 7u) == 28u);
  CHECK(vitamips_ge_texture_row_bytes(7u, 8u) == 16u);
  CHECK(vitamips_ge_texture_row_bytes(7u, 9u) == 32u);
  CHECK(vitamips_ge_texture_row_bytes(7u, 10u) == 32u);
  CHECK(vitamips_ge_texture_row_bytes(7u, 11u) == 0u);
  CHECK(vitamips_ge_texture_rows(7u, 7u) == 7u);
  CHECK(vitamips_ge_texture_rows(7u, 8u) == 2u);
}

static void test_clut_index(void)
{
  CHECK(vitamips_ge_clut_index(0x1234u, 4u, 0xffu, 0u, 3u) ==
        0x23u);
  CHECK(vitamips_ge_clut_index(0x1234u, 4u, 0xffu, 1u, 3u) ==
        0x33u);
  CHECK(vitamips_ge_clut_index(0x01ffu, 0u, 0xffu, 16u, 0u) ==
        0x1ffu);
  CHECK(vitamips_ge_clut_index(0x01ffu, 0u, 0xffu, 16u, 3u) ==
        0xffu);
}

static void test_dxt1(void)
{
  static const uint8_t source[8] = {0, 1, 2, 3, 4, 5, 6, 7};
  static const uint8_t expected[8] = {4, 5, 6, 7, 0, 1, 2, 3};
  uint8_t output[8];

  CHECK(vitamips_ge_reorder_dxt(
            8u, source, 4u, 4u, 4u, output, sizeof(output)) == 0);
  CHECK(memcmp(output, expected, sizeof(output)) == 0);
}

static void test_dxt1_swizzled_blocks(void)
{
  static const uint8_t source[32] = {
    0, 1, 2, 3, 4, 5, 6, 7,
    10, 11, 12, 13, 14, 15, 16, 17,
    20, 21, 22, 23, 24, 25, 26, 27,
    30, 31, 32, 33, 34, 35, 36, 37
  };
  static const uint8_t expected[32] = {
    4, 5, 6, 7, 0, 1, 2, 3,
    24, 25, 26, 27, 20, 21, 22, 23,
    14, 15, 16, 17, 10, 11, 12, 13,
    34, 35, 36, 37, 30, 31, 32, 33
  };
  uint8_t output[32];

  CHECK(vitamips_ge_reorder_dxt(
            8u, source, 8u, 8u, 8u, output, sizeof(output)) == 0);
  CHECK(memcmp(output, expected, sizeof(output)) == 0);
}

static void test_dxt3(void)
{
  static const uint8_t source[16] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
  };
  static const uint8_t expected[16] = {
    8, 9, 10, 11, 12, 13, 14, 15, 4, 5, 6, 7, 0, 1, 2, 3
  };
  uint8_t output[16];

  CHECK(vitamips_ge_reorder_dxt(
            9u, source, 4u, 4u, 4u, output, sizeof(output)) == 0);
  CHECK(memcmp(output, expected, sizeof(output)) == 0);
}

static void test_dxt5_and_stride(void)
{
  static const uint8_t source[32] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
    16, 17, 18, 19, 20, 21, 22, 23,
    24, 25, 26, 27, 28, 29, 30, 31
  };
  static const uint8_t expected[16] = {
    14, 15, 8, 9, 10, 11, 12, 13, 4, 5, 6, 7, 0, 1, 2, 3
  };
  uint8_t output[16];

  CHECK(vitamips_ge_reorder_dxt(
            10u, source, 8u, 4u, 4u, output, sizeof(output)) == 0);
  CHECK(memcmp(output, expected, sizeof(output)) == 0);
  CHECK(vitamips_ge_reorder_dxt(
            10u, source, 8u, 4u, 4u, output, sizeof(output) - 1u) < 0);
}

/* Semantic flip (see ARCHITECTURE_PERFORMANCE_REVIEW.md P2 "Texture cache
 * hits still scan and invalidate complete textures"): flush_sequence used to
 * be masked out of the comparison because TFLUSH was treated as pure
 * cache-coherency noise, so the cache had to fall back to hashing every
 * source byte on every draw to know whether a hit was still valid. That is
 * the expensive path this change removes. PSP titles are already required
 * to issue TFLUSH after any CPU write to a texture a draw will sample, so a
 * PSP-faithful cache can trust TFLUSH as its generation counter instead:
 * same address + same descriptor + same flush_sequence means the source
 * bytes are provably unchanged, with zero content reads needed to prove it.
 * A title that TFLUSHes more conservatively than strictly necessary just
 * costs one extra restage per superfluous flush, never a correctness bug --
 * the accepted trade described in the review. flush_sequence therefore now
 * PARTICIPATES in the match instead of being zeroed out first. */
static void test_texture_cache_key(void)
{
  VitaMipsGeTextureState cached;
  VitaMipsGeTextureState candidate;
  uint8_t pixels[4] = {1u, 2u, 3u, 4u};
  uint64_t original_hash;

  memset(&cached, 0, sizeof(cached));
  cached.address[0] = 0x08700000u;
  cached.buffer_width[0] = 8u;
  cached.width[0] = 8u;
  cached.height[0] = 8u;
  cached.pixel_format = 8u;
  cached.flush_sequence = 3u;
  candidate = cached;
  CHECK(vitamips_ge_texture_descriptor_matches(&cached, &candidate));
  candidate.flush_sequence++;
  CHECK(!vitamips_ge_texture_descriptor_matches(&cached, &candidate));
  candidate = cached;
  candidate.address[0] += 64u;
  CHECK(!vitamips_ge_texture_descriptor_matches(&cached, &candidate));
  candidate = cached;
  candidate.min_filter = 1u;
  CHECK(!vitamips_ge_texture_descriptor_matches(&cached, &candidate));
  candidate = cached;
  candidate.clut_mask = 0x7fu;
  CHECK(!vitamips_ge_texture_descriptor_matches(&cached, &candidate));
  CHECK(!vitamips_ge_texture_descriptor_matches(NULL, &candidate));

  original_hash = vitamips_ge_texture_content_hash(pixels, sizeof(pixels));
  CHECK(original_hash != 0u);
  CHECK(original_hash ==
        vitamips_ge_texture_content_hash(pixels, sizeof(pixels)));
  pixels[2] ^= 1u;
  CHECK(original_hash !=
        vitamips_ge_texture_content_hash(pixels, sizeof(pixels)));
  CHECK(vitamips_ge_texture_content_hash(NULL, 1u) == 0u);
}

/* The revalidation key: identical descriptor with ONLY flush_sequence
 * differing. This is the "same texture, newer TFLUSH generation" shape a
 * per-frame-TFLUSH title (gpSP) produces for every draw; the backend uses
 * it to find the stale entry whose content can be compared by hash instead
 * of unconditionally restaged. Any other field difference is a genuinely
 * different texture and must NOT match. */
static void test_texture_cache_generation_stale_key(void)
{
  VitaMipsGeTextureState cached;
  VitaMipsGeTextureState candidate;

  memset(&cached, 0, sizeof(cached));
  cached.address[0] = 0x08700000u;
  cached.buffer_width[0] = 8u;
  cached.width[0] = 8u;
  cached.height[0] = 8u;
  cached.pixel_format = 5u;
  cached.clut_blocks = 8u;
  cached.flush_sequence = 3u;
  candidate = cached;
  CHECK(vitamips_ge_texture_descriptor_matches_ignoring_flush(
      &cached, &candidate));
  candidate.flush_sequence = cached.flush_sequence + 7u;
  CHECK(vitamips_ge_texture_descriptor_matches_ignoring_flush(
      &cached, &candidate));
  candidate.address[0] += 64u;
  CHECK(!vitamips_ge_texture_descriptor_matches_ignoring_flush(
      &cached, &candidate));
  candidate = cached;
  candidate.flush_sequence++;
  candidate.clut_mask = 0x7fu;
  CHECK(!vitamips_ge_texture_descriptor_matches_ignoring_flush(
      &cached, &candidate));
  CHECK(!vitamips_ge_texture_descriptor_matches_ignoring_flush(
      NULL, &candidate));
  CHECK(!vitamips_ge_texture_descriptor_matches_ignoring_flush(
      &cached, NULL));
}

/* The seeded hash must chain deterministically (same pieces in the same
 * order give the same value) and stay sensitive to every byte, including
 * the sub-8-byte tail the word-at-a-time fast path handles separately. */
static void test_content_hash_seeded_chain(void)
{
  uint8_t first[13];
  uint8_t second[9];
  uint64_t chained;
  uint32_t index;

  for (index = 0u; index < sizeof(first); index++)
    first[index] = (uint8_t)(index * 3u + 1u);
  for (index = 0u; index < sizeof(second); index++)
    second[index] = (uint8_t)(0x40u + index);

  chained = vitamips_ge_texture_content_hash_seed(
      vitamips_ge_texture_content_hash(first, sizeof(first)),
      second, sizeof(second));
  CHECK(chained != 0u);
  CHECK(chained == vitamips_ge_texture_content_hash_seed(
      vitamips_ge_texture_content_hash(first, sizeof(first)),
      second, sizeof(second)));
  /* Word-path byte (inside the first 8-byte lane). */
  first[2] ^= 1u;
  CHECK(chained != vitamips_ge_texture_content_hash_seed(
      vitamips_ge_texture_content_hash(first, sizeof(first)),
      second, sizeof(second)));
  first[2] ^= 1u;
  /* Tail byte (past the last full 8-byte lane). */
  first[12] ^= 1u;
  CHECK(chained != vitamips_ge_texture_content_hash_seed(
      vitamips_ge_texture_content_hash(first, sizeof(first)),
      second, sizeof(second)));
  first[12] ^= 1u;
  /* Second chunk sensitivity. */
  second[8] ^= 1u;
  CHECK(chained != vitamips_ge_texture_content_hash_seed(
      vitamips_ge_texture_content_hash(first, sizeof(first)),
      second, sizeof(second)));
  second[8] ^= 1u;
  /* Empty continuation is the identity; NULL with a size is rejected. */
  CHECK(vitamips_ge_texture_content_hash_seed(chained, second, 0u) ==
        chained);
  CHECK(vitamips_ge_texture_content_hash_seed(chained, NULL, 1u) == 0u);
}

/* Models the generation lifecycle a real texture cache entry goes through:
 * stage once per TFLUSH generation, hit on every later draw within that
 * generation, and restage exactly once when TFLUSH bumps the generation. */
static void test_texture_cache_generation_lifecycle(void)
{
  VitaMipsGeTextureState entry;
  VitaMipsGeTextureState draw;

  memset(&entry, 0, sizeof(entry));
  entry.address[0] = 0x09000000u;
  entry.buffer_width[0] = 16u;
  entry.width[0] = 16u;
  entry.height[0] = 16u;
  entry.pixel_format = 3u;
  entry.flush_sequence = 5u;

  /* Same generation: repeated draws are cache hits, no restage. */
  draw = entry;
  CHECK(vitamips_ge_texture_descriptor_matches(&entry, &draw));
  draw = entry;
  CHECK(vitamips_ge_texture_descriptor_matches(&entry, &draw));

  /* TFLUSH bumps the generation: the very next draw must miss exactly
   * once, signalling exactly one required restage. */
  draw.flush_sequence = entry.flush_sequence + 1u;
  CHECK(!vitamips_ge_texture_descriptor_matches(&entry, &draw));

  /* Restage: the cache entry adopts the new generation, and subsequent
   * draws within it hit again. */
  entry = draw;
  draw = entry;
  CHECK(vitamips_ge_texture_descriptor_matches(&entry, &draw));
}

static void test_pspsdk_swizzle_layout(void)
{
  uint8_t linear[256];
  uint8_t swizzled[256];
  uint8_t output[256];
  uint8_t cropped[160];
  uint32_t block_x;
  uint32_t row;
  uint32_t index = 0u;

  for (row = 0u; row < sizeof(linear); row++)
    linear[row] = (uint8_t)(row ^ (row >> 3));
  /* Same traversal as PSPSDK samples/gu/blit/swizzle_fast, deliberately
   * expressed as block copies rather than the inverse offset formula. */
  for (block_x = 0u; block_x < 2u; block_x++) {
    for (row = 0u; row < 8u; row++) {
      memcpy(swizzled + index, linear + row * 32u + block_x * 16u, 16u);
      index += 16u;
    }
  }
  CHECK(vitamips_ge_unswizzle_texture(
            swizzled, 32u, 8u, output, 32u, 32u) == 0);
  CHECK(memcmp(output, linear, sizeof(output)) == 0);
  CHECK(vitamips_ge_unswizzle_texture(
            swizzled, 32u, 8u, cropped, 20u, 20u) == 0);
  for (row = 0u; row < 8u; row++)
    CHECK(memcmp(cropped + row * 20u, linear + row * 32u, 20u) == 0);
  CHECK(vitamips_ge_unswizzle_texture(
            swizzled, 15u, 8u, output, 32u, 15u) < 0);
  CHECK(vitamips_ge_unswizzle_texture(
            swizzled, 32u, 7u, output, 32u, 32u) < 0);
  CHECK(vitamips_ge_unswizzle_texture(
            swizzled, 32u, 8u, output, 31u, 32u) < 0);
}

static void test_linear_mip_layout(void)
{
  VitaMipsGeTextureState state;
  uint32_t offsets[8];
  uint32_t strides[8];
  uint32_t size;

  memset(&state, 0, sizeof(state));
  state.pixel_format = 3u;
  state.max_mip_level = 1u;
  state.width[0] = state.height[0] = 64u;
  state.width[1] = state.height[1] = 32u;
  CHECK(vitamips_ge_linear_mip_layout(
            &state, offsets, strides, &size) == 0);
  CHECK(offsets[0] == 0u && strides[0] == 256u);
  CHECK(offsets[1] == 16384u && strides[1] == 128u);
  CHECK(size == 20480u);

  state.width[0] = state.height[0] = 8u;
  state.width[1] = state.height[1] = 4u;
  CHECK(vitamips_ge_linear_mip_layout(
            &state, offsets, strides, &size) == 0);
  CHECK(offsets[0] == 0u && strides[0] == 32u);
  CHECK(offsets[1] == 256u && strides[1] == 32u && size == 384u);
  state.width[1] = 3u;
  CHECK(vitamips_ge_linear_mip_layout(
            &state, offsets, strides, &size) < 0);
  state.width[1] = 4u;
  state.pixel_format = 4u;
  CHECK(vitamips_ge_linear_mip_layout(
            &state, offsets, strides, &size) < 0);
}

int main(void)
{
  test_layout();
  test_clut_index();
  test_dxt1();
  test_dxt1_swizzled_blocks();
  test_dxt3();
  test_dxt5_and_stride();
  test_texture_cache_key();
  test_texture_cache_generation_stale_key();
  test_content_hash_seeded_chain();
  test_texture_cache_generation_lifecycle();
  test_pspsdk_swizzle_layout();
  test_linear_mip_layout();
  if (failures != 0)
    return 1;
  puts("GE texture codec tests passed");
  return 0;
}
