#ifndef VITAMIPS_MIPS_CDRAM_H
#define VITAMIPS_MIPS_CDRAM_H

#include <stdint.h>

#include <vitamips/rpc_contract.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VITAMIPS_MEMORY_PROTECTION_BLOCK_SIZE 0x00040000u
#define VITAMIPS_MEMORY_PROTECTION_KERNEL 0xcu
#define VITAMIPS_MEMORY_PROTECTION_USER 0xfu
#define VITAMIPS_CDRAM_USER_REGION_SLOTS 8u

/* Tag application statics the GE must read - GU display lists, vertex
   pools, CLUTs - so the linker keeps them in ARM-visible CDRAM even when
   linker-bigmem.x moves .bss to user RAM. They are linked at their KU0
   alias (0x080c0000..0x08200000, 1.25 MiB) like PSP user memory, and the
   GE module opens KU0/KU1 at start: touch them only after module start. */
#define VITAMIPS_GE_VISIBLE \
  __attribute__((section(".vitamips.ge_bss"), aligned(64)))

typedef struct VitaMipsCdramUserRegion {
  uint32_t token;
  uint32_t physical_address;
  uint32_t size;
  void *ku0;
  void *ku1;
} VitaMipsCdramUserRegion;

static inline int vitamips_memory_protection_address_valid(uint32_t address)
{
  return address >= VITAMIPS_CDRAM_PSP_BASE &&
         address < VITAMIPS_CDRAM_PSP_BASE + VITAMIPS_CDRAM_SIZE;
}

static inline uint32_t vitamips_memory_protection_block(uint32_t address)
{
  return (address - VITAMIPS_CDRAM_PSP_BASE) /
         VITAMIPS_MEMORY_PROTECTION_BLOCK_SIZE;
}

static inline uint32_t vitamips_memory_protection_replace(
    uint32_t word, uint32_t block, uint32_t protection)
{
  uint32_t shift = (block & 7u) * 4u;
  return (word & ~(0xfu << shift)) | ((protection & 0xfu) << shift);
}

static inline int vitamips_cdram_physical_range_valid(
    uint32_t physical_address, uint32_t size)
{
  return size != 0u && size <= VITAMIPS_CDRAM_SIZE &&
         physical_address >= VITAMIPS_CDRAM_PSP_BASE &&
         physical_address - VITAMIPS_CDRAM_PSP_BASE <=
             VITAMIPS_CDRAM_SIZE - size;
}

static inline uint32_t vitamips_cdram_physical_range_block_mask(
    uint32_t physical_address, uint32_t size)
{
  uint32_t first = vitamips_memory_protection_block(physical_address);
  uint32_t last = vitamips_memory_protection_block(
      physical_address + size - 1u);
  uint32_t width = last - first + 1u;
  return width == 32u ? 0xffffffffu :
      ((1u << width) - 1u) << first;
}

/* Zero-initialize the handle before its first acquisition. Acquire KU0/KU1
   visibility for every 256 KiB block touched by the range.
   Overlapping acquisitions are reference counted; the last release restores
   the exact nibble inherited before the first acquisition. */
int vitamips_cdram_user_region_acquire(uint32_t physical_address,
                                       uint32_t size,
                                       VitaMipsCdramUserRegion *region);
int vitamips_cdram_user_region_release(VitaMipsCdramUserRegion *region);
void vitamips_cdram_user_region_release_all(void);

/* A Compat cold resume resets the BC000000 memory-protection registers but
   preserves the runtime's CDRAM bookkeeping in RAM. Reapply USER protection
   to every block which still has a live acquisition before returning to
   application code. */
void vitamips_cdram_user_regions_resume(void);

#ifdef __cplusplus
}
#endif

#endif
