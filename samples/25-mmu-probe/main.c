#include <stdint.h>
#include <stdio.h>

#include <vitamips/mips/mmu.h>
#include <vitamips/mips/runtime.h>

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

  (void)argc;
  (void)argv;
  while (!shared->arm_ready) { }
  result = vitamips_mmu_snapshot(&cp0);
  printf("Allegrex memory read-only probe result=%d\n", result);
  wait_log_drain(shared);
  if (result < 0) {
    printf("probe stopped; no memory register was written\n");
    wait_log_drain(shared);
    return 1;
  }
  printf("status=%08x cause=%08x prid=%08x\n",
         (unsigned int)cp0.status, (unsigned int)cp0.cause,
         (unsigned int)cp0.prid);
  wait_log_drain(shared);
  printf("config=%08x M=%u badvaddr=%08x\n",
         (unsigned int)cp0.config,
         (unsigned int)(cp0.config >> 31),
         (unsigned int)cp0.bad_vaddr);
  wait_log_drain(shared);
  printf("protect=%08x/%08x/%08x/%08x size=%08x\n",
         (unsigned int)cp0.memory_protection[0],
         (unsigned int)cp0.memory_protection[1],
         (unsigned int)cp0.memory_protection[2],
         (unsigned int)cp0.memory_protection[3],
         (unsigned int)cp0.memory_size_control);
  wait_log_drain(shared);
  printf("no programmable TLB %s\n",
         (cp0.config & 0x80000000u) == 0u ? "PASS" : "UNEXPECTED");
  wait_log_drain(shared);
  printf("probe complete; no memory register was written\n");
  wait_log_drain(shared);
  return 0;
}
