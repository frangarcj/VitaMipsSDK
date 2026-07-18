#ifndef VITAMIPS_POWER_PROTOCOL_H
#define VITAMIPS_POWER_PROTOCOL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VITAMIPS_POWER_DESCRIPTOR_SIZE  0x80u
#define VITAMIPS_POWER_DESCRIPTOR_FLAGS 0x06060110u

/* Exact 0x80-byte record built by pcff kermit_power before publishing the
   signed descriptor|1 value at 0xBFC001FC. The opaque words remain zero for
   VitaMips; the real callback explicitly accepts a null callback argument. */
typedef struct VitaMipsPowerDescriptor {
  uint32_t size;
  uint32_t flags;
  uint32_t reserved_08[10];
  uint32_t callback;
  uint32_t callback_argument;
  uint32_t reserved_38[18];
} VitaMipsPowerDescriptor;

void vitamips_power_descriptor_init(VitaMipsPowerDescriptor *descriptor,
                                    uint32_t callback,
                                    uint32_t callback_argument);

/* Reproduce kermit_power's two SHA-1 passes and fuse-ID XOR. descriptor_bit
   is the MIPS callback descriptor address with bit zero already set. */
uint32_t vitamips_power_descriptor_encode(uint32_t descriptor_bit,
                                          uint32_t fuse_word0,
                                          uint32_t fuse_word1);

#ifdef __cplusplus
}
#endif

#endif
