#include <psploadexec.h>
#include <pspthreadman.h>

#include <stdint.h>

#include <vitamips/mips/runtime.h>
#include <vitamips/mips/time.h>

void sceKernelExitGame(void)
{
  vitamips_mips_exit(0);
}

int sceKernelDelayThread(SceUInt delay)
{
  uint64_t start;
  if (!delay)
    return 0;
  start = vitamips_time_monotonic_us();
  while (vitamips_time_monotonic_us() - start < (uint64_t)delay)
    __asm__ volatile ("nop");
  return 0;
}

int sceKernelDelayThreadCB(SceUInt delay)
{
  return sceKernelDelayThread(delay);
}
