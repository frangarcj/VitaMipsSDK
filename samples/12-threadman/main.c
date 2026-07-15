#include <pspdebug.h>
#include <pspdisplay.h>
#include <psploadexec.h>
#include <pspthreadman.h>
#include <pspuser.h>

#include <stdint.h>

PSP_MODULE_INFO("VitaMipsThreadMan", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

static volatile uint32_t g_events[8];
static volatile uint32_t g_event_count;

static int worker(SceSize argument_size, void *argument)
{
  uint32_t tag = argument_size == sizeof(tag) ? *(uint32_t *)argument : 0;
  double preserved = (double)tag + 0.25;
  int pass;
  g_events[g_event_count++] = tag;
  sceKernelDelayThread(2000);
  pass = preserved > (double)tag + 0.24 &&
         preserved < (double)tag + 0.26;
  g_events[g_event_count++] = tag + (pass ? 10u : 100u);
  return pass ? (int)tag : -1;
}

int main(void)
{
  uint32_t first = 1;
  uint32_t second = 2;
  SceUID a;
  SceUID b;
  int pass;

  pspDebugScreenInit();
  pspDebugScreenPrintf("VitaMips cooperative ThreadMan\n");
  a = sceKernelCreateThread("worker-a", worker, 24, 0x2000,
                            PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, 0);
  b = sceKernelCreateThread("worker-b", worker, 24, 0x2000,
                            PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, 0);
  if (a >= 0)
    sceKernelStartThread(a, sizeof(first), &first);
  if (b >= 0)
    sceKernelStartThread(b, sizeof(second), &second);
  if (a >= 0)
    sceKernelWaitThreadEnd(a, 0);
  if (b >= 0)
    sceKernelWaitThreadEnd(b, 0);

  pass = a >= 0 && b >= 0 && g_event_count == 4u &&
         g_events[0] == 1u && g_events[1] == 2u &&
         g_events[2] == 11u && g_events[3] == 12u &&
         sceKernelGetThreadExitStatus(a) == 1 &&
         sceKernelGetThreadExitStatus(b) == 2;
  pspDebugScreenPrintf("events=%lu,%lu,%lu,%lu count=%lu %s\n",
                       (unsigned long)g_events[0],
                       (unsigned long)g_events[1],
                       (unsigned long)g_events[2],
                       (unsigned long)g_events[3],
                       (unsigned long)g_event_count,
                       pass ? "PASS" : "FAIL");
  if (a >= 0)
    sceKernelDeleteThread(a);
  if (b >= 0)
    sceKernelDeleteThread(b);
  sceDisplayWaitVblankStart();
  sceKernelExitGame();
  return pass ? 0 : 1;
}
