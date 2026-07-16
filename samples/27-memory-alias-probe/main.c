#include <stdint.h>
#include <stdio.h>

#include <vitamips/mips/mmu.h>
#include <vitamips/mips/runtime.h>

#define PROBE_PHYSICAL_ADDRESS 0x08040000u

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
  VitaMipsMemoryAliasProbe probe;
  int result;

  (void)argc;
  (void)argv;
  while (!shared->arm_ready) { }
  printf("Sony C->F alias probe address=%08x\n",
         (unsigned int)PROBE_PHYSICAL_ADDRESS);
  wait_log_drain(shared);
  result = vitamips_memory_probe_user_aliases(PROBE_PHYSICAL_ADDRESS, &probe);
  if (result == 0 &&
      (probe.protection_before != 0xccccccccu ||
       probe.protection_open != 0xccccccfcu ||
       probe.protection_after != probe.protection_before))
    result = -2;
  printf("protect before=%08x open=%08x after=%08x\n",
         (unsigned int)probe.protection_before,
         (unsigned int)probe.protection_open,
         (unsigned int)probe.protection_after);
  wait_log_drain(shared);
  printf("seed=%08x ku0=%08x ku1=%08x\n",
         (unsigned int)probe.seed, (unsigned int)probe.ku0_value,
         (unsigned int)probe.ku1_value);
  wait_log_drain(shared);
  if (result == -3) {
    printf("guarded fault cause=%08x epc=%08x badvaddr=%08x status=%08x "
           "ROLLBACK PASS\n",
           (unsigned int)probe.fault_cause, (unsigned int)probe.fault_epc,
           (unsigned int)probe.fault_bad_vaddr,
           (unsigned int)probe.fault_status);
    wait_log_drain(shared);
    return 1;
  }
  printf("memory aliases and rollback %s\n", result == 0 ? "PASS" : "FAIL");
  wait_log_drain(shared);
  return result == 0 ? 0 : 1;
}
