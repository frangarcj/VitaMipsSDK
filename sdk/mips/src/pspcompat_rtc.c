#include <psprtc.h>

#include <vitamips/mips/time.h>

/* PSP RTC ticks are microseconds; the compat clock reuses the monotonic
   microsecond source that already backs ThreadMan and display timing. */

u32 sceRtcGetTickResolution(void)
{
  return 1000000u;
}

int sceRtcGetCurrentTick(u64 *tick)
{
  if (tick == 0)
    return -1;
  *tick = vitamips_time_monotonic_us();
  return 0;
}
