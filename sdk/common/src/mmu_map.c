#include <vitamips/mmu_map.h>

static int is_power_of_two(uint32_t value)
{
  return value != 0u && (value & (value - 1u)) == 0u;
}

static int range_overflows(uint32_t base, uint32_t size)
{
  return size == 0u || base > UINT32_MAX - (size - 1u);
}

static int ranges_overlap(uint32_t first_base, uint32_t first_size,
                          uint32_t second_base, uint32_t second_size)
{
  uint32_t first_end = first_base + first_size - 1u;
  uint32_t second_end = second_base + second_size - 1u;
  return first_base <= second_end && second_base <= first_end;
}

VitaMipsMmuMapResult vitamips_mmu_validate_map(
    const VitaMipsMmuRegion *regions, size_t count, uint32_t page_size,
    size_t *bad_region)
{
  size_t i;
  size_t j;

  if (bad_region)
    *bad_region = 0u;
  if (!regions && count != 0u)
    return VITAMIPS_MMU_MAP_NULL;
  if (!is_power_of_two(page_size))
    return VITAMIPS_MMU_MAP_BAD_PAGE_SIZE;

  for (i = 0; i < count; ++i) {
    const VitaMipsMmuRegion *region = &regions[i];
    uint32_t cache = region->flags & VITAMIPS_MMU_CACHE_MASK;
    uint32_t access = region->flags & VITAMIPS_MMU_ACCESS_MASK;
    uint32_t known = VITAMIPS_MMU_ACCESS_MASK | VITAMIPS_MMU_CACHE_MASK |
                     VITAMIPS_MMU_GUARD;
    int guard = (region->flags & VITAMIPS_MMU_GUARD) != 0u;

    if (bad_region)
      *bad_region = i;
    if (region->size == 0u)
      return VITAMIPS_MMU_MAP_EMPTY;
    if ((region->virtual_base & (page_size - 1u)) != 0u ||
        (region->size & (page_size - 1u)) != 0u ||
        (!guard && (region->physical_base & (page_size - 1u)) != 0u))
      return VITAMIPS_MMU_MAP_UNALIGNED;
    if (range_overflows(region->virtual_base, region->size) ||
        (!guard && range_overflows(region->physical_base, region->size)))
      return VITAMIPS_MMU_MAP_OVERFLOW;
    if ((region->flags & ~known) != 0u ||
        (guard && (access != 0u || cache != 0u)) ||
        (!guard && (access == 0u ||
                    (cache != VITAMIPS_MMU_CACHED &&
                     cache != VITAMIPS_MMU_UNCACHED))))
      return VITAMIPS_MMU_MAP_BAD_FLAGS;

    for (j = 0; j < i; ++j) {
      if (ranges_overlap(region->virtual_base, region->size,
                         regions[j].virtual_base, regions[j].size)) {
        if (bad_region)
          *bad_region = i;
        return VITAMIPS_MMU_MAP_VIRTUAL_OVERLAP;
      }
    }
  }

  if (bad_region)
    *bad_region = count;
  return VITAMIPS_MMU_MAP_OK;
}

const VitaMipsMmuRegion *vitamips_mmu_find_region(
    const VitaMipsMmuRegion *regions, size_t count, uint32_t virtual_address)
{
  size_t i;
  if (!regions)
    return 0;
  for (i = 0; i < count; ++i) {
    const VitaMipsMmuRegion *region = &regions[i];
    if (virtual_address >= region->virtual_base &&
        virtual_address - region->virtual_base < region->size)
      return region;
  }
  return 0;
}

int vitamips_mmu_translate(const VitaMipsMmuRegion *regions, size_t count,
                           uint32_t virtual_address, uint32_t access,
                           uint32_t *physical_address, uint32_t *flags)
{
  const VitaMipsMmuRegion *region;
  uint32_t offset;
  if (!physical_address || access == 0u ||
      (access & ~VITAMIPS_MMU_ACCESS_MASK) != 0u)
    return 0;
  region = vitamips_mmu_find_region(regions, count, virtual_address);
  if (!region || (region->flags & VITAMIPS_MMU_GUARD) != 0u ||
      (region->flags & access) != access)
    return 0;
  offset = virtual_address - region->virtual_base;
  *physical_address = region->physical_base + offset;
  if (flags)
    *flags = region->flags;
  return 1;
}

int vitamips_mmu_validate_pspsdk_alias(
    const VitaMipsMmuRegion *cached, const VitaMipsMmuRegion *uncached)
{
  uint32_t cached_access;
  uint32_t uncached_access;
  if (!cached || !uncached || cached->size == 0u ||
      cached->size != uncached->size ||
      cached->physical_base != uncached->physical_base ||
      (cached->flags & VITAMIPS_MMU_CACHE_MASK) != VITAMIPS_MMU_CACHED ||
      (uncached->flags & VITAMIPS_MMU_CACHE_MASK) != VITAMIPS_MMU_UNCACHED ||
      (cached->flags & VITAMIPS_MMU_GUARD) != 0u ||
      (uncached->flags & VITAMIPS_MMU_GUARD) != 0u ||
      (cached->virtual_base & VITAMIPS_MMU_ALIAS_BIT) != 0u ||
      (cached->virtual_base | VITAMIPS_MMU_ALIAS_BIT) !=
          uncached->virtual_base)
    return 0;
  cached_access = cached->flags & VITAMIPS_MMU_ACCESS_MASK;
  uncached_access = uncached->flags & VITAMIPS_MMU_ACCESS_MASK;
  return cached_access != 0u && cached_access == uncached_access;
}
