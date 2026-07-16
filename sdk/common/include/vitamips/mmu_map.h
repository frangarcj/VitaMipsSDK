#ifndef VITAMIPS_MMU_MAP_H
#define VITAMIPS_MMU_MAP_H

#include <stddef.h>
#include <stdint.h>

#define VITAMIPS_MMU_ALIAS_BIT 0x40000000u

enum VitaMipsMmuRegionFlags {
  VITAMIPS_MMU_READ     = 1u << 0,
  VITAMIPS_MMU_WRITE    = 1u << 1,
  VITAMIPS_MMU_EXEC     = 1u << 2,
  VITAMIPS_MMU_CACHED   = 1u << 3,
  VITAMIPS_MMU_UNCACHED = 1u << 4,
  VITAMIPS_MMU_GUARD    = 1u << 5
};

#define VITAMIPS_MMU_ACCESS_MASK \
  (VITAMIPS_MMU_READ | VITAMIPS_MMU_WRITE | VITAMIPS_MMU_EXEC)
#define VITAMIPS_MMU_CACHE_MASK \
  (VITAMIPS_MMU_CACHED | VITAMIPS_MMU_UNCACHED)

typedef struct VitaMipsMmuRegion {
  uint32_t virtual_base;
  uint32_t physical_base;
  uint32_t size;
  uint32_t flags;
} VitaMipsMmuRegion;

typedef enum VitaMipsMmuMapResult {
  VITAMIPS_MMU_MAP_OK = 0,
  VITAMIPS_MMU_MAP_NULL,
  VITAMIPS_MMU_MAP_BAD_PAGE_SIZE,
  VITAMIPS_MMU_MAP_EMPTY,
  VITAMIPS_MMU_MAP_UNALIGNED,
  VITAMIPS_MMU_MAP_OVERFLOW,
  VITAMIPS_MMU_MAP_BAD_FLAGS,
  VITAMIPS_MMU_MAP_VIRTUAL_OVERLAP
} VitaMipsMmuMapResult;

VitaMipsMmuMapResult vitamips_mmu_validate_map(
    const VitaMipsMmuRegion *regions, size_t count, uint32_t page_size,
    size_t *bad_region);

const VitaMipsMmuRegion *vitamips_mmu_find_region(
    const VitaMipsMmuRegion *regions, size_t count, uint32_t virtual_address);

int vitamips_mmu_translate(const VitaMipsMmuRegion *regions, size_t count,
                           uint32_t virtual_address, uint32_t access,
                           uint32_t *physical_address, uint32_t *flags);

int vitamips_mmu_validate_pspsdk_alias(
    const VitaMipsMmuRegion *cached, const VitaMipsMmuRegion *uncached);

#endif
