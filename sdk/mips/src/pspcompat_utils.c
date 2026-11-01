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
   caller whose buffer was rewritten by an external producer (GE transfer, DMA)
   after unflushed CPU stores still reads the producer's fresh data. Lines only
   partly inside the range hold unrelated data, so they are written back. */
void sceKernelDcacheInvalidateRange(const void *address, unsigned int size)
{
  uintptr_t start = (uintptr_t)address;
  uintptr_t end = start + size;
  uintptr_t current = start & ~(uintptr_t)63u;
  if (size == 0u)
    return;
  if ((start & 63u) != 0u)
    vitamips_cache_writeback_invalidate_range((const void *)current, 64u);
  if ((end & 63u) != 0u)
    vitamips_cache_writeback_invalidate_range(
        (const void *)(end & ~(uintptr_t)63u), 64u);
  for (; current < (end & ~(uintptr_t)63u); current += 64u) {
    if (current >= start)
      __asm__ volatile ("cache 0x19, 0(%0)" :: "r"(current) : "memory");
  }
}

void sceKernelIcacheInvalidateAll(void)
{
  vitamips_cache_invalidate_instruction_all();
}
