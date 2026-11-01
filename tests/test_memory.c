#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <vitamips/memory.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

int main(void)
{
  VitaMipsBumpHeap heap;
  VitaMipsCdramAllocator arena;
  void *previous;
  uint32_t offset;

  CHECK(vitamips_bump_heap_init(&heap, 0x1000u, 0x1100u));
  CHECK(vitamips_bump_sbrk(&heap, 16, &previous));
  CHECK((uintptr_t)previous == 0x1000u && heap.current == 0x1010u);
  CHECK(vitamips_bump_sbrk(&heap, 0xf0, &previous));
  CHECK(heap.current == 0x1100u);
  CHECK(!vitamips_bump_sbrk(&heap, 1, &previous));
  CHECK(heap.current == 0x1100u);
  CHECK(vitamips_bump_sbrk(&heap, -0x100, &previous));
  CHECK(heap.current == 0x1000u);
  CHECK(!vitamips_bump_sbrk(&heap, -1, &previous));
  CHECK(!vitamips_bump_heap_init(&heap, 2, 1));
  CHECK(vitamips_malloc_heap_start(0x7e0u) == 0x7e8u);
  CHECK(vitamips_malloc_heap_start(0x7e8u) == 0x7e8u);
  CHECK(vitamips_malloc_heap_start(0x7e9u) == 0x7f8u);

  CHECK(vitamips_cdram_allocator_init(&arena, 0x1003u, 0x100u));
  CHECK(vitamips_cdram_alloc(&arena, 16, 16, &offset));
  CHECK(offset == 0x1010u);
  CHECK(vitamips_cdram_alloc(&arena, 1, 64, &offset));
  CHECK(offset == 0x1040u);
  CHECK(!vitamips_cdram_alloc(&arena, 1, 3, &offset));
  CHECK(!vitamips_cdram_alloc(&arena, 0x100u, 1, &offset));
  vitamips_cdram_allocator_reset(&arena);
  CHECK(arena.current == arena.start);
  CHECK(!vitamips_cdram_allocator_init(&arena, UINT32_MAX, 2));

  puts("ok: local heap and CDRAM allocator bounds");
  return 0;
}
