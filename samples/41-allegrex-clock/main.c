#include <pspctrl.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <psploadexec.h>
#include <psppower.h>
#include <pspthreadman.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

PSP_MODULE_INFO("VitaMipsAllegrexClock", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* End-to-end validation of the SDK's scePower clock control.
 *
 * Sweeps the normal PSP-plugin presets through scePowerSetClockFrequency (the
 * pspsdk API boundary, backed by the clock-domain-ratio path) and measures the
 * REAL execution speed with an un-foldable asm spin timed against the Vita
 * vblank (which is independent of the Allegrex clock). If "meas" tracks the
 * requested CPU MHz, the API changes the real clock; the scePower readback
 * confirms the register round-trip. Base is host-locked at 333, so nothing
 * exceeds it. Exits after one pass (runner deadline), like the other samples. */

#define COLOR 0xffffffffu
#define SPIN_ITERS 20000000u
#define SETTLE_VBLANKS 4

static int g_row;

static void draw_text(int col, int row, const char *s)
{
  int i;
  for (i = 0; s[i]; i++)
    pspDebugScreenPutChar((col + i) * 7, row * 8, COLOR, (uint8_t)s[i]);
}

static uint32_t spin_vblanks(void)
{
  uint32_t start;
  uint32_t i = SPIN_ITERS;
  start = sceDisplayGetVcount();
  while (sceDisplayGetVcount() == start)
    ;
  start = sceDisplayGetVcount();
  __asm__ volatile("1:\n  addiu %0,%0,-1\n  bnez %0,1b\n  nop\n"
                   : "+r"(i)
                   :
                   : "memory");
  return (uint32_t)(sceDisplayGetVcount() - start);
}

int main(void)
{
  static const struct { short pll, cpu, bus; } presets[] = {
    { 66,  66,  33}, {100, 100,  50}, {133, 133,  66}, {166, 166,  83},
    {222, 222, 111}, {266, 266, 133}, {300, 300, 150}, {333, 333, 166},
  };
  int n = (int)(sizeof(presets) / sizeof(presets[0]));
  uint32_t ref_vb;
  int i;
  char line[80];

  pspDebugScreenInit();
  sceCtrlSetSamplingCycle(0);
  sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
  pspDebugScreenPrintf("VitaMips scePower clock validation\n");

  ref_vb = spin_vblanks();
  if (ref_vb == 0)
    ref_vb = 1;
  printf("[MIPS] ref cpu=%d bus=%d vb=%u (=333MHz)\n",
         scePowerGetCpuClockFrequency(), scePowerGetBusClockFrequency(),
         (unsigned)ref_vb);

  for (i = 0; i < n; i++) {
    int rc;
    uint32_t vb;
    int meas;
    int rd_cpu;
    int rd_bus;
    int s;

    rc = scePowerSetClockFrequency(presets[i].pll, presets[i].cpu,
                                   presets[i].bus);
    for (s = 0; s < SETTLE_VBLANKS; s++)
      sceDisplayWaitVblankStart();

    vb = spin_vblanks();
    if (vb == 0)
      vb = 1;
    meas = (int)((uint64_t)333 * ref_vb / vb);
    rd_cpu = scePowerGetCpuClockFrequency();
    rd_bus = scePowerGetBusClockFrequency();

    snprintf(line, sizeof(line),
             "req cpu=%3d bus=%3d rc=%d  read=%3d/%3d  meas=%4d MHz",
             presets[i].cpu, presets[i].bus, rc, rd_cpu, rd_bus, meas);
    draw_text(0, 3 + g_row++, line);
    printf("[MIPS] req cpu=%d bus=%d rc=%08x read=%d/%d meas=%d vb=%u\n",
           presets[i].cpu, presets[i].bus, (unsigned)rc, rd_cpu, rd_bus, meas,
           (unsigned)vb);
  }

  /* Leave it at the PSP default. */
  scePowerSetClockFrequency(222, 222, 111);
  printf("[MIPS] validation done\n");
  draw_text(0, 3 + g_row + 1, "done");

  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
