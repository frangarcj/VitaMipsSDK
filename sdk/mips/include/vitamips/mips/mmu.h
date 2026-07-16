#ifndef VITAMIPS_MIPS_MMU_H
#define VITAMIPS_MIPS_MMU_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VITAMIPS_MMU_MAX_TLB_ENTRIES 64u

typedef struct VitaMipsCp0Snapshot {
  uint32_t status;
  uint32_t cause;
  uint32_t prid;
  uint32_t config;
  uint32_t config1;
  uint32_t wired;
  uint32_t page_mask;
  uint32_t entry_hi;
  uint32_t tlb_entry_count;
} VitaMipsCp0Snapshot;

typedef struct VitaMipsTlbSnapshot {
  uint32_t index;
  uint32_t entry_lo0;
  uint32_t entry_lo1;
  uint32_t page_mask;
  uint32_t entry_hi;
} VitaMipsTlbSnapshot;

/*
 * Read CP0 and every advertised TLB entry without executing tlbwi/tlbwr.
 * The CP0 scratch registers changed by tlbr and the interrupt enable state are
 * restored before returning. This is a diagnostic API, not MMU setup.
 */
int vitamips_mmu_snapshot(VitaMipsCp0Snapshot *cp0,
                          VitaMipsTlbSnapshot *entries, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif
