#ifndef VITAMIPS_GPU_ARENA_H
#define VITAMIPS_GPU_ARENA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Rotating GPU-owned staging arenas with an explicit completion fence per
   arena. GPU command submission is asynchronous: ending a scene returns
   before the GPU has finished reading the vertex/texture bytes that scene
   referenced. Reusing that memory before the GPU is done corrupts
   in-flight geometry or textures. This module tracks, for N rotating
   arenas, which fence value protects each arena's current contents and
   refuses to hand an arena back out until the caller reports that fence
   value complete.

   Fence values are a caller-owned monotonically increasing sequence
   starting at 1; 0 means "no pending GPU reads". Completion is reported by
   passing the highest fence value observed complete so far (e.g. a
   notification word read back from the GPU) -- comparisons are plain
   unsigned `>=`, so callers must keep the sequence monotonic for the
   lifetime of the pool. */

#define VITAMIPS_GPU_ARENA_MAX 8u
#define VITAMIPS_GPU_ARENA_FULL UINT32_MAX

typedef struct VitaMipsGpuArena {
  uint32_t capacity;
  uint32_t cursor;
  /* Fence protecting this arena's current contents; 0 if the arena has no
     outstanding GPU reads (never used, or already retired and observed
     complete). */
  uint32_t fence;
} VitaMipsGpuArena;

typedef struct VitaMipsGpuArenaPool {
  VitaMipsGpuArena arenas[VITAMIPS_GPU_ARENA_MAX];
  uint32_t arena_count;
  uint32_t current;
  int have_current;
} VitaMipsGpuArenaPool;

/* Configure pool with arena_count rotating arenas (<= VITAMIPS_GPU_ARENA_MAX)
   each of the given capacity (opaque units - vertices, bytes, whatever the
   caller reserves). Every arena starts idle (fence 0, cursor 0). */
void vitamips_gpu_arena_pool_init(VitaMipsGpuArenaPool *pool,
                                  uint32_t arena_count, uint32_t capacity);

/* Index of the arena a subsequent acquire() call would examine, whether or
   not it would have to wait. Lets a caller that keeps per-arena completion
   fences outside the pool (e.g. one SceGxmNotification per arena) read the
   right one's completion state before calling acquire(). Returns 0 if the
   pool has never had an arena acquired yet (acquire() always starts at
   arena 0 in that case). */
uint32_t vitamips_gpu_arena_pool_peek_next(const VitaMipsGpuArenaPool *pool);

/* Acquire the next arena in rotation for a new top-level list/frame.
   completed_fence is the highest fence value the caller has observed the
   GPU complete so far. On success returns 0, makes the acquired arena
   current and resets its cursor to 0 (its previous contents are no longer
   referenced by anyone once its fence is complete). If the next arena in
   rotation is still protected by a fence the caller has not observed
   complete, returns -1 without changing which arena is current and, when
   wait_fence is non-NULL, stores that fence value there so the caller can
   wait on it explicitly before retrying. */
int vitamips_gpu_arena_pool_acquire(VitaMipsGpuArenaPool *pool,
                                    uint32_t completed_fence,
                                    uint32_t *wait_fence);

/* Bump-allocate count units from the current arena and return the offset
   within it, or VITAMIPS_GPU_ARENA_FULL if the arena cannot satisfy the
   request (including when no arena has been acquired yet). Used both for
   the first reservation of a list and for continuing an in-progress list
   across a suspend/resume stall -- the cursor is never implicitly reset by
   this call, only by a successful acquire. */
uint32_t vitamips_gpu_arena_pool_reserve(VitaMipsGpuArenaPool *pool,
                                         uint32_t count);

/* Tag the current arena's contents as protected by fence_value: the arena
   must not be handed out again by acquire() until a future call reports
   fence_value complete. */
void vitamips_gpu_arena_pool_retire(VitaMipsGpuArenaPool *pool,
                                    uint32_t fence_value);

/* Index of the arena currently being written, or VITAMIPS_GPU_ARENA_FULL if
   none has been acquired yet. Lets a caller with one staging buffer per
   arena (e.g. N vertex buffers) find the matching backing memory. */
uint32_t vitamips_gpu_arena_pool_current(const VitaMipsGpuArenaPool *pool);

/* Per-entry fence tag usable by caches (e.g. a GXM texture cache) whose
   entries reference GPU-visible memory tied to a specific list's fence. */
typedef struct VitaMipsGpuFenceTag {
  uint32_t fence;
  int tagged;
} VitaMipsGpuFenceTag;

void vitamips_gpu_fence_tag_clear(VitaMipsGpuFenceTag *tag);

void vitamips_gpu_fence_tag_set(VitaMipsGpuFenceTag *tag,
                                uint32_t fence_value);

/* Returns 1 if an entry tagged with tag is safe to evict/overwrite given
   completed_fence (the highest fence value observed complete so far), 0 if
   the GPU may still be reading it. An untagged (or cleared) entry is
   always safe to evict. */
int vitamips_gpu_fence_tag_evictable(const VitaMipsGpuFenceTag *tag,
                                     uint32_t completed_fence);

#ifdef __cplusplus
}
#endif

#endif
