#include <pspintrman.h>

unsigned int sceKernelCpuSuspendIntr(void)
{
  unsigned int status;
  unsigned int disabled;
  __asm__ volatile("mfc0 %0, $12" : "=r"(status));
  disabled = status & ~1u;
  __asm__ volatile("mtc0 %0, $12\n"
                   "nop\n"
                   "nop\n"
                   "nop\n"
                   :: "r"(disabled) : "memory");
  return status;
}

void sceKernelCpuResumeIntr(unsigned int flags)
{
  if (flags & 1u)
    __asm__ volatile("mtc0 %0, $12\n"
                     "nop\n"
                     "nop\n"
                     "nop\n"
                     :: "r"(flags) : "memory");
}

void sceKernelCpuResumeIntrWithSync(unsigned int flags)
{
  __asm__ volatile("sync" ::: "memory");
  sceKernelCpuResumeIntr(flags);
}

int sceKernelIsCpuIntrSuspended(unsigned int flags)
{
  return (flags & 1u) == 0u;
}

int sceKernelIsCpuIntrEnable(void)
{
  unsigned int status;
  __asm__ volatile("mfc0 %0, $12" : "=r"(status));
  return (int)(status & 1u);
}
