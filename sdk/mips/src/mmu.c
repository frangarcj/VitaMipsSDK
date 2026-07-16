#include <vitamips/mips/mmu.h>

typedef struct VitaMipsMemoryProbeGuard {
  volatile uint32_t active;
  volatile uint32_t resume_epc;
  volatile uint32_t *protection_register;
  volatile uint32_t *k1_address;
  volatile uint32_t *ku0_address;
  uint32_t protection_before;
  uint32_t original_value;
  volatile uint32_t fault_cause;
  volatile uint32_t fault_epc;
  volatile uint32_t fault_bad_vaddr;
  volatile uint32_t fault_status;
} VitaMipsMemoryProbeGuard;

static VitaMipsMemoryProbeGuard g_probe_guard;

extern int vitamips_guarded_load_u32(volatile const uint32_t *address,
                                     uint32_t *value);
extern void vitamips_guarded_load_fault(void);

static void invalidate_probe_line(volatile uint32_t *address)
{
  __asm__ volatile ("cache 0x11, 0(%0); sync" :: "r"(address) : "memory");
}

static void rollback_probe(void)
{
  invalidate_probe_line(g_probe_guard.ku0_address);
  *g_probe_guard.k1_address = g_probe_guard.original_value;
  *g_probe_guard.protection_register = g_probe_guard.protection_before;
  __asm__ volatile ("sync" ::: "memory");
}

/* Called only by the general-exception dispatcher. A nonzero return value is
   the EPC at which interrupt.S may safely resume the guarded probe. */
uint32_t vitamips_mmu_recover_exception(uint32_t cause, uint32_t epc,
                                        uint32_t bad_vaddr, uint32_t status)
{
  uint32_t resume_epc;
  if (g_probe_guard.active == 0u)
    return 0u;

  resume_epc = g_probe_guard.resume_epc;
  g_probe_guard.fault_cause = cause;
  g_probe_guard.fault_epc = epc;
  g_probe_guard.fault_bad_vaddr = bad_vaddr;
  g_probe_guard.fault_status = status;
  rollback_probe();
  g_probe_guard.active = 0u;
  return resume_epc;
}

int vitamips_mmu_snapshot(VitaMipsCp0Snapshot *cp0)
{
  volatile const uint32_t *protection =
      (volatile const uint32_t *)(uintptr_t)0xbc000000u;
  if (!cp0)
    return -1;

  __asm__ volatile ("mfc0 %0, $12" : "=r"(cp0->status));
  __asm__ volatile ("mfc0 %0, $13" : "=r"(cp0->cause));
  __asm__ volatile ("mfc0 %0, $15" : "=r"(cp0->prid));
  __asm__ volatile ("mfc0 %0, $16" : "=r"(cp0->config));
  __asm__ volatile ("mfc0 %0, $8" : "=r"(cp0->bad_vaddr));
  cp0->memory_protection[0] = protection[0];
  cp0->memory_protection[1] = protection[1];
  cp0->memory_protection[2] = protection[2];
  cp0->memory_protection[3] = protection[3];
  cp0->memory_size_control =
      *(volatile const uint32_t *)(uintptr_t)0xbc100040u;
  return 0;
}

__attribute__((noinline))
int vitamips_memory_probe_user_aliases(uint32_t physical_address,
                                       VitaMipsMemoryAliasProbe *probe)
{
  volatile uint32_t *protection_register;
  volatile uint32_t *k1;
  volatile uint32_t *ku0;
  volatile uint32_t *ku1;
  uint32_t block;
  uint32_t original;
  uint32_t protection_before;
  uint32_t protection_open;
  uint32_t seed;
  int load_result;

  if (!probe || !vitamips_memory_protection_address_valid(physical_address) ||
      (physical_address & 3u) != 0u)
    return -1;

  block = vitamips_memory_protection_block(physical_address);
  protection_register = (volatile uint32_t *)(uintptr_t)
      (0xbc000000u + (block / 8u) * 4u);
  k1 = (volatile uint32_t *)(uintptr_t)
      ((physical_address & 0x1fffffffu) | 0xa0000000u);
  ku0 = (volatile uint32_t *)(uintptr_t)(physical_address & 0x1fffffffu);
  ku1 = (volatile uint32_t *)(uintptr_t)
      ((physical_address & 0x1fffffffu) | 0x40000000u);
  protection_before = *protection_register;
  protection_open = vitamips_memory_protection_replace(
      protection_before, block, VITAMIPS_MEMORY_PROTECTION_USER);
  original = *k1;
  seed = 0x564d4d55u ^ physical_address;

  probe->physical_address = physical_address;
  probe->protection_before = protection_before;
  probe->protection_open = protection_open;
  probe->protection_after = 0u;
  probe->seed = seed;
  probe->ku0_value = 0u;
  probe->ku1_value = 0u;
  probe->fault_cause = 0u;
  probe->fault_epc = 0u;
  probe->fault_bad_vaddr = 0u;
  probe->fault_status = 0u;

  g_probe_guard.protection_register = protection_register;
  g_probe_guard.k1_address = k1;
  g_probe_guard.ku0_address = ku0;
  g_probe_guard.protection_before = protection_before;
  g_probe_guard.original_value = original;
  g_probe_guard.fault_cause = 0u;
  g_probe_guard.fault_epc = 0u;
  g_probe_guard.fault_bad_vaddr = 0u;
  g_probe_guard.fault_status = 0u;

  *k1 = seed;
  g_probe_guard.resume_epc =
      (uint32_t)(uintptr_t)&vitamips_guarded_load_fault;
  g_probe_guard.active = 1u;
  __asm__ volatile ("sync" ::: "memory");
  *protection_register = protection_open;
  __asm__ volatile ("sync" ::: "memory");
  invalidate_probe_line(ku0);
  load_result = vitamips_guarded_load_u32(ku0, &probe->ku0_value);
  if (load_result == 0)
    load_result = vitamips_guarded_load_u32(ku1, &probe->ku1_value);
  if (load_result != 0) {
    probe->fault_cause = g_probe_guard.fault_cause;
    probe->fault_epc = g_probe_guard.fault_epc;
    probe->fault_bad_vaddr = g_probe_guard.fault_bad_vaddr;
    probe->fault_status = g_probe_guard.fault_status;
    probe->protection_after = *protection_register;
    return -3;
  }
  g_probe_guard.active = 0u;
  rollback_probe();
  probe->protection_after = *protection_register;
  return probe->ku0_value == seed && probe->ku1_value == seed &&
         probe->protection_after == protection_before ? 0 : -2;
}
