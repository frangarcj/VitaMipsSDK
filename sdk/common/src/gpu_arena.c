#include <vitamips/gpu_arena.h>

#include <stddef.h>

void vitamips_gpu_arena_pool_init(VitaMipsGpuArenaPool *pool,
                                  uint32_t arena_count, uint32_t capacity)
{
  uint32_t i;
  if (!pool)
    return;
  if (arena_count > VITAMIPS_GPU_ARENA_MAX)
    arena_count = VITAMIPS_GPU_ARENA_MAX;
  pool->arena_count = arena_count;
  pool->current = 0u;
  pool->have_current = 0;
  for (i = 0; i < arena_count; i++) {
    pool->arenas[i].capacity = capacity;
    pool->arenas[i].cursor = 0u;
    pool->arenas[i].fence = 0u;
  }
}

uint32_t vitamips_gpu_arena_pool_peek_next(const VitaMipsGpuArenaPool *pool)
{
  if (!pool || pool->arena_count == 0u)
    return 0u;
  if (!pool->have_current)
    return 0u;
  return (pool->current + 1u) % pool->arena_count;
}

int vitamips_gpu_arena_pool_acquire(VitaMipsGpuArenaPool *pool,
                                    uint32_t completed_fence,
                                    uint32_t *wait_fence)
{
  uint32_t next;
  VitaMipsGpuArena *arena;
  if (!pool || pool->arena_count == 0u)
    return -1;
  next = vitamips_gpu_arena_pool_peek_next(pool);
  arena = &pool->arenas[next];
  if (arena->fence != 0u && completed_fence < arena->fence) {
    if (wait_fence)
      *wait_fence = arena->fence;
    return -1;
  }
  arena->cursor = 0u;
  arena->fence = 0u;
  pool->current = next;
  pool->have_current = 1;
  return 0;
}

uint32_t vitamips_gpu_arena_pool_reserve(VitaMipsGpuArenaPool *pool,
                                         uint32_t count)
{
  VitaMipsGpuArena *arena;
  uint32_t offset;
  if (!pool || !pool->have_current)
    return VITAMIPS_GPU_ARENA_FULL;
  arena = &pool->arenas[pool->current];
  if (count > arena->capacity - arena->cursor)
    return VITAMIPS_GPU_ARENA_FULL;
  offset = arena->cursor;
  arena->cursor += count;
  return offset;
}

void vitamips_gpu_arena_pool_retire(VitaMipsGpuArenaPool *pool,
                                    uint32_t fence_value)
{
  if (!pool || !pool->have_current)
    return;
  pool->arenas[pool->current].fence = fence_value;
}

uint32_t vitamips_gpu_arena_pool_current(const VitaMipsGpuArenaPool *pool)
{
  if (!pool || !pool->have_current)
    return VITAMIPS_GPU_ARENA_FULL;
  return pool->current;
}

void vitamips_gpu_fence_tag_clear(VitaMipsGpuFenceTag *tag)
{
  if (!tag)
    return;
  tag->fence = 0u;
  tag->tagged = 0;
}

void vitamips_gpu_fence_tag_set(VitaMipsGpuFenceTag *tag,
                                uint32_t fence_value)
{
  if (!tag)
    return;
  tag->fence = fence_value;
  tag->tagged = 1;
}

int vitamips_gpu_fence_tag_evictable(const VitaMipsGpuFenceTag *tag,
                                     uint32_t completed_fence)
{
  if (!tag || !tag->tagged)
    return 1;
  return completed_fence >= tag->fence;
}
