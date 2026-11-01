#ifndef VITAMIPS_MEMORY_H
#define VITAMIPS_MEMORY_H

#include <stddef.h>
#include <stdint.h>

typedef struct VitaMipsBumpHeap {
  uintptr_t start;
  uintptr_t current;
  uintptr_t end;
} VitaMipsBumpHeap;

static inline int vitamips_bump_heap_init(VitaMipsBumpHeap *heap,
                                          uintptr_t start, uintptr_t end)
{
  if (!heap || start > end)
    return 0;
  heap->start = start;
  heap->current = start;
  heap->end = end;
  return 1;
}

/* First address >= start that newlib's malloc can use without aligning.
   Its chunks sit 8 bytes before their 16-aligned payload, and its first
   extension asks sbrk for exactly nb + MINSIZE, topped up to a page. A
   misaligned start loses 8 bytes to alignment; when that request also ends
   on a page boundary nothing tops it up, the chunk no longer fits and malloc
   returns NULL however much heap is free. */
static inline uintptr_t vitamips_malloc_heap_start(uintptr_t start)
{
  return ((start + 7u) & ~(uintptr_t)15u) + 8u;
}

static inline int vitamips_bump_sbrk(VitaMipsBumpHeap *heap,
                                     ptrdiff_t increment, void **previous)
{
  uintptr_t decrease;
  if (!heap || !previous || heap->current < heap->start ||
      heap->current > heap->end)
    return 0;
  *previous = (void *)heap->current;
  if (increment >= 0) {
    if ((uintptr_t)increment > heap->end - heap->current)
      return 0;
    heap->current += (uintptr_t)increment;
    return 1;
  }
  /* This form is defined even for PTRDIFF_MIN. */
  decrease = (uintptr_t)(-(increment + 1)) + 1u;
  if (decrease > heap->current - heap->start)
    return 0;
  heap->current -= decrease;
  return 1;
}

typedef struct VitaMipsCdramAllocator {
  uint32_t start;
  uint32_t current;
  uint32_t end;
} VitaMipsCdramAllocator;

static inline int vitamips_cdram_allocator_init(VitaMipsCdramAllocator *arena,
                                                uint32_t offset,
                                                uint32_t size)
{
  if (!arena || size > UINT32_MAX - offset)
    return 0;
  arena->start = offset;
  arena->current = offset;
  arena->end = offset + size;
  return 1;
}

static inline void vitamips_cdram_allocator_reset(VitaMipsCdramAllocator *arena)
{
  if (arena)
    arena->current = arena->start;
}

static inline int vitamips_cdram_alloc(VitaMipsCdramAllocator *arena,
                                       uint32_t size, uint32_t alignment,
                                       uint32_t *offset)
{
  uint32_t aligned;
  uint32_t mask;
  if (!arena || !offset || alignment == 0 ||
      (alignment & (alignment - 1u)) != 0 ||
      arena->current < arena->start || arena->current > arena->end)
    return 0;
  mask = alignment - 1u;
  if (arena->current > UINT32_MAX - mask)
    return 0;
  aligned = (arena->current + mask) & ~mask;
  if (aligned > arena->end || size > arena->end - aligned)
    return 0;
  *offset = aligned;
  arena->current = aligned + size;
  return 1;
}

#endif
