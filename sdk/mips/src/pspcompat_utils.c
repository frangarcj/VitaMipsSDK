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

/* Sony's invalidate-only variant drops clean lines without writing them back.
   VitaMips exposes writeback-invalidate (Allegrex 0x1b) instead: it produces
   the same post-condition - the next load misses and re-reads memory - and
   only differs when the caller deliberately discards dirty lines it wrote
   itself, which is a data-loss pattern no caller should rely on. */
void sceKernelDcacheInvalidateRange(const void *address, unsigned int size)
{
  vitamips_cache_writeback_invalidate_range(address, size);
}

void sceKernelIcacheInvalidateAll(void)
{
  vitamips_cache_invalidate_instruction_all();
}
