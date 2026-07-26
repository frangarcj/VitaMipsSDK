#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/gpu_arena.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

#define ARENA_COUNT 3u
#define ARENA_CAPACITY 4u

/* Flat backing store standing in for gxm->ge_vertices: arena N owns the
   slice [N*ARENA_CAPACITY, (N+1)*ARENA_CAPACITY). Each "list" writes a
   distinguishable byte pattern so a test can tell whether an arena's
   previous contents survived or were overwritten. */
static uint8_t storage[ARENA_COUNT * ARENA_CAPACITY];

static void write_pattern(uint32_t arena_index, uint32_t offset,
                          uint32_t count, uint8_t pattern)
{
  uint32_t i;
  for (i = 0; i < count; i++)
    storage[arena_index * ARENA_CAPACITY + offset + i] = pattern;
}

static int arena_is(uint32_t arena_index, uint8_t pattern)
{
  uint32_t i;
  for (i = 0; i < ARENA_CAPACITY; i++)
    if (storage[arena_index * ARENA_CAPACITY + i] != pattern)
      return 0;
  return 1;
}

int main(void)
{
  VitaMipsGpuArenaPool pool;
  uint32_t wait_fence;
  uint32_t offset;
  uint32_t completed = 0u;

  memset(storage, 0, sizeof(storage));
  vitamips_gpu_arena_pool_init(&pool, ARENA_COUNT, ARENA_CAPACITY);
  CHECK(pool.arena_count == ARENA_COUNT);
  CHECK(vitamips_gpu_arena_pool_current(&pool) == VITAMIPS_GPU_ARENA_FULL);
  /* Before any acquire, peek_next must agree with where acquire() starts:
     arena 0. This lets a caller read the right per-arena hardware fence
     before ever calling acquire. */
  CHECK(vitamips_gpu_arena_pool_peek_next(&pool) == 0u);

  /* Reserve before any acquire fails cleanly instead of writing OOB. */
  CHECK(vitamips_gpu_arena_pool_reserve(&pool, 1u) ==
        VITAMIPS_GPU_ARENA_FULL);

  /* Lists 1..3 rotate through the three fresh arenas without waiting. */
  CHECK(vitamips_gpu_arena_pool_acquire(&pool, completed, &wait_fence) == 0);
  CHECK(vitamips_gpu_arena_pool_current(&pool) == 0u);
  offset = vitamips_gpu_arena_pool_reserve(&pool, ARENA_CAPACITY);
  CHECK(offset == 0u);
  write_pattern(0u, offset, ARENA_CAPACITY, 0xAAu);
  vitamips_gpu_arena_pool_retire(&pool, 1u);

  CHECK(vitamips_gpu_arena_pool_acquire(&pool, completed, &wait_fence) == 0);
  CHECK(vitamips_gpu_arena_pool_current(&pool) == 1u);
  offset = vitamips_gpu_arena_pool_reserve(&pool, ARENA_CAPACITY);
  write_pattern(1u, offset, ARENA_CAPACITY, 0xBBu);
  vitamips_gpu_arena_pool_retire(&pool, 2u);

  CHECK(vitamips_gpu_arena_pool_acquire(&pool, completed, &wait_fence) == 0);
  CHECK(vitamips_gpu_arena_pool_current(&pool) == 2u);
  offset = vitamips_gpu_arena_pool_reserve(&pool, ARENA_CAPACITY);
  write_pattern(2u, offset, ARENA_CAPACITY, 0xCCu);
  vitamips_gpu_arena_pool_retire(&pool, 3u);

  CHECK(arena_is(0u, 0xAAu));
  CHECK(arena_is(1u, 0xBBu));
  CHECK(arena_is(2u, 0xCCu));

  /* List 4 wants arena 0 again, but the GPU has not yet been observed to
     finish fence 1 (the fence protecting arena 0's contents). acquire must
     refuse, report the fence to wait on, and must NOT touch arena 0 or
     change which arena is current. peek_next tells the caller which
     arena's hardware fence to actually wait on. */
  CHECK(vitamips_gpu_arena_pool_peek_next(&pool) == 0u);
  CHECK(vitamips_gpu_arena_pool_acquire(&pool, completed, &wait_fence) == -1);
  CHECK(wait_fence == 1u);
  CHECK(vitamips_gpu_arena_pool_current(&pool) == 2u);
  CHECK(arena_is(0u, 0xAAu));

  /* GPU completion for fence 1 is now observed (as if a notification word
     was polled/waited on). The arena becomes reusable and rotation
     proceeds; overwriting it proves it was really released. */
  completed = 1u;
  CHECK(vitamips_gpu_arena_pool_acquire(&pool, completed, &wait_fence) == 0);
  CHECK(vitamips_gpu_arena_pool_current(&pool) == 0u);
  offset = vitamips_gpu_arena_pool_reserve(&pool, ARENA_CAPACITY);
  CHECK(offset == 0u);
  write_pattern(0u, offset, ARENA_CAPACITY, 0xDDu);
  CHECK(arena_is(0u, 0xDDu));
  vitamips_gpu_arena_pool_retire(&pool, 4u);

  /* Arena-full: a reservation larger than the remaining capacity fails
     without corrupting the cursor. */
  CHECK(vitamips_gpu_arena_pool_reserve(&pool, ARENA_CAPACITY + 1u) ==
        VITAMIPS_GPU_ARENA_FULL);

  /* Incremental suspend/resume: a list that stalls mid-way keeps writing
     into the same arena at the preserved cursor instead of the caller
     re-acquiring (mirrors ge_suspend_list/ge_resume_list, which must not
     reset ge_vertex_cursor). Two half-sized reserves must land back to
     back with no gap and no overwrite of the first half. */
  completed = 2u;
  CHECK(vitamips_gpu_arena_pool_acquire(&pool, completed, &wait_fence) == 0);
  CHECK(vitamips_gpu_arena_pool_current(&pool) == 1u);
  offset = vitamips_gpu_arena_pool_reserve(&pool, ARENA_CAPACITY / 2u);
  CHECK(offset == 0u);
  write_pattern(1u, offset, ARENA_CAPACITY / 2u, 0xE0u);
  /* -- suspend boundary: end_list/suspend_list happens here in the real
     GXM wiring, but the arena is not released and cursor is untouched -- */
  offset = vitamips_gpu_arena_pool_reserve(&pool, ARENA_CAPACITY / 2u);
  CHECK(offset == ARENA_CAPACITY / 2u);
  write_pattern(1u, offset, ARENA_CAPACITY / 2u, 0xE1u);
  CHECK(storage[1u * ARENA_CAPACITY + 0u] == 0xE0u);
  CHECK(storage[1u * ARENA_CAPACITY + ARENA_CAPACITY / 2u] == 0xE1u);
  vitamips_gpu_arena_pool_retire(&pool, 5u);

  /* Per-entry texture-cache fence tags: an entry stays protected until its
     own fence is reported complete, independent of the arena rotation
     above. */
  {
    VitaMipsGpuFenceTag tag;
    vitamips_gpu_fence_tag_clear(&tag);
    CHECK(vitamips_gpu_fence_tag_evictable(&tag, 0u) == 1);
    vitamips_gpu_fence_tag_set(&tag, 9u);
    CHECK(vitamips_gpu_fence_tag_evictable(&tag, 0u) == 0);
    CHECK(vitamips_gpu_fence_tag_evictable(&tag, 8u) == 0);
    CHECK(vitamips_gpu_fence_tag_evictable(&tag, 9u) == 1);
    CHECK(vitamips_gpu_fence_tag_evictable(&tag, 10u) == 1);
    vitamips_gpu_fence_tag_clear(&tag);
    CHECK(vitamips_gpu_fence_tag_evictable(&tag, 0u) == 1);
  }

  puts("ok: rotating fenced GPU staging arenas");
  return 0;
}
