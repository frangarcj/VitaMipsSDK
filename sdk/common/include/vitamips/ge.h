#ifndef VITAMIPS_GE_H
#define VITAMIPS_GE_H

#include <stddef.h>
#include <stdint.h>

#define VITAMIPS_GE_MODE             15u
#define VITAMIPS_GE_CHANNEL          0u
#define VITAMIPS_GE_SUBMIT           0xE010u
#define VITAMIPS_GE_MAX_LIST_WORDS   0x20000u
#define VITAMIPS_GE_LIST_ARENA_ADDR  0x88040000u
#define VITAMIPS_GE_LIST_ARENA_SIZE  0x00080000u

#define VITAMIPS_GE_VTYPE_COLOR_8888   (7u << 2)
#define VITAMIPS_GE_VTYPE_VERTEX_F32   (3u << 7)
#define VITAMIPS_GE_VTYPE_TRANSFORM_2D (1u << 23)
#define VITAMIPS_GE_VTYPE_BASIC_2D \
  (VITAMIPS_GE_VTYPE_COLOR_8888 | VITAMIPS_GE_VTYPE_VERTEX_F32 | \
   VITAMIPS_GE_VTYPE_TRANSFORM_2D)

enum VitaMipsGeCommand {
  VITAMIPS_GE_CMD_NOP = 0x00,
  VITAMIPS_GE_CMD_VADDR = 0x01,
  VITAMIPS_GE_CMD_IADDR = 0x02,
  VITAMIPS_GE_CMD_PRIM = 0x04,
  VITAMIPS_GE_CMD_JUMP = 0x08,
  VITAMIPS_GE_CMD_BJUMP = 0x09,
  VITAMIPS_GE_CMD_CALL = 0x0A,
  VITAMIPS_GE_CMD_RET = 0x0B,
  VITAMIPS_GE_CMD_END = 0x0C,
  VITAMIPS_GE_CMD_SIGNAL = 0x0E,
  VITAMIPS_GE_CMD_FINISH = 0x0F,
  VITAMIPS_GE_CMD_BASE = 0x10,
  VITAMIPS_GE_CMD_VTYPE = 0x12,
  VITAMIPS_GE_CMD_OFFSET = 0x13
};

enum VitaMipsGeDecodeResult {
  VITAMIPS_GE_DECODE_OK = 0,
  VITAMIPS_GE_DECODE_STALLED = 1,
  VITAMIPS_GE_DECODE_INVALID = -1,
  VITAMIPS_GE_DECODE_UNSUPPORTED_FLOW = -2,
  VITAMIPS_GE_DECODE_ADDRESS_OVERFLOW = -3,
  VITAMIPS_GE_DECODE_DRAW_FAILED = -4,
  VITAMIPS_GE_DECODE_BAD_FLOW_TARGET = -5
};

typedef struct VitaMipsGeState {
  uint32_t command[256];
  uint32_t base;
  uint32_t offset;
  uint32_t vertex_address;
  uint32_t index_address;
  uint32_t vertex_type;
  uint32_t finish_id;
  uint32_t list_address;
  uint32_t words_consumed;
  uint32_t primitive_count;
  uint8_t saw_finish;
  uint8_t saw_end;
  uint8_t reserved[2];
} VitaMipsGeState;

typedef struct VitaMipsGePrimitive {
  uint32_t type;
  uint32_t count;
  uint32_t vertex_address;
  uint32_t index_address;
  uint32_t vertex_type;
} VitaMipsGePrimitive;

typedef struct VitaMipsGeVertexBasic2D {
  uint32_t color;
  float x;
  float y;
  float z;
} VitaMipsGeVertexBasic2D;

typedef int (*VitaMipsGeDrawCallback)(void *context,
                                     const VitaMipsGeState *state,
                                     const VitaMipsGePrimitive *primitive);

void vitamips_ge_state_init(VitaMipsGeState *state);
int vitamips_ge_decode(VitaMipsGeState *state, const uint32_t *words,
                       uint32_t word_count, VitaMipsGeDrawCallback draw,
                       void *draw_context);

static inline uint32_t vitamips_ge_make_command(uint32_t command,
                                                uint32_t argument)
{
  return (command << 24) | (argument & 0x00ffffffu);
}

static inline uint64_t vitamips_ge_submit_metadata(uint32_t sequence,
                                                   uint32_t list_offset)
{
  return ((uint64_t)sequence << 32) | list_offset;
}

/* sceGuInit can submit a PSP physical address while GU_DIRECT records through
   the PSPSDK 0x40000000 alias.  Only unsegmented addresses need promotion to
   the cached bare-metal alias; already-segmented producer addresses survive. */
static inline uint32_t vitamips_ge_mips_producer_alias(uint32_t address)
{
  if ((address & 0xe0000000u) == 0u)
    return (address & 0x1fffffffu) | 0x80000000u;
  return address;
}

_Static_assert(sizeof(VitaMipsGeVertexBasic2D) == 16,
               "basic GE vertex layout");

#endif
