#include <vitamips/mips/mmu.h>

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
