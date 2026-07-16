#include <stdint.h>
#include <stdio.h>

#include <vitamips/mmu_map.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

int main(void)
{
  static const VitaMipsMmuRegion map[] = {
    { 0x07fff000u, 0u,          0x1000u, VITAMIPS_MMU_GUARD },
    { 0x08000000u, 0x08000000u, 0x800000u,
      VITAMIPS_MMU_READ | VITAMIPS_MMU_WRITE | VITAMIPS_MMU_CACHED },
    { 0x48000000u, 0x08000000u, 0x800000u,
      VITAMIPS_MMU_READ | VITAMIPS_MMU_WRITE | VITAMIPS_MMU_UNCACHED },
    { 0x48800000u, 0u,          0x1000u, VITAMIPS_MMU_GUARD }
  };
  VitaMipsMmuRegion invalid[2];
  uint32_t physical;
  uint32_t flags;
  size_t bad;

  CHECK(vitamips_mmu_validate_map(map, 4u, 0x1000u, &bad) ==
        VITAMIPS_MMU_MAP_OK);
  CHECK(bad == 4u);
  CHECK(vitamips_mmu_validate_pspsdk_alias(&map[1], &map[2]));
  CHECK(vitamips_mmu_translate(map, 4u, 0x08040123u,
                               VITAMIPS_MMU_WRITE, &physical, &flags));
  CHECK(physical == 0x08040123u);
  CHECK((flags & VITAMIPS_MMU_CACHED) != 0u);
  CHECK(vitamips_mmu_translate(map, 4u, 0x48040123u,
                               VITAMIPS_MMU_READ, &physical, &flags));
  CHECK(physical == 0x08040123u);
  CHECK((flags & VITAMIPS_MMU_UNCACHED) != 0u);
  CHECK(!vitamips_mmu_translate(map, 4u, 0x07ffffffu,
                                VITAMIPS_MMU_READ, &physical, 0));
  CHECK(!vitamips_mmu_translate(map, 4u, 0x48800000u,
                                VITAMIPS_MMU_READ, &physical, 0));
  CHECK(!vitamips_mmu_translate(map, 4u, 0x08000000u,
                                VITAMIPS_MMU_EXEC, &physical, 0));

  invalid[0] = map[1];
  invalid[1] = map[2];
  invalid[1].virtual_base = 0x08001000u;
  CHECK(vitamips_mmu_validate_map(invalid, 2u, 0x1000u, &bad) ==
        VITAMIPS_MMU_MAP_VIRTUAL_OVERLAP);
  CHECK(bad == 1u);
  invalid[1] = map[2];
  invalid[1].virtual_base++;
  CHECK(vitamips_mmu_validate_map(invalid, 2u, 0x1000u, &bad) ==
        VITAMIPS_MMU_MAP_UNALIGNED);
  invalid[1] = map[2];
  invalid[1].virtual_base = 0xfff00000u;
  invalid[1].size = 0x200000u;
  CHECK(vitamips_mmu_validate_map(invalid, 2u, 0x1000u, &bad) ==
        VITAMIPS_MMU_MAP_OVERFLOW);
  invalid[1] = map[2];
  invalid[1].flags |= VITAMIPS_MMU_CACHED;
  CHECK(vitamips_mmu_validate_map(invalid, 2u, 0x1000u, &bad) ==
        VITAMIPS_MMU_MAP_BAD_FLAGS);
  invalid[1] = map[2];
  invalid[1].physical_base += 0x1000u;
  CHECK(!vitamips_mmu_validate_pspsdk_alias(&invalid[0], &invalid[1]));
  CHECK(vitamips_mmu_validate_map(0, 1u, 0x1000u, &bad) ==
        VITAMIPS_MMU_MAP_NULL);
  CHECK(vitamips_mmu_validate_map(map, 4u, 3u, &bad) ==
        VITAMIPS_MMU_MAP_BAD_PAGE_SIZE);

  puts("ok: static MMU map, guard pages and PSPSDK aliases");
  return 0;
}
