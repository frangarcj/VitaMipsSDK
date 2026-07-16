#include <stdint.h>
#include <stdio.h>

#include <vitamips/mips/cdram.h>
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
  volatile uint32_t *protection =
      (volatile uint32_t *)(uintptr_t)0xbc000000u;
  VitaMipsCdramUserRegion outer = {0};
  VitaMipsCdramUserRegion overlap = {0};
  uint32_t before;
  uint32_t after_outer;
  uint32_t after_overlap;
  uint32_t after_outer_release;
  uint32_t after_all_release;
  uint32_t outer_ku0;
  uint32_t outer_ku1;
  int acquire_outer;
  int acquire_overlap;
  int release_outer;
  int release_overlap;
  int pass;

  (void)argc;
  (void)argv;
  while (!shared->arm_ready) { }
  before = *protection;
  acquire_outer = vitamips_cdram_user_region_acquire(
      0x08040000u, 0x00080000u, &outer);
  after_outer = *protection;
  acquire_overlap = vitamips_cdram_user_region_acquire(
      0x08080000u, 0x00040000u, &overlap);
  after_overlap = *protection;
  outer_ku0 = (uint32_t)(uintptr_t)outer.ku0;
  outer_ku1 = (uint32_t)(uintptr_t)outer.ku1;
  release_outer = vitamips_cdram_user_region_release(&outer);
  after_outer_release = *protection;
  release_overlap = vitamips_cdram_user_region_release(&overlap);
  after_all_release = *protection;

  printf("CDRAM regions protect=%08x/%08x/%08x/%08x/%08x\n",
         (unsigned int)before, (unsigned int)after_outer,
         (unsigned int)after_overlap, (unsigned int)after_outer_release,
         (unsigned int)after_all_release);
  wait_log_drain(shared);
  printf("lifecycle acquire=%d/%d release=%d/%d aliases=%08x/%08x\n",
         acquire_outer, acquire_overlap, release_outer, release_overlap,
         (unsigned int)outer_ku0, (unsigned int)outer_ku1);
  wait_log_drain(shared);
  pass = acquire_outer == 0 && acquire_overlap == 0 &&
         release_outer == 0 && release_overlap == 0 &&
         outer_ku0 == 0x08040000u && outer_ku1 == 0x48040000u &&
         before == 0xccccccccu && after_outer == 0xcccccffcu &&
         after_overlap == after_outer &&
         after_outer_release == 0xcccccfccu &&
         after_all_release == before;
  printf("CDRAM overlapping region lifecycle %s\n", pass ? "PASS" : "FAIL");
  wait_log_drain(shared);
  return pass ? 0 : 1;
}
