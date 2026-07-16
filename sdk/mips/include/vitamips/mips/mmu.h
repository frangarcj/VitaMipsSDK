#ifndef VITAMIPS_MIPS_MMU_H
#define VITAMIPS_MIPS_MMU_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct VitaMipsCp0Snapshot {
  uint32_t status;
  uint32_t cause;
  uint32_t prid;
  uint32_t config;
  uint32_t bad_vaddr;
  uint32_t memory_protection[4];
  uint32_t memory_size_control;
} VitaMipsCp0Snapshot;

#define VITAMIPS_CDRAM_PHYSICAL_BASE 0x08000000u
#define VITAMIPS_CDRAM_SIZE 0x00800000u
#define VITAMIPS_MEMORY_PROTECTION_BLOCK_SIZE 0x00040000u
#define VITAMIPS_MEMORY_PROTECTION_KERNEL 0xcu
#define VITAMIPS_MEMORY_PROTECTION_USER 0xfu

typedef struct VitaMipsMemoryAliasProbe {
  uint32_t physical_address;
  uint32_t protection_before;
  uint32_t protection_open;
  uint32_t protection_after;
  uint32_t seed;
  uint32_t ku0_value;
  uint32_t ku1_value;
  uint32_t fault_cause;
  uint32_t fault_epc;
  uint32_t fault_bad_vaddr;
  uint32_t fault_status;
} VitaMipsMemoryAliasProbe;

static inline int vitamips_memory_protection_address_valid(uint32_t address)
{
  return address >= VITAMIPS_CDRAM_PHYSICAL_BASE &&
         address < VITAMIPS_CDRAM_PHYSICAL_BASE + VITAMIPS_CDRAM_SIZE;
}

static inline uint32_t vitamips_memory_protection_block(uint32_t address)
{
  return (address - VITAMIPS_CDRAM_PHYSICAL_BASE) /
         VITAMIPS_MEMORY_PROTECTION_BLOCK_SIZE;
}

static inline uint32_t vitamips_memory_protection_replace(
    uint32_t word, uint32_t block, uint32_t protection)
{
  uint32_t shift = (block & 7u) * 4u;
  return (word & ~(0xfu << shift)) | ((protection & 0xfu) << shift);
}

/*
 * Read CP0 and the coarse Allegrex memory-protection registers. Allegrex
 * advertises no Config1/TLB; this diagnostic API never executes a TLB
 * instruction and never writes protection state.
 */
int vitamips_mmu_snapshot(VitaMipsCp0Snapshot *cp0);

/*
 * Transactional hardware diagnostic. Sony uses protection C for ordinary
 * kernel RAM and F while scePowerVolatileMemLock exposes RAM to KU0/KU1.
 * This probe opens only the containing 256 KiB block, restores both the test
 * word and protection register, and has a one-shot exception rollback path.
 */
int vitamips_memory_probe_user_aliases(uint32_t physical_address,
                                       VitaMipsMemoryAliasProbe *probe);

#ifdef __cplusplus
}
#endif

#endif
