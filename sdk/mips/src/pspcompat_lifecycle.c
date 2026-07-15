#include <psploadexec.h>
#include <vitamips/mips/runtime.h>

void sceKernelExitGame(void)
{
  vitamips_mips_exit(0);
}
