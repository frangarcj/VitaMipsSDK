#ifndef VITAMIPS_ARM_VITA_GXM_H
#define VITAMIPS_ARM_VITA_GXM_H

#include <stdint.h>

#include <vitamips/ge.h>

typedef struct VitaMipsVitaGxm VitaMipsVitaGxm;

int vitamips_vita_gxm_create(VitaMipsVitaGxm **out);
void vitamips_vita_gxm_destroy(VitaMipsVitaGxm *gxm);
int vitamips_vita_gxm_map_shared_cdram(VitaMipsVitaGxm *gxm, void *base,
                                       uint32_t size);
/* Second block of guest RAM above the hole (see rpc_contract.h). */
int vitamips_vita_gxm_map_shared_high(VitaMipsVitaGxm *gxm, void *base,
                                      uint32_t size);
/* Nonzero when the GPU can reach this whole range of shared memory. */
int vitamips_vita_gxm_shared_contains(const VitaMipsVitaGxm *gxm,
                                      const void *pixels, uint32_t bytes);
#ifdef VITAMIPS_GE_FORMAT_PROBE
void vitamips_vita_gxm_probe_palette_formats(void *data, void *palette);
#endif

/* 60Hz scanout of a CPU-drawn PSP framebuffer: one GPU quad sampling the
   framebuffer bytes zero-copy (strided linear texture). This is the display
   controller emulation; the CPU conversion blit below survives only as a
   fallback when the shader compiler is unavailable. */
int vitamips_vita_gxm_scanout_memory(VitaMipsVitaGxm *gxm, const void *pixels,
                                     uint32_t width, uint32_t height,
                                     uint32_t stride_pixels,
                                     uint32_t pixel_format);
/* scanout_memory again for a vblank it skipped: 2 if the mutex is still held. */
int vitamips_vita_gxm_scanout_retry(VitaMipsVitaGxm *gxm, const void *pixels,
                                    uint32_t width, uint32_t height,
                                    uint32_t stride_pixels,
                                    uint32_t pixel_format);
uint32_t vitamips_vita_gxm_scanout_retries(const VitaMipsVitaGxm *gxm);
/* Count of vblanks where scanout_memory found the GXM mutex held by an
   in-progress GE list (sceKernelTryLockMutex busy) and skipped rather than
   blocked; a nonzero rate under a heavy GE workload is expected, not an
   error. */
uint32_t vitamips_vita_gxm_scanout_skips(const VitaMipsVitaGxm *gxm);
uint32_t vitamips_vita_gxm_scanout_presents(const VitaMipsVitaGxm *gxm);

/* PSP framebuffer and GE rendering share this presenter and final surface. */
int vitamips_vita_gxm_blit(VitaMipsVitaGxm *gxm, const void *pixels,
                           uint32_t width, uint32_t height, uint32_t stride,
                           uint32_t pixel_format);
int vitamips_vita_gxm_capture_ppm(VitaMipsVitaGxm *gxm, const char *path);
/* Suspend quiesce: take exclusive GXM ownership (blocking -- suspend must
   wait out an in-flight GE list, unlike periodic scanout) and wait for
   pending flips so the process is not frozen mid-present or mid-decode. The
   CDRAM swapchain persists across the freeze, so no framebuffer snapshot is
   needed (ScePspemu's LCDCSync + memcpy analogue). */
int vitamips_vita_gxm_drain_presents(VitaMipsVitaGxm *gxm);

int vitamips_vita_gxm_ge_init(VitaMipsVitaGxm *gxm);
int vitamips_vita_gxm_ge_begin_list(VitaMipsVitaGxm *gxm);
int vitamips_vita_gxm_ge_end_list(VitaMipsVitaGxm *gxm);
int vitamips_vita_gxm_ge_suspend_list(VitaMipsVitaGxm *gxm);
int vitamips_vita_gxm_ge_resume_list(VitaMipsVitaGxm *gxm);
/* frame_pixels/depth_pixels: mapped PSP draw targets resolved from FBP/FBW
   and ZBP/ZBW. GE renders directly into both linear allocations. A NULL
   depth_pixels retains the private fallback for lists without an explicit
   depth target and for the separate GXM stencil path. */
int vitamips_vita_gxm_ge_draw(VitaMipsVitaGxm *gxm,
                              const VitaMipsGeVertex *vertices,
                              uint32_t vertex_count, uint32_t vertex_type,
                              uint32_t primitive_type,
                              const VitaMipsGeState *state,
                              const void *const texture_pixels[8],
                              const void *clut_pixels, void *frame_pixels,
                              void *depth_pixels);
int vitamips_vita_gxm_ge_clear(VitaMipsVitaGxm *gxm,
                               const VitaMipsGeVertexClear2D *vertices,
                               uint32_t vertex_count,
                               const VitaMipsGeRasterState *raster,
                               void *frame_pixels, void *depth_pixels);
uint32_t vitamips_vita_gxm_ge_texture_cache_hits(
    const VitaMipsVitaGxm *gxm);
uint32_t vitamips_vita_gxm_ge_texture_cache_misses(
    const VitaMipsVitaGxm *gxm);
uint32_t vitamips_vita_gxm_ge_texture_cache_resets(
    const VitaMipsVitaGxm *gxm);
/* Misses satisfied by content-hash revalidation of a generation-stale
   entry (no copy/decode/upload). A subset of misses. */
uint32_t vitamips_vita_gxm_ge_texture_cache_revalidated(
    const VitaMipsVitaGxm *gxm);
/* Count of scenes whose raster.depth_address (ZBP/ZBW) differed from the
   previous scene's. Each valid target is now a directly mapped D16 surface;
   the counter remains useful target-switch telemetry. */
uint32_t vitamips_vita_gxm_ge_depth_target_switches(
    const VitaMipsVitaGxm *gxm);
/* Count of begin_list calls that had to sceGxmNotificationWait() because
   the next vertex arena in rotation was still GPU-owned. */
uint32_t vitamips_vita_gxm_ge_vertex_arena_stalls(const VitaMipsVitaGxm *gxm);
/* Rows a GE draw target spans for its FBW: 544 for the Vita-extended mode
   (FBW exactly 960), 512 for the PSP 1024-wide off-screen surface (FBW
   1024), 272 for every other PSP framebuffer. */
uint32_t vitamips_vita_gxm_ge_target_height(const VitaMipsGeRasterState *raster);
/* Blocks until the GPU has retired the latest ended GE scene. */
int vitamips_vita_gxm_ge_wait_idle(VitaMipsVitaGxm *gxm);
/* The CPU is about to read this memory: if it may be the current GE target, end
   the scene and wait for the GPU, so earlier draws of the list are in it. */
void vitamips_vita_gxm_ge_flush_for_read(VitaMipsVitaGxm *gxm,
                                         const void *pixels, uint32_t bytes);
void vitamips_vita_gxm_ge_sync_stencil_alpha(VitaMipsVitaGxm *gxm);
void vitamips_vita_gxm_ge_sync_stencil_for_read(VitaMipsVitaGxm *gxm,
                                                const void *pixels,
                                                uint32_t bytes);
/* End the open GE scene if it drew on the texture about to be sampled. */
void vitamips_vita_gxm_ge_break_for_self_texture(VitaMipsVitaGxm *gxm,
                                                 const void *pixels, uint32_t bytes,
                                                 uint32_t row_bytes, uint32_t width,
                                                 uint32_t height, uint32_t texel_bytes);
/* For process exit: keeps the lock, so no other thread enters GXM again, and waits for
   the GPU. Gives up on the lock after a second rather than hang the exit. */
void vitamips_vita_gxm_quiesce(VitaMipsVitaGxm *gxm);
/* End the open GE scene and wait until the GPU has retired it. */
void vitamips_vita_gxm_ge_finish_gpu(VitaMipsVitaGxm *gxm);
/* Everything before a CPU copy of framebuffer memory: alpha current, GPU done. */
void vitamips_vita_gxm_ge_transfer_begin(VitaMipsVitaGxm *gxm);
/* GE block transfer, ordered with the draws around it. Takes GPU and uncached
   views of each side: DMA when it can, otherwise an uncached copy. */
int vitamips_vita_gxm_ge_transfer(VitaMipsVitaGxm *gxm, const void *gpu_source,
                                  const uint8_t *source, uint32_t src_stride,
                                  uint32_t src_x, uint32_t src_y,
                                  void *gpu_destination, uint8_t *destination,
                                  uint32_t dst_stride, uint32_t dst_x,
                                  uint32_t dst_y, uint32_t width,
                                  uint32_t height, uint32_t bpp);
uint32_t vitamips_vita_gxm_ge_last_fence(const VitaMipsVitaGxm *gxm);
/* Why GE scenes ended, in the order of GE_BREAK_*: each one costs a scene. */
#define VITAMIPS_GXM_GE_BREAK_KINDS 7u
const uint32_t *vitamips_vita_gxm_ge_scene_breaks(const VitaMipsVitaGxm *gxm);
/* Microseconds the GE worker spent in whole lists, and staging textures in them. */
uint64_t vitamips_vita_gxm_ge_list_us(const VitaMipsVitaGxm *gxm);
uint64_t vitamips_vita_gxm_ge_stage_us(const VitaMipsVitaGxm *gxm);
uint32_t vitamips_vita_gxm_ge_scene_count(const VitaMipsVitaGxm *gxm);
uint32_t vitamips_vita_gxm_ge_list_count(const VitaMipsVitaGxm *gxm);
uint32_t vitamips_vita_gxm_ge_completed_fence(const VitaMipsVitaGxm *gxm);
/* Count of wait_idle calls that actually blocked on the GPU. */
uint32_t vitamips_vita_gxm_ge_gpu_idle_waits(const VitaMipsVitaGxm *gxm);
/* Highest vertex-arena cursor observed at a successful reservation: the
   most normalized vertices any single arena has held live at once. */
uint32_t vitamips_vita_gxm_ge_vertex_high_water(const VitaMipsVitaGxm *gxm);

/* Historical transport regression. Not part of the public GE design. */
int vitamips_vita_gxm_draw_legacy(VitaMipsVitaGxm *gxm,
                                  const int32_t *coords,
                                  uint32_t vertex_count,
                                  uint32_t flat_color);

const char *vitamips_vita_gxm_last_stage(const VitaMipsVitaGxm *gxm);
/* Presents originating from rendered content (GE lists, legacy draws),
   excluding the periodic PSP-framebuffer blit. */
uint32_t vitamips_vita_gxm_rendered_present_count(const VitaMipsVitaGxm *gxm);
int vitamips_vita_gxm_display_result(const VitaMipsVitaGxm *gxm);
/* Count of sceGxmDisplayQueueAddEntry() failures; each one is rolled back
   (pending flip count, front/back and dirty state all restored) so scanout
   keeps retrying, but hardware diagnosis needs visibility into how often it
   happens. */
uint32_t vitamips_vita_gxm_present_failures(const VitaMipsVitaGxm *gxm);

#endif
