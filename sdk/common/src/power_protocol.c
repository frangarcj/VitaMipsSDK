#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <vitamips/power_protocol.h>

typedef struct VitaMipsSha1 {
  uint32_t state[5];
  uint32_t used;
  uint8_t block[64];
} VitaMipsSha1;

typedef char VitaMipsPowerDescriptorSizeCheck[
    sizeof(VitaMipsPowerDescriptor) == VITAMIPS_POWER_DESCRIPTOR_SIZE ? 1 : -1];

static uint32_t rotate_left(uint32_t value, unsigned shift)
{
  return (value << shift) | (value >> (32u - shift));
}

static uint32_t load_le32(const uint8_t *bytes)
{
  return (uint32_t)bytes[0] |
         ((uint32_t)bytes[1] << 8) |
         ((uint32_t)bytes[2] << 16) |
         ((uint32_t)bytes[3] << 24);
}

static void store_le32(uint8_t *bytes, uint32_t value)
{
  bytes[0] = (uint8_t)value;
  bytes[1] = (uint8_t)(value >> 8);
  bytes[2] = (uint8_t)(value >> 16);
  bytes[3] = (uint8_t)(value >> 24);
}

static void sha1_transform(VitaMipsSha1 *context, const uint8_t *data)
{
  uint32_t words[80];
  uint32_t a;
  uint32_t b;
  uint32_t c;
  uint32_t d;
  uint32_t e;
  unsigned i;

  for (i = 0; i < 16; i++) {
    words[i] = ((uint32_t)data[i * 4] << 24) |
               ((uint32_t)data[i * 4 + 1] << 16) |
               ((uint32_t)data[i * 4 + 2] << 8) |
               (uint32_t)data[i * 4 + 3];
  }
  for (; i < 80; i++) {
    words[i] = rotate_left(words[i - 3] ^ words[i - 8] ^
                           words[i - 14] ^ words[i - 16], 1);
  }

  a = context->state[0];
  b = context->state[1];
  c = context->state[2];
  d = context->state[3];
  e = context->state[4];
  for (i = 0; i < 80; i++) {
    uint32_t f;
    uint32_t k;
    uint32_t next;
    if (i < 20) {
      f = (b & c) | (~b & d);
      k = 0x5a827999u;
    } else if (i < 40) {
      f = b ^ c ^ d;
      k = 0x6ed9eba1u;
    } else if (i < 60) {
      f = (b & c) | (b & d) | (c & d);
      k = 0x8f1bbcdcu;
    } else {
      f = b ^ c ^ d;
      k = 0xca62c1d6u;
    }
    next = rotate_left(a, 5) + f + e + k + words[i];
    e = d;
    d = c;
    c = rotate_left(b, 30);
    b = a;
    a = next;
  }
  context->state[0] += a;
  context->state[1] += b;
  context->state[2] += c;
  context->state[3] += d;
  context->state[4] += e;
}

static void sha1(const void *input, size_t size, uint8_t output[20])
{
  VitaMipsSha1 context = {
      {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u, 0xc3d2e1f0u},
      0, {0}};
  const uint8_t *bytes = (const uint8_t *)input;
  uint64_t bit_count = (uint64_t)size * 8u;
  unsigned i;

  while (size--) {
    context.block[context.used++] = *bytes++;
    if (context.used == sizeof(context.block)) {
      sha1_transform(&context, context.block);
      context.used = 0;
    }
  }
  context.block[context.used++] = 0x80u;
  if (context.used > 56u) {
    while (context.used < sizeof(context.block))
      context.block[context.used++] = 0;
    sha1_transform(&context, context.block);
    context.used = 0;
  }
  while (context.used < 56u)
    context.block[context.used++] = 0;
  for (i = 0; i < 8; i++)
    context.block[63u - i] = (uint8_t)(bit_count >> (i * 8));
  sha1_transform(&context, context.block);
  for (i = 0; i < 20; i++)
    output[i] = (uint8_t)(context.state[i / 4] >>
                          (24u - (i & 3u) * 8u));
}

void vitamips_power_descriptor_init(VitaMipsPowerDescriptor *descriptor,
                                    uint32_t callback,
                                    uint32_t callback_argument)
{
  if (!descriptor)
    return;
  memset(descriptor, 0, sizeof(*descriptor));
  descriptor->size = VITAMIPS_POWER_DESCRIPTOR_SIZE;
  descriptor->flags = VITAMIPS_POWER_DESCRIPTOR_FLAGS;
  descriptor->callback = callback;
  descriptor->callback_argument = callback_argument;
}

uint32_t vitamips_power_descriptor_encode(uint32_t descriptor_bit,
                                          uint32_t fuse_word0,
                                          uint32_t fuse_word1)
{
  static const uint8_t seed[8] = {
      0x12, 0x34, 0x56, 0x78, 0x9a, 0x00, 0xde, 0xf0};
  uint8_t digest[20];
  uint32_t encoded = descriptor_bit;
  unsigned i;

  sha1(seed, sizeof(seed), digest);
  store_le32(digest, load_le32(digest) ^ fuse_word0);
  store_le32(digest + 4, load_le32(digest + 4) ^ fuse_word1);
  sha1(digest, sizeof(digest), digest);
  for (i = 0; i < 5; i++)
    encoded ^= load_le32(digest + i * 4);
  return encoded;
}
