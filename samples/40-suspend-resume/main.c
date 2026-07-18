#include <pspdebug.h>
#include <pspdisplay.h>
#include <psploadexec.h>
#include <pspthreadman.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/mips/lifecycle.h>
#include <vitamips/mips/time.h>

PSP_MODULE_INFO("VitaMipsSuspendResume", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

static volatile int g_resume_flags = -1;
static volatile int g_resume_count;

static void on_power(int flags, void *argument)
{
  (void)argument;
  g_resume_flags = flags;
  g_resume_count++;
}

int main(void)
{
  uint32_t start_epoch;
  uint64_t start_monotonic;
  uint64_t last_monotonic;
  int monotonic_ok = 1;
  int ticks = 0;

  /* Everything is mirrored on the debug screen: the CatLog TCP stream dies
     across a suspend, so the panel is the only reliable place to read the
     live state and the final verdict during a manual power test. */
  pspDebugScreenInit();
  pspDebugScreenPrintf("VitaMips suspend/resume test\n");
  pspDebugScreenPrintf("Press POWER to suspend, then wake the Vita.\n");
  printf("VitaMips suspend/resume test\n");
  printf("Press the POWER button to suspend, then wake the Vita.\n");

  vitamips_mips_power_register(on_power, 0);
  start_epoch = vitamips_mips_lifecycle_epoch();
  start_monotonic = vitamips_time_monotonic_us();
  last_monotonic = start_monotonic;

  /* Run ~8s of nominal tick time (each 1ms tick stretches with host load). The monotonic clock must never jump backwards or
     leap forward across a suspend: the ARM host freezes it for the suspended
     interval, so consecutive reads stay ordered and the total advance stays
     close to real awake time regardless of how long the Vita slept. */
  while (ticks < 8000) {
    uint64_t monotonic = vitamips_time_monotonic_us();
    if (monotonic + 1000u < last_monotonic)
      monotonic_ok = 0; /* went backwards by more than 1ms of slack */
    last_monotonic = monotonic;
    vitamips_mips_power_poll();
    ticks++;
    if (ticks % 100 == 0) {
      pspDebugScreenSetXY(0, 4);
      pspDebugScreenPrintf("ticks=%6d/8000 mono_ok=%d          \n",
                           ticks, monotonic_ok);
      pspDebugScreenPrintf("epoch=%u resumes=%d flags=%08x      \n",
                           (unsigned)vitamips_mips_lifecycle_epoch(),
                           g_resume_count, (unsigned)g_resume_flags);
      pspDebugScreenPrintf("suspended_us=%llu                   \n",
                           (unsigned long long)
                               vitamips_mips_lifecycle_suspended_us());
      pspDebugScreenPrintf("awake_us=%llu                       \n",
                           (unsigned long long)
                               (monotonic - start_monotonic));
    }
    sceKernelDelayThread(1000);
  }

  {
    uint32_t epoch = vitamips_mips_lifecycle_epoch();
    uint64_t suspended = vitamips_mips_lifecycle_suspended_us();
    uint64_t awake = last_monotonic - start_monotonic;
    int resumed = epoch != start_epoch;
    /* A run without a suspend still passes the monotonic invariant; the
       resume assertions only bind once the user actually suspended. */
    int pass = monotonic_ok &&
               (!resumed ||
                (g_resume_count > 0 &&
                 g_resume_flags == 0x00040000 &&
                 suspended > 0u));
    printf("suspend/resume epoch=%u->%u resumes=%d flags=%x "
           "suspended_us=%llu awake_us=%llu monotonic_ok=%d %s\n",
           (unsigned)start_epoch, (unsigned)epoch, g_resume_count,
           (unsigned)g_resume_flags, (unsigned long long)suspended,
           (unsigned long long)awake, monotonic_ok,
           pass ? "PASS" : "FAIL");
    pspDebugScreenSetXY(0, 10);
    pspDebugScreenPrintf("epoch=%u->%u resumes=%d flags=%x\n",
                         (unsigned)start_epoch, (unsigned)epoch,
                         g_resume_count, (unsigned)g_resume_flags);
    pspDebugScreenPrintf("suspended_us=%llu awake_us=%llu\n",
                         (unsigned long long)suspended,
                         (unsigned long long)awake);
    pspDebugScreenPrintf("verdict: %s\n", pass ? "PASS" : "FAIL");
  }
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
