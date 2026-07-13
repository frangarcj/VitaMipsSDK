#include <pspdebug.h>
#include <pspdisplay.h>
#include <psploadexec.h>
#include <pspuser.h>

PSP_MODULE_INFO("VitaMipsDisplay", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

int main(void)
{
  unsigned int before;
  unsigned int after;
  int pulse;

  pspDebugScreenInit();
  pspDebugScreenPrintf("VitaMips sceDisplay/VBlank sample\n");
  before = sceDisplayGetVcount();
  for (pulse = 0; pulse < 3; pulse++)
    sceDisplayWaitVblankStart();
  after = sceDisplayGetVcount();
  pspDebugScreenPrintf("vblank before=%u after=%u delta=%u %s\n",
                       before, after, after - before,
                       after - before >= 3 && after - before < 10 ?
                       "PASS" : "FAIL");
  sceKernelExitGame();
  return 0;
}
