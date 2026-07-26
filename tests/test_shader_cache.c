#include <vitamips/shader_cache.h>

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

static const char kSource[] = "void main(float4 out p:POSITION){p=0;}";
static const char kOtherSource[] = "void main(float4 out p:POSITION){p=1;}";
static const uint8_t kProgram[] = {
  0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
  0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10,
  0x11, 0x12, 0x13
};
#define kAbi 0x1234u

static void test_entry_size(void)
{
  CHECK(vitamips_shader_cache_entry_size(0u) ==
        VITAMIPS_SHADER_CACHE_HEADER_SIZE);
  CHECK(vitamips_shader_cache_entry_size(sizeof(kProgram)) ==
        VITAMIPS_SHADER_CACHE_HEADER_SIZE + sizeof(kProgram));
  CHECK(vitamips_shader_cache_entry_size(
            VITAMIPS_SHADER_CACHE_MAX_PROGRAM_SIZE + 1u) == 0u);
}

static void test_round_trip(void)
{
  uint8_t buffer[VITAMIPS_SHADER_CACHE_HEADER_SIZE + sizeof(kProgram)];
  const void *program = NULL;
  uint32_t program_size = 0u;
  int written;

  written = vitamips_shader_cache_serialize(
      buffer, sizeof(buffer), kAbi, kSource, kProgram, sizeof(kProgram));
  CHECK(written == (int)sizeof(buffer));

  CHECK(vitamips_shader_cache_parse(buffer, sizeof(buffer), kAbi, kSource,
                                    &program, &program_size) ==
        VITAMIPS_SHADER_CACHE_OK);
  CHECK(program_size == sizeof(kProgram));
  CHECK(program != NULL &&
        memcmp(program, kProgram, sizeof(kProgram)) == 0);
}

static void test_serialize_rejects_small_buffer(void)
{
  uint8_t buffer[VITAMIPS_SHADER_CACHE_HEADER_SIZE + sizeof(kProgram)];
  int written = vitamips_shader_cache_serialize(
      buffer, sizeof(buffer) - 1u, kAbi, kSource, kProgram,
      sizeof(kProgram));
  CHECK(written == VITAMIPS_SHADER_CACHE_ERR_BUFFER);
}

static void test_serialize_rejects_bad_args(void)
{
  uint8_t buffer[VITAMIPS_SHADER_CACHE_HEADER_SIZE + sizeof(kProgram)];
  CHECK(vitamips_shader_cache_serialize(
            NULL, sizeof(buffer), kAbi, kSource, kProgram,
            sizeof(kProgram)) == VITAMIPS_SHADER_CACHE_ERR_ARGS);
  CHECK(vitamips_shader_cache_serialize(
            buffer, sizeof(buffer), kAbi, NULL, kProgram,
            sizeof(kProgram)) == VITAMIPS_SHADER_CACHE_ERR_ARGS);
  CHECK(vitamips_shader_cache_serialize(
            buffer, sizeof(buffer), kAbi, kSource, NULL,
            sizeof(kProgram)) == VITAMIPS_SHADER_CACHE_ERR_ARGS);
}

static void test_parse_rejects_bad_args(void)
{
  uint8_t buffer[VITAMIPS_SHADER_CACHE_HEADER_SIZE + sizeof(kProgram)];
  const void *program = NULL;
  uint32_t program_size = 0u;

  CHECK(vitamips_shader_cache_serialize(
            buffer, sizeof(buffer), kAbi, kSource, kProgram,
            sizeof(kProgram)) == (int)sizeof(buffer));
  CHECK(vitamips_shader_cache_parse(NULL, sizeof(buffer), kAbi, kSource,
                                    &program, &program_size) ==
        VITAMIPS_SHADER_CACHE_ERR_ARGS);
  CHECK(vitamips_shader_cache_parse(buffer, sizeof(buffer), kAbi, NULL,
                                    &program, &program_size) ==
        VITAMIPS_SHADER_CACHE_ERR_ARGS);
  CHECK(vitamips_shader_cache_parse(buffer, sizeof(buffer), kAbi, kSource,
                                    NULL, &program_size) ==
        VITAMIPS_SHADER_CACHE_ERR_ARGS);
  CHECK(vitamips_shader_cache_parse(buffer, sizeof(buffer), kAbi, kSource,
                                    &program, NULL) ==
        VITAMIPS_SHADER_CACHE_ERR_ARGS);
}

static void test_parse_rejects_tampered_magic(void)
{
  uint8_t buffer[VITAMIPS_SHADER_CACHE_HEADER_SIZE + sizeof(kProgram)];
  const void *program = NULL;
  uint32_t program_size = 0u;

  CHECK(vitamips_shader_cache_serialize(
            buffer, sizeof(buffer), kAbi, kSource, kProgram,
            sizeof(kProgram)) == (int)sizeof(buffer));
  buffer[0] ^= 0xffu;
  CHECK(vitamips_shader_cache_parse(buffer, sizeof(buffer), kAbi, kSource,
                                    &program, &program_size) ==
        VITAMIPS_SHADER_CACHE_ERR_MAGIC);
}

static void test_parse_rejects_tampered_version(void)
{
  uint8_t buffer[VITAMIPS_SHADER_CACHE_HEADER_SIZE + sizeof(kProgram)];
  const void *program = NULL;
  uint32_t program_size = 0u;
  uint32_t bad_version = VITAMIPS_SHADER_CACHE_FORMAT_VERSION + 1u;

  CHECK(vitamips_shader_cache_serialize(
            buffer, sizeof(buffer), kAbi, kSource, kProgram,
            sizeof(kProgram)) == (int)sizeof(buffer));
  memcpy(buffer + 4, &bad_version, sizeof(bad_version));
  CHECK(vitamips_shader_cache_parse(buffer, sizeof(buffer), kAbi, kSource,
                                    &program, &program_size) ==
        VITAMIPS_SHADER_CACHE_ERR_VERSION);
}

static void test_parse_rejects_wrong_abi(void)
{
  uint8_t buffer[VITAMIPS_SHADER_CACHE_HEADER_SIZE + sizeof(kProgram)];
  const void *program = NULL;
  uint32_t program_size = 0u;

  CHECK(vitamips_shader_cache_serialize(
            buffer, sizeof(buffer), kAbi, kSource, kProgram,
            sizeof(kProgram)) == (int)sizeof(buffer));
  CHECK(vitamips_shader_cache_parse(buffer, sizeof(buffer), kAbi + 1u,
                                    kSource, &program, &program_size) ==
        VITAMIPS_SHADER_CACHE_ERR_ABI);
}

static void test_parse_rejects_wrong_source(void)
{
  uint8_t buffer[VITAMIPS_SHADER_CACHE_HEADER_SIZE + sizeof(kProgram)];
  const void *program = NULL;
  uint32_t program_size = 0u;

  CHECK(vitamips_shader_cache_serialize(
            buffer, sizeof(buffer), kAbi, kSource, kProgram,
            sizeof(kProgram)) == (int)sizeof(buffer));
  CHECK(vitamips_shader_cache_parse(buffer, sizeof(buffer), kAbi,
                                    kOtherSource, &program,
                                    &program_size) ==
        VITAMIPS_SHADER_CACHE_ERR_SOURCE_HASH);
}

static void test_parse_rejects_truncated_buffer(void)
{
  uint8_t buffer[VITAMIPS_SHADER_CACHE_HEADER_SIZE + sizeof(kProgram)];
  const void *program = NULL;
  uint32_t program_size = 0u;
  int written;

  written = vitamips_shader_cache_serialize(
      buffer, sizeof(buffer), kAbi, kSource, kProgram, sizeof(kProgram));
  CHECK(written == (int)sizeof(buffer));
  CHECK(vitamips_shader_cache_parse(buffer, (uint32_t)written - 1u, kAbi,
                                    kSource, &program, &program_size) ==
        VITAMIPS_SHADER_CACHE_ERR_BUFFER);
  /* Even a buffer too short to hold a full header must be rejected, not
     read out of bounds. */
  CHECK(vitamips_shader_cache_parse(
            buffer, VITAMIPS_SHADER_CACHE_HEADER_SIZE - 1u, kAbi, kSource,
            &program, &program_size) == VITAMIPS_SHADER_CACHE_ERR_BUFFER);
}

static void test_parse_rejects_corrupted_payload_byte(void)
{
  uint8_t buffer[VITAMIPS_SHADER_CACHE_HEADER_SIZE + sizeof(kProgram)];
  const void *program = NULL;
  uint32_t program_size = 0u;

  CHECK(vitamips_shader_cache_serialize(
            buffer, sizeof(buffer), kAbi, kSource, kProgram,
            sizeof(kProgram)) == (int)sizeof(buffer));
  buffer[VITAMIPS_SHADER_CACHE_HEADER_SIZE] ^= 0xffu;
  CHECK(vitamips_shader_cache_parse(buffer, sizeof(buffer), kAbi, kSource,
                                    &program, &program_size) ==
        VITAMIPS_SHADER_CACHE_ERR_CHECKSUM);
}

int main(void)
{
  test_entry_size();
  test_round_trip();
  test_serialize_rejects_small_buffer();
  test_serialize_rejects_bad_args();
  test_parse_rejects_bad_args();
  test_parse_rejects_tampered_magic();
  test_parse_rejects_tampered_version();
  test_parse_rejects_wrong_abi();
  test_parse_rejects_wrong_source();
  test_parse_rejects_truncated_buffer();
  test_parse_rejects_corrupted_payload_byte();
  if (failures != 0)
    return 1;
  puts("shader cache tests passed");
  return 0;
}
