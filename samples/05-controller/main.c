#include <pspctrl.h>
#include <pspdebug.h>
#include <psploadexec.h>
#include <pspuser.h>

PSP_MODULE_INFO("VitaMipsController", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

int main(void)
{
  SceCtrlData pad;
  unsigned int previous = ~0u;
  int sample;

  pspDebugScreenInit();
  pspDebugScreenPrintf("VitaMips PSPSDK controller sample\n");
  sceCtrlSetSamplingCycle(0);
  sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

  for (sample = 0; sample < 180; sample++) {
    if (sceCtrlReadBufferPositive(&pad, 1) < 0)
      break;
    if (pad.Buttons != previous || sample % 30 == 0) {
      pspDebugScreenPrintf(
          "pad=%08x L=(%3u,%3u) R=(%3u,%3u) t=%08x\n",
          pad.Buttons, pad.Lx, pad.Ly, pad.Rx, pad.Ry, pad.TimeStamp);
      previous = pad.Buttons;
    }
    if (pad.Buttons & PSP_CTRL_START)
      break;
  }

  sceKernelExitGame();
  return 0;
}
