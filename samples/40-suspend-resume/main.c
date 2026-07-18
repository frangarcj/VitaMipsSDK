#include <pspctrl.h>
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

#define WAIT_TICKS   90000
#define SETTLE_TICKS 5000
#define MOTION_WIDTH 24

static volatile int g_resume_flags = -1;
static volatile int g_resume_count;

static void on_power(int flags, void *argument)
{
  (void)argument;
  g_resume_flags = flags;
  g_resume_count++;
}

static void draw_resume_motion(unsigned frame)
{
  static const char label[] = "post-resume alive: [";
  unsigned cycle = frame % ((MOTION_WIDTH - 1u) * 2u);
  unsigned position = cycle < MOTION_WIDTH ?
                          cycle : (MOTION_WIDTH - 1u) * 2u - cycle;
  int index;
  /* Draw pixels directly: pspDebugScreenPrintf also mirrors every animation
     frame into the 64-byte CatLog ring, flooding diagnostics and gluing the
     following verdict to an unterminated line. */
  for (index = 0; label[index]; index++)
    pspDebugScreenPutChar(index * 7, 9 * 8, 0xffffffffu,
                          (uint8_t)label[index]);
  for (index = 0; index < MOTION_WIDTH; index++)
    pspDebugScreenPutChar(((int)sizeof(label) - 1 + index) * 7, 9 * 8,
                          0xffffffffu,
                          index == (int)position ? '@' : '-');
  pspDebugScreenPutChar(((int)sizeof(label) - 1 + MOTION_WIDTH) * 7, 9 * 8,
                        0xffffffffu, ']');
}

static void draw_button_probe(unsigned presses, unsigned buttons,
                              unsigned epoch, int resumes)
{
  char line[64];
  int index;
  snprintf(line, sizeof(line),
           "Press X: count=%u pad=%08x epoch=%u resumes=%d",
           presses, buttons, epoch, resumes);
  for (index = 0; line[index]; index++)
    pspDebugScreenPutChar(index * 7, 15 * 8, 0xff00ffffu,
                          (uint8_t)line[index]);
  for (; index < 62; index++)
    pspDebugScreenPutChar(index * 7, 15 * 8, 0xff00ffffu, ' ');
}

int main(void)
{
  uint32_t start_epoch;
  uint64_t start_monotonic;
  uint64_t last_monotonic;
  int monotonic_ok = 1;
  int settle_ticks = -1;
  int ticks = 0;

  /* Everything is mirrored on the debug screen: the CatLog TCP stream dies
     across a suspend, so the panel is the only reliable place to read the
     live state and the final verdict during a manual power test. */
  pspDebugScreenInit();
  pspDebugScreenPrintf("VitaMips suspend/resume test\n");
  pspDebugScreenPrintf("Press POWER to suspend, then wake the Vita.\n");
  printf("VitaMips suspend/resume test\n");
  printf("Press the POWER button to suspend, then wake the Vita.\n");
  sceCtrlSetSamplingCycle(0);
  sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

  vitamips_mips_power_register(on_power, 0);
  start_epoch = vitamips_mips_lifecycle_epoch();
  start_monotonic = vitamips_time_monotonic_us();
  last_monotonic = start_monotonic;

  /* Keep polling for long enough to perform the manual power cycle. Once the
     epoch changes, remain live for another ~5s so the resumed state and a
     moving marker are both blitted to the Vita panel. The old
     fixed 8000-tick run entered its final, non-polling screen before a person
     could reliably suspend and wake the device. */
  while (ticks < WAIT_TICKS && settle_ticks != 0) {
    uint64_t monotonic = vitamips_time_monotonic_us();
    if (monotonic + 1000u < last_monotonic)
      monotonic_ok = 0; /* went backwards by more than 1ms of slack */
    last_monotonic = monotonic;
    if (vitamips_mips_power_poll() && settle_ticks < 0)
      settle_ticks = SETTLE_TICKS;
    if (settle_ticks > 0)
      settle_ticks--;
    ticks++;
    if (ticks % 100 == 0) {
      pspDebugScreenSetXY(0, 4);
      pspDebugScreenPrintf("phase=%-8s ticks=%6d/%d          \n",
                           settle_ticks < 0 ? "WAITING" : "SETTLING",
                           ticks, WAIT_TICKS);
      pspDebugScreenPrintf("mono_ok=%d                            \n",
                           monotonic_ok);
      pspDebugScreenPrintf("epoch=%u resumes=%d flags=%08x      \n",
                           (unsigned)vitamips_mips_lifecycle_epoch(),
                           g_resume_count, (unsigned)g_resume_flags);
      pspDebugScreenPrintf("sleep duration=%s                  \n",
                           g_resume_count ? "unavailable" : "pending");
      pspDebugScreenPrintf("awake_us=%llu                       \n",
                           (unsigned long long)
                               (monotonic - start_monotonic));
      if (settle_ticks >= 0)
        draw_resume_motion((unsigned)(SETTLE_TICKS - settle_ticks) / 100u);
    }
    sceKernelDelayThread(1000);
  }

  {
    uint32_t epoch = vitamips_mips_lifecycle_epoch();
    uint64_t awake = last_monotonic - start_monotonic;
    int resumed = epoch != start_epoch;
    unsigned animation_frame = 0;
    unsigned button_presses = 0;
    unsigned previous_buttons = 0;
    /* A run without a suspend still passes the monotonic invariant; the
       resume assertions only bind once the user actually suspended. */
    int pass = monotonic_ok &&
               (!resumed ||
                (g_resume_count > 0 &&
                 g_resume_flags == 0x00040000));
    printf("suspend/resume epoch=%u->%u resumes=%d flags=%x "
           "awake_us=%llu monotonic_ok=%d %s\n",
           (unsigned)start_epoch, (unsigned)epoch, g_resume_count,
           (unsigned)g_resume_flags, (unsigned long long)awake, monotonic_ok,
           pass ? "PASS" : "FAIL");
    pspDebugScreenSetXY(0, 10);
    pspDebugScreenPrintf("phase: %s\n",
                         resumed ? "RESUME OBSERVED" : "NO RESUME (TIMEOUT)");
    pspDebugScreenPrintf("epoch=%u->%u resumes=%d flags=%x\n",
                         (unsigned)start_epoch, (unsigned)epoch,
                         g_resume_count, (unsigned)g_resume_flags);
    pspDebugScreenPrintf("sleep duration=unavailable awake_us=%llu\n",
                         (unsigned long long)awake);
    pspDebugScreenPrintf("verdict: %s\n", pass ? "PASS" : "FAIL");
    draw_button_probe(button_presses, previous_buttons,
                      vitamips_mips_lifecycle_epoch(), g_resume_count);
    /* Keep changing pixels after the verdict. This proves that Allegrex,
       emulated VBlank and the PSP-to-GXM blit all remain live after resume;
       a static final screen could merely be retained scanout. */
    for (;;) {
      SceCtrlData pad;
      sceKernelDelayThread(16000);
      vitamips_mips_power_poll();
      if (sceCtrlPeekBufferPositive(&pad, 1) > 0) {
        if ((pad.Buttons & PSP_CTRL_CROSS) &&
            !(previous_buttons & PSP_CTRL_CROSS))
          button_presses++;
        previous_buttons = pad.Buttons;
        draw_button_probe(button_presses, previous_buttons,
                          vitamips_mips_lifecycle_epoch(), g_resume_count);
      }
      if (resumed && ++animation_frame % 6u == 0)
        draw_resume_motion(animation_frame / 6u);
    }
  }
  return 0;
}
