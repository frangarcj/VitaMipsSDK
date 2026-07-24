/* PSP user-RAM range probe.
 *
 * The upstream VitaMips PoC notes that sceCompatAllocCdramWithHole backs
 * 64 MiB even though the SDK contract only uses the first 8 MiB. This probe
 * walks physical memory beyond the shared window (0x08800000..0x10000000)
 * through guarded loads/stores to measure how much RAM actually responds,
 * whether the cached K0 alias is coherent, and whether copied code executes
 * there - the three facts the gpSP heap/BSS relocation needs.
 */

#include <stdint.h>
#include <stdio.h>

#include <vitamips/mips/mmu.h>
#include <vitamips/mips/runtime.h>

/* The upstream PoC states sceCompat backs 64 MiB (0x08000000..0x0C000000).
 * Do not probe beyond that claim: unbacked Allegrex accesses can hang the
 * memory bus instead of faulting, wedging SceCompat until a hard reboot.
 * The walk also stops at the first non-writable MiB for the same reason. */
#define PROBE_BASE 0x08800000u
#define PROBE_STEP 0x00100000u
#define PROBE_END  0x0c000000u

static void wait_log_drain(volatile VitaMipsShared *shared)
{
  uint32_t spins;
  for (spins = 0; spins < 10000000u &&
                  shared->log.tail != shared->log.head; ++spins)
    __asm__ volatile ("nop");
}

static char classify(const VitaMipsUserRamProbe *probe)
{
  if (!probe->read_ok)
    return '.';
  if (!probe->write_ok)
    return 'r';
  if (!probe->k0_ok)
    return 'w';
  return 'W';
}

int main(int argc, char **argv)
{
  volatile VitaMipsShared *shared = vitamips_mips_shared();
  VitaMipsUserRamProbe probe;
  char map[(PROBE_END - PROBE_BASE) / PROBE_STEP + 1u];
  uint32_t address;
  uint32_t ram_end = PROBE_BASE;
  uint32_t contiguous = 1;
  unsigned int index = 0;
  int result;

  (void)argc;
  (void)argv;
  while (!shared->arm_ready) { }

  printf("user ram probe base=%08x step=%08x end=%08x\n",
         (unsigned int)PROBE_BASE, (unsigned int)PROBE_STEP,
         (unsigned int)PROBE_END);
  wait_log_drain(shared);

  result = vitamips_memory_probe_user_ram(PROBE_BASE, 1, &probe);
  printf("base probe result=%d read=%u write=%u k0=%u exec=%u "
         "initial=%08x exec_value=%08x\n",
         result, (unsigned int)probe.read_ok, (unsigned int)probe.write_ok,
         (unsigned int)probe.k0_ok, (unsigned int)probe.exec_ok,
         (unsigned int)probe.initial_value, (unsigned int)probe.exec_value);
  wait_log_drain(shared);
  if (probe.fault_cause || probe.fault_epc)
    printf("base fault cause=%08x epc=%08x badvaddr=%08x\n",
           (unsigned int)probe.fault_cause, (unsigned int)probe.fault_epc,
           (unsigned int)probe.fault_bad_vaddr);
  wait_log_drain(shared);

  for (address = PROBE_BASE; address < PROBE_END; address += PROBE_STEP) {
    /* Announce before touching so a bus hang names its exact address. */
    printf("probe %08x...", (unsigned int)address);
    wait_log_drain(shared);
    result = vitamips_memory_probe_user_ram(address, 0, &probe);
    map[index] = result == 0 ? classify(&probe) : '?';
    printf(" %c initial=%08x\n", map[index],
           (unsigned int)probe.initial_value);
    wait_log_drain(shared);
    if (map[index] == 'W' && contiguous) {
      ram_end = address + PROBE_STEP;
    } else {
      contiguous = 0;
      printf("stopping walk at %08x state=%c fault cause=%08x "
             "badvaddr=%08x\n",
             (unsigned int)address, map[index],
             (unsigned int)probe.fault_cause,
             (unsigned int)probe.fault_bad_vaddr);
      wait_log_drain(shared);
      break;
    }
    index++;
  }

  printf("user ram contiguous rw end=%08x (%u MiB beyond window)\n",
         (unsigned int)ram_end,
         (unsigned int)((ram_end - PROBE_BASE) >> 20));
  wait_log_drain(shared);
  printf("user ram probe complete\n");
  wait_log_drain(shared);
  return 0;
}
