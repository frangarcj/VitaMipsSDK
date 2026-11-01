#ifndef VITAMIPS_MIPS_MMU_H
#define VITAMIPS_MIPS_MMU_H

#include <stdint.h>

#include <vitamips/mips/cdram.h>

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

typedef struct VitaMipsUserRamProbe {
  uint32_t physical_address;
  uint32_t read_ok;
  uint32_t write_ok;
  uint32_t k0_ok;
  uint32_t exec_ok;
  uint32_t initial_value;
  uint32_t readback_value;
  uint32_t k0_value;
  uint32_t exec_value;
  uint32_t fault_cause;
  uint32_t fault_epc;
  uint32_t fault_bad_vaddr;
  uint32_t fault_status;
} VitaMipsUserRamProbe;

/*
 * Range diagnostic for RAM beyond the 8 MiB shared CDRAM window (PSP user
 * RAM at physical 0x08800000+). Unlike the alias probe it touches no
 * protection register (the 0xbc000000 nibbles only cover the first 8 MiB)
 * and its exception path performs no rollback writes, so probing a hole
 * cannot double-fault. All accesses go through guarded load/store/call and
 * the probed words are restored on success. exec_test additionally copies a
 * three-word stub and jumps to it through the cached K0 alias.
 */
int vitamips_memory_probe_user_ram(uint32_t physical_address, int exec_test,
                                   VitaMipsUserRamProbe *probe);

typedef struct VitaMipsKuAliasAccess {
  uint32_t read_ok;
  uint32_t read_value;
  uint32_t write_ok;
  uint32_t write_seen;
  uint32_t fault_cause;
  uint32_t fault_epc;
} VitaMipsKuAliasAccess;

/*
 * Do KU0 and KU1 reach RAM beyond the protection registers, with no opening
 * first? Reads and writes each alias under guard and checks them against the
 * uncached kernel alias, which also restores the word.
 */
int vitamips_memory_probe_ku_ram(uint32_t physical_address,
                                 VitaMipsKuAliasAccess *ku0,
                                 VitaMipsKuAliasAccess *ku1);

#ifdef __cplusplus
}
#endif

#endif
