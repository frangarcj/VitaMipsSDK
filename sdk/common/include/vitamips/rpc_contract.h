#ifndef VITAMIPS_RPC_CONTRACT_H
#define VITAMIPS_RPC_CONTRACT_H

#include <stdint.h>
#include <vitamips/ge.h>
#include <vitamips/rpc.h>

#define VITAMIPS_CDRAM_PSP_BASE 0x08000000u
#define VITAMIPS_CDRAM_SIZE     0x00800000u
/* Guest RAM the ARM and GPU can reach, beyond the 8 MiB shared contract above.
   sceCompatAllocCdramWithHole backs all 64 MiB for the Allegrex, but maps it on
   the ARM as two blocks at the same offsets, with these 16 MiB left out (read on
   hardware 2026-11-01). Crossing 0x0c000000 hangs the Allegrex bus. */
#define VITAMIPS_GUEST_RAM_SIZE    0x04000000u
#define VITAMIPS_GUEST_HOLE_OFFSET 0x02000000u
#define VITAMIPS_GUEST_HOLE_SIZE   0x01000000u

enum VitaMipsExtraValidation {
  VITAMIPS_EXTRA_VALID = 0,
  VITAMIPS_EXTRA_BAD_RANGE,
  VITAMIPS_EXTRA_BAD_WIRE_SIZE,
  VITAMIPS_EXTRA_BAD_MAGIC,
  VITAMIPS_EXTRA_BAD_VERSION,
  VITAMIPS_EXTRA_BAD_PACKET_SIZE,
  VITAMIPS_EXTRA_BAD_SEQUENCE
};

/* Sony pspemu routing policy, not a SceCompat provider restriction. */
static inline unsigned vitamips_channel_for_mode(unsigned mode)
{
  return mode == 5u ? 1u : mode == 6u ? 2u : 0u;
}

static inline int vitamips_command_supported(uint32_t command)
{
  return command == VITAMIPS_RPC_PING ||
         command == VITAMIPS_RPC_DRAW_GXM ||
         command == VITAMIPS_RPC_DRAW_LIST ||
         command == VITAMIPS_RPC_AUDIO_PROBE ||
         command == VITAMIPS_RPC_ME_EXEC ||
         command == VITAMIPS_GE_SUBMIT ||
         command == VITAMIPS_RPC_EXTRA_DRAW;
}

static inline int vitamips_request_is_sequenced(uint32_t command)
{
  return command == VITAMIPS_RPC_DRAW_GXM ||
         command == VITAMIPS_RPC_DRAW_LIST ||
         command == VITAMIPS_GE_SUBMIT ||
         command == VITAMIPS_RPC_EXTRA_DRAW;
}

static inline uint32_t
vitamips_request_sequence(const VitaMipsKermitRequest *request)
{
  if (request->command == VITAMIPS_RPC_ME_EXEC)
    return (uint32_t)request->args[6];
  if (request->command == VITAMIPS_RPC_AUDIO_PROBE)
    return (uint32_t)request->args[3];
  return (uint32_t)(request->args[0] >> 32);
}

static inline uint64_t vitamips_extra_metadata(uint32_t offset, uint32_t size)
{
  return ((uint64_t)size << 32) | offset;
}

static inline int vitamips_cdram_range_valid(uint32_t offset, uint32_t size)
{
  return size <= VITAMIPS_CDRAM_SIZE &&
         offset <= VITAMIPS_CDRAM_SIZE - size;
}

static inline int
vitamips_request_token_offset(int token, uint32_t *offset)
{
  uint32_t address = ((uint32_t)token << 1) & 0x1fffffffu;
  if (address < VITAMIPS_CDRAM_PSP_BASE ||
      address >= VITAMIPS_CDRAM_PSP_BASE + VITAMIPS_CDRAM_SIZE)
    return 0;
  *offset = address - VITAMIPS_CDRAM_PSP_BASE;
  return 1;
}

static inline int
vitamips_mips_cdram_offset(uint32_t address, uint32_t size, uint32_t *offset)
{
  uint32_t physical = address & 0x1fffffffu;
  if (physical < VITAMIPS_CDRAM_PSP_BASE ||
      size > VITAMIPS_CDRAM_SIZE ||
      physical > VITAMIPS_CDRAM_PSP_BASE + VITAMIPS_CDRAM_SIZE - size)
    return 0;
  *offset = physical - VITAMIPS_CDRAM_PSP_BASE;
  return 1;
}

/* A guest address the ARM can read, for data the GE consumes by pointer. The
   8 MiB contract above keeps bounding RPC buffers and tokens. */
static inline int
vitamips_guest_ram_offset(uint32_t address, uint32_t size, uint32_t *offset)
{
  uint32_t physical = vitamips_ge_edram_address(address) & 0x1fffffffu;
  uint32_t start;
  if (physical < VITAMIPS_CDRAM_PSP_BASE ||
      physical - VITAMIPS_CDRAM_PSP_BASE > VITAMIPS_GUEST_RAM_SIZE ||
      size > VITAMIPS_GUEST_RAM_SIZE ||
      physical - VITAMIPS_CDRAM_PSP_BASE > VITAMIPS_GUEST_RAM_SIZE - size)
    return 0;
  start = physical - VITAMIPS_CDRAM_PSP_BASE;
  if (start + size > VITAMIPS_GUEST_HOLE_OFFSET &&
      start < VITAMIPS_GUEST_HOLE_OFFSET + VITAMIPS_GUEST_HOLE_SIZE)
    return 0;
  *offset = start;
  return 1;
}

/* Bytes readable from a guest RAM offset before its ARM block ends. */
static inline uint32_t vitamips_guest_ram_span(uint32_t offset)
{
  return (offset < VITAMIPS_GUEST_HOLE_OFFSET ?
              VITAMIPS_GUEST_HOLE_OFFSET : VITAMIPS_GUEST_RAM_SIZE) - offset;
}

static inline enum VitaMipsExtraValidation
vitamips_validate_extra(const VitaMipsExtraDraw *draw, uint32_t offset,
                        uint32_t wire_size, uint32_t request_sequence)
{
  if (!vitamips_cdram_range_valid(offset, wire_size))
    return VITAMIPS_EXTRA_BAD_RANGE;
  if (wire_size != sizeof(*draw))
    return VITAMIPS_EXTRA_BAD_WIRE_SIZE;
  if (draw->magic != VITAMIPS_EXTRA_MAGIC)
    return VITAMIPS_EXTRA_BAD_MAGIC;
  if (draw->version != VITAMIPS_EXTRA_VERSION)
    return VITAMIPS_EXTRA_BAD_VERSION;
  if (draw->size != sizeof(*draw))
    return VITAMIPS_EXTRA_BAD_PACKET_SIZE;
  if (draw->sequence != request_sequence)
    return VITAMIPS_EXTRA_BAD_SEQUENCE;
  return VITAMIPS_EXTRA_VALID;
}

#endif
