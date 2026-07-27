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

/* Sony's variant is hit-invalidate (0x19): dirty lines are DISCARDED, so a
   caller whose buffer was rewritten by an external producer (GE transfer,
   DMA) after unflushed CPU stores still reads the producer's fresh data.
   VitaMips maps this onto writeback-invalidate (0x1b), which in that exact
   pattern first pushes the stale dirty lines out and CLOBBERS the fresh
   data. Today no such producer exists - the GE backend does not execute
   TRANSFER, so nothing external writes CPU-shadowed buffers - which makes
   the two equivalent for every current caller while never losing writes.
   TRIPWIRE: implementing GE block transfer (sceGuCopyImage) makes the
   difference real; this shim must become a faithful hit-invalidate (with
   Sony's edge-line writeback for partial lines) in the same change. */
void sceKernelDcacheInvalidateRange(const void *address, unsigned int size)
{
  vitamips_cache_writeback_invalidate_range(address, size);
}

void sceKernelIcacheInvalidateAll(void)
{
  vitamips_cache_invalidate_instruction_all();
}
