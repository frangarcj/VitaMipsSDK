#include <stdint.h>
#include <stdio.h>

#include <vitamips/mips/mmu.h>
#include <vitamips/mips/runtime.h>

/* libpspgu writes lists through list | 0x40000000, the KU1 alias of a KU0
   address. Does user RAM answer on KU0 and KU1 with nothing opened first? The
   protection registers only cover the first 8 MiB, so this has to be measured.
   The log drains before each step: a store that hangs names its own address. */
static const uint32_t addresses[] = {
  0x08800000u, 0x09800000u, 0x09ffff00u, 0x0a000000u, 0x0b000000u, 0x0bffff00u
};

static void wait_log_drain(volatile VitaMipsShared *shared)
{
  uint32_t spins;
  for (spins = 0; spins < 10000000u &&
                  shared->log.tail != shared->log.head; ++spins)
    __asm__ volatile ("nop");
}

static void report(const char *name, uint32_t address,
                   const VitaMipsKuAliasAccess *access)
{
  printf("%s %08x read=%u/%08x write=%u seen=%08x cause=%08x epc=%08x\n",
         name, (unsigned)address, (unsigned)access->read_ok,
         (unsigned)access->read_value, (unsigned)access->write_ok,
         (unsigned)access->write_seen, (unsigned)access->fault_cause,
         (unsigned)access->fault_epc);
}

int main(void)
{
  volatile VitaMipsShared *shared = vitamips_mips_shared();
  VitaMipsKuAliasAccess ku0;
  VitaMipsKuAliasAccess ku1;
  uint32_t index;

  while (!shared->arm_ready) { }
  for (index = 0; index < sizeof(addresses) / sizeof(addresses[0]); index++) {
    printf("probing %08x\n", (unsigned)addresses[index]);
    wait_log_drain(shared);
    if (vitamips_memory_probe_ku_ram(addresses[index], &ku0, &ku1) < 0)
      return 1;
    report("ku0", addresses[index], &ku0);
    wait_log_drain(shared);
    report("ku1", addresses[index], &ku1);
    wait_log_drain(shared);
  }
  printf("ku-user-ram complete\n");
  wait_log_drain(shared);
  for (;;) { }
  return 0;
}
