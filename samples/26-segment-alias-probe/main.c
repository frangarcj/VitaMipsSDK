#include <stdint.h>
#include <stdio.h>

#include <vitamips/mips/runtime.h>

#define PROBE_PHYSICAL 0x08040000u
#define PROBE_KU0      0x08040000u
#define PROBE_KU1      0x48040000u
#define PROBE_K0       0x88040000u
#define PROBE_K1       0xa8040000u
#define PROBE_WORDS    16u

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
  volatile uint32_t *ku0 = (volatile uint32_t *)(uintptr_t)PROBE_KU0;
  volatile uint32_t *ku1 = (volatile uint32_t *)(uintptr_t)PROBE_KU1;
  volatile uint32_t *k0 = (volatile uint32_t *)(uintptr_t)PROBE_K0;
  volatile uint32_t *k1 = (volatile uint32_t *)(uintptr_t)PROBE_K1;
  uint32_t saved[PROBE_WORDS];
  uint32_t k1_control;
  uint32_t ku1_read;
  uint32_t k1_from_ku1;
  uint32_t k1_from_k0;
  uint32_t k1_from_ku0;
  uint32_t index;
  int pass;

  (void)argc;
  (void)argv;
  while (!shared->arm_ready) { }
  for (index = 0u; index < PROBE_WORDS; ++index)
    saved[index] = k1[index];

  k1[0] = 0x4b315052u;
  __asm__ volatile ("sync" ::: "memory");
  k1_control = k1[0];
  ku1_read = ku1[0];
  ku1[0] = 0x4b553152u;
  __asm__ volatile ("sync" ::: "memory");
  k1_from_ku1 = k1[0];

  k0[0] = 0x4b304352u;
  vitamips_cache_writeback_range((const void *)(uintptr_t)PROBE_K0, 4u);
  k1_from_k0 = k1[0];

  ku0[0] = 0x4b553052u;
  vitamips_cache_writeback_range((const void *)(uintptr_t)PROBE_KU0, 4u);
  k1_from_ku0 = k1[0];

  /* Remove both possible dirty cached aliases before restoring physical CDRAM
     through K1. The whole dedicated line is restored, not just the test word. */
  vitamips_cache_writeback_invalidate_range(
      (const void *)(uintptr_t)PROBE_K0, 64u);
  vitamips_cache_writeback_invalidate_range(
      (const void *)(uintptr_t)PROBE_KU0, 64u);
  for (index = 0u; index < PROBE_WORDS; ++index)
    k1[index] = saved[index];
  __asm__ volatile ("sync" ::: "memory");

  pass = k1_control == 0x4b315052u && ku1_read == 0x4b315052u &&
         k1_from_ku1 == 0x4b553152u && k1_from_k0 == 0x4b304352u &&
         k1_from_ku0 == 0x4b553052u;
  printf("segment alias probe phys=%08x\n", (unsigned int)PROBE_PHYSICAL);
  wait_log_drain(shared);
  printf("K1=%08x KU1read=%08x KU1write=%08x\n",
         (unsigned int)k1_control, (unsigned int)ku1_read,
         (unsigned int)k1_from_ku1);
  wait_log_drain(shared);
  printf("K0wb=%08x KU0wb=%08x restored=%08x %s\n",
         (unsigned int)k1_from_k0, (unsigned int)k1_from_ku0,
         (unsigned int)k1[0], pass ? "PASS" : "FAIL");
  wait_log_drain(shared);
  return pass ? 0 : 1;
}
