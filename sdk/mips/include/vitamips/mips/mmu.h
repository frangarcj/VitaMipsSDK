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

/*
 * Read CP0 and the coarse Allegrex memory-protection registers. Allegrex
 * advertises no Config1/TLB; this diagnostic API never executes a TLB
 * instruction and never writes protection state.
 */
int vitamips_mmu_snapshot(VitaMipsCp0Snapshot *cp0);

#ifdef __cplusplus
}
#endif

#endif
