#include <vitamips/mips/mmu.h>
#include <vitamips/mips/runtime.h>

typedef struct VitaMipsMemoryProbeGuard {
  volatile uint32_t active;
  volatile uint32_t rollback;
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
  /* The user-RAM range probe guards accesses to possibly unbacked memory;
     writing anything back there from exception context could fault again. */
  if (g_probe_guard.rollback)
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
  g_probe_guard.rollback = 1u;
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

extern int vitamips_guarded_store_u32(volatile uint32_t *address,
                                      uint32_t value);
extern void vitamips_guarded_store_fault(void);
extern int vitamips_guarded_call_u32(uint32_t address, uint32_t *value);
extern void vitamips_guarded_call_fault(void);

static void take_probe_fault(VitaMipsUserRamProbe *probe)
{
  probe->fault_cause = g_probe_guard.fault_cause;
  probe->fault_epc = g_probe_guard.fault_epc;
  probe->fault_bad_vaddr = g_probe_guard.fault_bad_vaddr;
  probe->fault_status = g_probe_guard.fault_status;
}

static int guard_load(volatile const uint32_t *address, uint32_t *value)
{
  g_probe_guard.resume_epc =
      (uint32_t)(uintptr_t)&vitamips_guarded_load_fault;
  __asm__ volatile ("sync" ::: "memory");
  return vitamips_guarded_load_u32(address, value);
}

static int guard_store(volatile uint32_t *address, uint32_t value)
{
  g_probe_guard.resume_epc =
      (uint32_t)(uintptr_t)&vitamips_guarded_store_fault;
  __asm__ volatile ("sync" ::: "memory");
  return vitamips_guarded_store_u32(address, value);
}

static void probe_ku_alias(volatile uint32_t *alias, volatile uint32_t *k1,
                           uint32_t seed, VitaMipsKuAliasAccess *access)
{
  VitaMipsUserRamProbe fault;
  uint32_t original = *k1;
  g_probe_guard.rollback = 0u;
  g_probe_guard.active = 1u;
  if (guard_load(alias, &access->read_value) == 0) {
    access->read_ok = 1u;
    if (guard_store(alias, seed) == 0) {
      __asm__ volatile ("sync" ::: "memory");
      access->write_ok = 1u;
      access->write_seen = *k1;
      /* KU0 is cached: push the line out before reading and restoring. */
      if (access->write_seen != seed) {
        vitamips_cache_writeback_invalidate_range((const void *)alias, 4u);
        access->write_seen = *k1;
      }
      *k1 = original;
    }
  }
  if (!access->write_ok) {
    take_probe_fault(&fault);
    access->fault_cause = fault.fault_cause;
    access->fault_epc = fault.fault_epc;
  }
  g_probe_guard.active = 0u;
}

int vitamips_memory_probe_ku_ram(uint32_t physical_address,
                                 VitaMipsKuAliasAccess *ku0,
                                 VitaMipsKuAliasAccess *ku1)
{
  uint32_t physical = physical_address & 0x1fffffffu;
  volatile uint32_t *k1 = (volatile uint32_t *)(uintptr_t)
      (physical | 0xa0000000u);
  unsigned int i;
  if (!ku0 || !ku1 || (physical & 3u) != 0u)
    return -1;
  for (i = 0; i < sizeof(*ku0) / sizeof(uint32_t); i++) {
    ((uint32_t *)ku0)[i] = 0u;
    ((uint32_t *)ku1)[i] = 0u;
  }
  probe_ku_alias((volatile uint32_t *)(uintptr_t)physical, k1,
                 0x4b553021u ^ physical, ku0);
  probe_ku_alias((volatile uint32_t *)(uintptr_t)(physical | 0x40000000u), k1,
                 0x4b553121u ^ physical, ku1);
  return 0;
}

int vitamips_memory_probe_user_ram(uint32_t physical_address, int exec_test,
                                   VitaMipsUserRamProbe *probe)
{
  volatile uint32_t *k1;
  volatile uint32_t *k0;
  uint32_t original[3];
  uint32_t seed;
  uint32_t value;
  unsigned int i;
  int result;

  if (!probe || (physical_address & 3u) != 0u ||
      physical_address < 0x08000000u || physical_address >= 0x10000000u)
    return -1;

  for (i = 0; i < sizeof(*probe) / sizeof(uint32_t); i++)
    ((uint32_t *)probe)[i] = 0u;
  probe->physical_address = physical_address;

  k1 = (volatile uint32_t *)(uintptr_t)
      ((physical_address & 0x1fffffffu) | 0xa0000000u);
  k0 = (volatile uint32_t *)(uintptr_t)
      ((physical_address & 0x1fffffffu) | 0x80000000u);
  seed = 0x52414d21u ^ physical_address;

  g_probe_guard.rollback = 0u;
  g_probe_guard.active = 1u;

  result = guard_load(k1, &probe->initial_value);
  if (result != 0) {
    take_probe_fault(probe);
    g_probe_guard.active = 0u;
    return 0;
  }
  probe->read_ok = 1u;

  result = guard_store(k1, seed);
  if (result == 0)
    result = guard_load(k1, &probe->readback_value);
  if (result != 0) {
    take_probe_fault(probe);
    g_probe_guard.active = 0u;
    return 0;
  }
  probe->write_ok = probe->readback_value == seed;

  invalidate_probe_line(k0);
  result = guard_load(k0, &probe->k0_value);
  probe->k0_ok = result == 0 && probe->k0_value == seed;
  if (result != 0)
    take_probe_fault(probe);

  if (exec_test && probe->write_ok) {
    /* addiu $v0, $zero, 0x600d; jr $ra; nop */
    static const uint32_t stub[3] = { 0x2402600du, 0x03e00008u, 0x00000000u };
    for (i = 0; i < 3; i++)
      (void)guard_load(&k1[i], &original[i]);
    result = 0;
    for (i = 0; i < 3 && result == 0; i++)
      result = guard_store(&k1[i], stub[i]);
    if (result == 0) {
      __asm__ volatile (
          "cache 0x11, 0(%0); cache 0x11, 8(%0);"
          "cache 0x08, 0(%0); cache 0x08, 8(%0); sync"
          :: "r"(k0) : "memory");
      g_probe_guard.resume_epc =
          (uint32_t)(uintptr_t)&vitamips_guarded_call_fault;
      __asm__ volatile ("sync" ::: "memory");
      result = vitamips_guarded_call_u32((uint32_t)(uintptr_t)k0, &value);
      probe->exec_value = value;
      probe->exec_ok = result == 0 && value == 0x600du;
      if (result != 0)
        take_probe_fault(probe);
    }
    for (i = 0; i < 3; i++)
      (void)guard_store(&k1[i], original[i]);
    __asm__ volatile (
        "cache 0x11, 0(%0); cache 0x11, 8(%0);"
        "cache 0x08, 0(%0); cache 0x08, 8(%0); sync"
        :: "r"(k0) : "memory");
  }

  if (probe->write_ok)
    (void)guard_store(k1, probe->initial_value);
  invalidate_probe_line(k0);
  g_probe_guard.active = 0u;
  return 0;
}
