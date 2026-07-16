#include <stdint.h>
#include <stdio.h>

#include <vitamips/mips/runtime.h>

#define PROBE_KU1_ADDRESS 0x48040000u

int main(int argc, char **argv)
{
  volatile VitaMipsShared *shared = vitamips_mips_shared();
  volatile const uint32_t *ku1 =
      (volatile const uint32_t *)(uintptr_t)PROBE_KU1_ADDRESS;
  volatile uint32_t value;

  (void)argc;
  (void)argv;
  while (!shared->arm_ready) { }
  printf("KU1 read fault probe address=%08x\n",
         (unsigned int)PROBE_KU1_ADDRESS);
  shared->last_error = 0x150;
  __asm__ volatile ("sync" ::: "memory");
  value = *ku1;
  printf("KU1 unexpectedly readable: %08x FAIL\n", (unsigned int)value);
  return 1;
}
