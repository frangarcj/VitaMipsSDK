#ifndef VITAMIPS_DRAW_RPC_H
#define VITAMIPS_DRAW_RPC_H

#include <stdint.h>
#include <vitamips/rpc.h>

#define VITAMIPS_CDRAM_PHYS_BASE     0x08000000u
#define VITAMIPS_CDRAM_UNCACHED_BASE 0xA8000000u
#define VITAMIPS_CDRAM_ABI_SIZE      0x00800000u

#define VITAMIPS_OFF_SHARED          0x000000u
#define VITAMIPS_OFF_REQUEST         0x000100u
#define VITAMIPS_OFF_ARENA           0x000180u
#define VITAMIPS_ARENA_BANKS         2u
#define VITAMIPS_ARENA_BANK_SIZE     0x00080000u
#define VITAMIPS_ARENA_SIZE \
  (VITAMIPS_ARENA_BANKS * VITAMIPS_ARENA_BANK_SIZE)

#define VITAMIPS_ALIGN_CACHE 64u
#define VITAMIPS_ALIGN_GXM   16u

#define VITAMIPS_CDRAM_OFFSET(uncached_ptr) \
  ((uint32_t)(uintptr_t)(uncached_ptr) - VITAMIPS_CDRAM_UNCACHED_BASE)
#define VITAMIPS_CDRAM_MAP(cached_base, off) \
  ((void *)((uint8_t *)(cached_base) + (uint32_t)(off)))

#ifndef VITAMIPS_DRAW_GEOMETRY
#define VITAMIPS_DRAW_GEOMETRY 1
#endif

#define VITAMIPS_PRIM_TRIANGLES       0u
#define VITAMIPS_PRIM_TRIANGLE_STRIP  1u
#define VITAMIPS_PRIM_LINES           2u
#define VITAMIPS_TEXFMT_NONE          0u
#define VITAMIPS_TEXFMT_A8B8G8R8      1u
#define VITAMIPS_DRAW_HAS_TEXTURE     (1u << 0)
#define VITAMIPS_DRAW_HAS_MATRIX      (1u << 1)

typedef struct VitaMipsVertex {
  float x, y, z;
  float u, v;
  uint32_t color;
} VitaMipsVertex;

typedef struct VitaMipsTexture {
  uint32_t data_offset;
  uint16_t width;
  uint16_t height;
  uint16_t stride;
  uint8_t  format;
  uint8_t  flags;
} VitaMipsTexture;

typedef struct VitaMipsMatrix4 {
  float m[16];
} VitaMipsMatrix4;

typedef struct VitaMipsDrawList {
  uint32_t cmd;
  uint32_t sequence;
  uint64_t response_ptr;
  uint32_t vertex_offset;
  uint32_t vertex_count;
  uint32_t index_offset;
  uint32_t index_count;
  uint32_t primitive;
  uint32_t flags;
  VitaMipsTexture texture;
  uint32_t pad;
  VitaMipsMatrix4 transform;
} VitaMipsDrawList;

#endif
