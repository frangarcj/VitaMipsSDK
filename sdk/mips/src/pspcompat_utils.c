#include <psputils.h>

#include <vitamips/mips/runtime.h>

void sceKernelDcacheWritebackAll(void)
{
  vitamips_cache_writeback_all();
}

void sceKernelDcacheWritebackInvalidateAll(void)
{
  /* VitaMips' full-cache primitive uses Allegrex Hit Writeback Invalidate. */
  vitamips_cache_writeback_all();
}

void sceKernelDcacheWritebackRange(const void *address, unsigned int size)
{
  vitamips_cache_writeback_range(address, size);
}

void sceKernelDcacheWritebackInvalidateRange(const void *address,
                                             unsigned int size)
{
  vitamips_cache_writeback_invalidate_range(address, size);
}
