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

int main(void)
{
  test_layout();
  test_clut_index();
  test_dxt1();
  test_dxt1_swizzled_blocks();
  test_dxt3();
  test_dxt5_and_stride();
  if (failures != 0)
    return 1;
  puts("GE texture codec tests passed");
  return 0;
}
