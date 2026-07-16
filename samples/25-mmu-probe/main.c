#include <stdint.h>
#include <stdio.h>

#include <vitamips/mips/mmu.h>
#include <vitamips/mips/runtime.h>

static VitaMipsTlbSnapshot g_entries[VITAMIPS_MMU_MAX_TLB_ENTRIES];

static void wait_log_drain(volatile VitaMipsShared *shared)
{
  uint32_t spins;
  for (spins = 0; spins < 10000000u &&
                  shared->log.tail != shared->log.head; ++spins)
    __asm__ volatile ("nop");
}

int main(int argc, char **argv)
{
  volatile VitaMipsShared *shared = vitamips_mips_shared();
  VitaMipsCp0Snapshot cp0;
  int result;
  uint32_t index;

  (void)argc;
  (void)argv;
  while (!shared->arm_ready) { }
  result = vitamips_mmu_snapshot(&cp0, g_entries,
                                 VITAMIPS_MMU_MAX_TLB_ENTRIES);
  printf("MMU read-only probe result=%d\n", result);
  wait_log_drain(shared);
  if (result < 0) {
    printf("probe stopped; no TLB entry was written\n");
    wait_log_drain(shared);
    return 1;
  }
  printf("status=%08x cause=%08x prid=%08x\n",
         (unsigned int)cp0.status, (unsigned int)cp0.cause,
         (unsigned int)cp0.prid);
  wait_log_drain(shared);
  printf("config=%08x config1=%08x wired=%u entries=%u\n",
         (unsigned int)cp0.config, (unsigned int)cp0.config1,
         (unsigned int)cp0.wired, (unsigned int)cp0.tlb_entry_count);
  wait_log_drain(shared);
  for (index = 0u; index < cp0.tlb_entry_count; ++index) {
    const VitaMipsTlbSnapshot *entry = &g_entries[index];
    printf("TLB%02u hi=%08x mask=%08x\n", (unsigned int)index,
           (unsigned int)entry->entry_hi, (unsigned int)entry->page_mask);
    wait_log_drain(shared);
    printf("TLB%02u lo0=%08x lo1=%08x\n", (unsigned int)index,
           (unsigned int)entry->entry_lo0, (unsigned int)entry->entry_lo1);
    wait_log_drain(shared);
  }
  printf("probe complete; no TLB entry was written\n");
  wait_log_drain(shared);
  return 0;
}
