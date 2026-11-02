#include "gxm_internal.h"
#include "shader_disk_cache.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <vitamips/arm/vita/platform.h>
#include <vitamips/display.h>
#include <vitashark.h>

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));
#include "ge_internal.h"

/* Signal the fence protecting the vertex arena that is about to stop being
   current, and return the SceGxmNotification to hand to sceGxmEndScene() as
   the fragment notification. Must run at every real end-of-scene event
   (list end, suspend, and the mid-list target switch in ge_begin_scene) so
   the GPU marks the arena's fence complete only once it has actually
   finished reading it -- this is what replaces the previous "presentation
   calls sceGxmFinish" assumption, which was false. */
static SceGxmNotification *ge_vertex_arena_signal(VitaMipsVitaGxm *gxm, int reason)
{
  uint32_t arena =
      vitamips_gpu_arena_pool_current(&gxm->ge_vertex_arena_pool);
  uint32_t fence;
  SceGxmNotification *notification;
  if (arena == VITAMIPS_GPU_ARENA_FULL)
    return NULL;
  gxm->ge_scene_breaks[reason]++;
  fence = gxm->ge_fence_next++;
  notification = &gxm->ge_vertex_notifications[arena];
  notification->value = fence;
  vitamips_gpu_arena_pool_retire(&gxm->ge_vertex_arena_pool, fence);
  gxm->ge_last_fence = fence;
  gxm->ge_last_fence_arena = arena;
  return notification;
}

/* begin_list boundary: rotate to the next vertex arena in the fixed
   VITAMIPS_GXM_GE_VERTEX_ARENAS rotation, blocking on that arena's own
   notification only if the GPU has not yet finished the scene that last
   used it. This is never called by resume_list: a suspended list keeps
   writing into the arena the top-level begin_list already acquired, so the
   cursor (and the arena's identity) survives suspend/resume exactly like
   the old monotonic ge_vertex_cursor did, and an in-flight arena can never
   be reset mid-list. */
static int ge_vertex_arena_acquire(VitaMipsVitaGxm *gxm)
{
  uint32_t next =
      vitamips_gpu_arena_pool_peek_next(&gxm->ge_vertex_arena_pool);
  const SceGxmNotification *pending = &gxm->ge_vertex_notifications[next];
  uint32_t completed = pending->address ? *pending->address : 0u;
  uint32_t wait_fence;
  if (vitamips_gpu_arena_pool_acquire(&gxm->ge_vertex_arena_pool, completed,
                                      &wait_fence) == 0)
    return 0;
  gxm->ge_vertex_arena_stalls++;
  {
    SceGxmNotification wait_copy = *pending;
    wait_copy.value = wait_fence;
    sceGxmNotificationWait(&wait_copy);
  }
  return vitamips_gpu_arena_pool_acquire(&gxm->ge_vertex_arena_pool,
                                         wait_fence, NULL);
}

int vitamips_vita_gxm_ge_begin_list(VitaMipsVitaGxm *gxm)
{
  if (!gxm || !gxm->ge_initialized ||
      vitamips_vita_gxm_lock(gxm) < 0)
    return -1;
  if (gxm->ge_list_active) {
    vitamips_vita_gxm_unlock(gxm);
    return -1;
  }
  if (ge_vertex_arena_acquire(gxm) < 0) {
    vitamips_vita_gxm_unlock(gxm);
    return -1;
  }
  gxm->ge_list_active = 1;
  gxm->ge_scene_active = 0;
  gxm->ge_list_count++;
  gxm->ge_list_started_us = sceKernelGetProcessTimeLow();
  return 0;
}

/* sceGeDrawSync completion: block until the GPU has retired the latest GE
   scene. Only the GE service thread ends GE scenes, so the fence read under
   the lock cannot be superseded while this waits outside it. */
int vitamips_vita_gxm_ge_wait_idle(VitaMipsVitaGxm *gxm)
{
  SceGxmNotification wait_copy;
  uint32_t fence;
  if (!gxm || !gxm->ge_initialized ||
      vitamips_vita_gxm_lock(gxm) < 0)
    return -1;
  fence = gxm->ge_last_fence;
  wait_copy = gxm->ge_vertex_notifications[gxm->ge_last_fence_arena];
  vitamips_vita_gxm_unlock(gxm);
  if (fence == 0u || !wait_copy.address || *wait_copy.address == fence)
    return 0;
  gxm->ge_gpu_idle_waits++;
  wait_copy.value = fence;
  return sceGxmNotificationWait(&wait_copy);
}

uint64_t vitamips_vita_gxm_ge_list_us(const VitaMipsVitaGxm *gxm)
{
  return gxm->ge_list_us;
}

uint64_t vitamips_vita_gxm_ge_stage_us(const VitaMipsVitaGxm *gxm)
{
  return gxm->ge_stage_us;
}

const uint32_t *vitamips_vita_gxm_ge_scene_breaks(const VitaMipsVitaGxm *gxm)
{
  return gxm->ge_scene_breaks;
}

uint32_t vitamips_vita_gxm_ge_scene_count(const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_scene_count : 0u;
}

uint32_t vitamips_vita_gxm_ge_list_count(const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_list_count : 0u;
}

uint32_t vitamips_vita_gxm_ge_last_fence(const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_last_fence : 0u;
}

/* Highest fence value observed complete across every vertex arena
   notification. GE runs a single GXM context, so fragment notifications for
   scenes it submits complete in submission order regardless of which
   rotating vertex arena rendered them: if a later-numbered fence has been
   observed complete on any one notification address, every earlier-numbered
   fence -- including ones tagged against a different arena's address -- is
   also complete. That makes a plain max over the small, fixed arena count a
   correct (not merely approximate) stand-in for "is fence F done" without
   texture cache entries needing to remember which arena's notification
   protects them. */
uint32_t vitamips_vita_gxm_ge_completed_fence(const VitaMipsVitaGxm *gxm)
{
  uint32_t completed = 0u;
  uint32_t index;
  for (index = 0u; index < VITAMIPS_GXM_GE_VERTEX_ARENAS; index++) {
    const volatile unsigned int *address =
        gxm->ge_vertex_notifications[index].address;
    uint32_t value = address ? (uint32_t)*address : 0u;
    if (value > completed)
      completed = value;
  }
  return completed;
}

uint32_t vitamips_vita_gxm_ge_gpu_idle_waits(const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_gpu_idle_waits : 0u;
}

uint32_t vitamips_vita_gxm_ge_vertex_arena_stalls(const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_vertex_arena_stalls : 0u;
}

uint32_t vitamips_vita_gxm_ge_vertex_high_water(const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_vertex_high_water : 0u;
}

uint32_t vitamips_vita_gxm_ge_texture_cache_hits(
    const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_texture_cache_hits : 0u;
}

uint32_t vitamips_vita_gxm_ge_texture_cache_misses(
    const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_texture_cache_misses : 0u;
}

uint32_t vitamips_vita_gxm_ge_texture_cache_revalidated(
    const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_texture_cache_revalidated : 0u;
}

uint32_t vitamips_vita_gxm_ge_texture_cache_resets(
    const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_texture_cache_resets : 0u;
}

uint32_t vitamips_vita_gxm_ge_depth_target_switches(
    const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->ge_depth_target_switches : 0u;
}

static VitaMipsGeVertex *ge_reserve_vertices(VitaMipsVitaGxm *gxm,
                                             uint32_t count)
{
  uint32_t arena =
      vitamips_gpu_arena_pool_current(&gxm->ge_vertex_arena_pool);
  uint32_t offset;
  if (arena == VITAMIPS_GPU_ARENA_FULL)
    return NULL;
  offset = vitamips_gpu_arena_pool_reserve(&gxm->ge_vertex_arena_pool, count);
  if (offset == VITAMIPS_GPU_ARENA_FULL)
    return NULL;
  if (offset + count > gxm->ge_vertex_high_water)
    gxm->ge_vertex_high_water = offset + count;
  return gxm->ge_vertices + arena * VITAMIPS_GXM_GE_VERTEX_CAPACITY + offset;
}

/* The current arena cannot satisfy count more vertices: retire its scene
   exactly like the mid-list target switch in ge_begin_scene() does (a real
   sceGxmEndScene() with the outgoing arena's completion notification, so the
   GPU marks it complete only once it has actually finished reading it),
   rotate to the next fenced arena (vitamips_gpu_arena_pool_acquire() via
   ge_vertex_arena_acquire(), which may stall on that arena's fence - counted
   by ge_vertex_arena_stalls exactly as at begin_list) and retry from a clean
   cursor. The caller's own ge_begin_scene() call (right after this returns)
   reopens the scene against the same render target; every draw already
   reapplies raster/scissor/viewport/programs unconditionally regardless of
   whether the scene is fresh or continuing, so nothing about the open
   target needs special preservation here. */
VitaMipsGeVertex *ge_reserve_vertices_rotating(VitaMipsVitaGxm *gxm,
                                               uint32_t count)
{
  VitaMipsGeVertex *destination = ge_reserve_vertices(gxm, count);
  if (destination)
    return destination;
  if (gxm->ge_scene_active) {
    gxm->last_stage = "GE endScene arena rotation";
    sceGxmEndScene(gxm->context, NULL, ge_vertex_arena_signal(gxm, GE_BREAK_ARENA));
    gxm->ge_scene_active = 0;
  }
  if (ge_vertex_arena_acquire(gxm) < 0)
    return NULL;
  return ge_reserve_vertices(gxm, count);
}

static SceGxmColorFormat ge_frame_color_format(uint32_t psp_format)
{
  switch (psp_format) {
    case 0u: return SCE_GXM_COLOR_FORMAT_U5U6U5_BGR;
    case 1u: return SCE_GXM_COLOR_FORMAT_U1U5U5U5_ABGR;
    case 2u: return SCE_GXM_COLOR_FORMAT_U4U4U4U4_ABGR;
    default: return SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR;
  }
}

uint32_t vitamips_vita_gxm_ge_target_height(const VitaMipsGeRasterState *raster)
{
  uint32_t bottom = raster->region_y2 > raster->scissor_y2 ? raster->region_y2 :
                                                             raster->scissor_y2;
  if (raster->frame_stride == VITAMIPS_VITA_STRIDE)
    return VITAMIPS_GXM_HEIGHT;
  if (raster->frame_stride == VITAMIPS_GXM_WIDE_WIDTH)
    return VITAMIPS_GXM_WIDE_HEIGHT;
  if (raster->frame_stride == 512u && bottom < VITAMIPS_GXM_PSP_HEIGHT)
    return VITAMIPS_GXM_PSP_HEIGHT;
  /* Any other surface is as tall as the guest draws, off-screen surfaces above
     all. GE coordinates stop at 1024. */
  return bottom + 1u > 1024u ? 1024u : bottom + 1u;
}

/* The render target for an off-screen size, built on first use. Render targets
   want 32-aligned sizes, so several surfaces can share one. Failure leaves
   nothing behind, so a later draw may retry. */
static VitaMipsGxmGeTarget *ge_sized_target(VitaMipsVitaGxm *gxm, uint32_t width,
                                            uint32_t height)
{
  VitaMipsGxmGeTarget *slot = NULL;
  SceGxmRenderTargetParams params;
  uint32_t aligned_width = (width + 31u) & ~31u;
  uint32_t aligned_height = (height + 31u) & ~31u;
  uint32_t index;
  void *depth;
  void *stencil;
  for (index = 0u; index < VITAMIPS_GXM_GE_TARGETS; index++) {
    VitaMipsGxmGeTarget *candidate = &gxm->ge_targets[index];
    if (candidate->target && candidate->width == aligned_width &&
        candidate->height == aligned_height)
      return candidate;
    if (!candidate->target && !slot)
      slot = candidate;
  }
  if (!slot)
    return NULL;
  memset(&params, 0, sizeof(params));
  params.width = (uint16_t)aligned_width;
  params.height = (uint16_t)aligned_height;
  params.scenesPerFrame = 1;
  params.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
  params.driverMemBlock = -1;
  gxm->last_stage = "create sized render target";
  if (sceGxmCreateRenderTarget(&params, &slot->target) < 0) {
    slot->target = NULL;
    return NULL;
  }
  depth = vitamips_vita_gxm_alloc(
      aligned_width * aligned_height * 4u,
      SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE, &slot->depth_uid);
  stencil = vitamips_vita_gxm_alloc(
      aligned_width * aligned_height * 4u,
      SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE,
      &slot->stencil_uid);
  if (!depth || !stencil ||
      sceGxmDepthStencilSurfaceInit(
          &slot->depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
          SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, aligned_width, depth,
          stencil) < 0) {
    sceGxmDestroyRenderTarget(slot->target);
    slot->target = NULL;
    vitamips_vita_gxm_free(slot->depth_uid);
    vitamips_vita_gxm_free(slot->stencil_uid);
    slot->depth_uid = slot->stencil_uid = -1;
    return NULL;
  }
  /* Same persistence contract as the PSP and extended depth surfaces. */
  sceGxmDepthStencilSurfaceSetForceLoadMode(
      &slot->depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
  sceGxmDepthStencilSurfaceSetForceStoreMode(
      &slot->depth_surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
  slot->width = aligned_width;
  slot->height = aligned_height;
  slot->stencil_stride = aligned_width;
  return slot;
}

/* Scenes render into the PSP framebuffer and D16 depth bytes themselves.
   A color or depth-target change mid-list flushes the open scene. Stencil is
   the exception: GXM exposes no combined D16+S8 format, so stencil draws keep
   the existing private S8D24 surface until framebuffer-alpha aliasing is
   implemented as a separate fidelity block. */
/* A stencil scene owns the plane until something reads the alpha it stands for.
   The plane only mirrors one framebuffer, so another owner writes back first. */
static void ge_stencil_acquire(VitaMipsVitaGxm *gxm, SceGxmRenderTarget *target,
                               uint8_t *plane, uint32_t plane_stride,
                               void *frame_pixels,
                               uint32_t frame_stride, uint32_t frame_format,
                               uint32_t width, uint32_t height)
{
  int overwrite = gxm->ge_stencil_overwrite;
  gxm->ge_stencil_overwrite = 0;
  if (gxm->ge_stencil_valid && gxm->ge_stencil_plane == plane &&
      gxm->ge_stencil_frame == frame_pixels &&
      gxm->ge_stencil_frame_stride == frame_stride &&
      gxm->ge_stencil_format == frame_format &&
      gxm->ge_stencil_width == width && gxm->ge_stencil_height == height) {
    gxm->ge_stencil_dirty = 1;
    return;
  }
  gxm->ge_stencil_plane = plane;
  gxm->ge_stencil_plane_stride = plane_stride;
  gxm->ge_stencil_frame = frame_pixels;
  gxm->ge_stencil_frame_stride = frame_stride;
  gxm->ge_stencil_format = frame_format;
  gxm->ge_stencil_width = width;
  gxm->ge_stencil_height = height;
  if (!overwrite) {
    const SceGxmValidRegion valid = {width - 1u, height - 1u};
    int result;
    gxm->last_stage = "GE stencil load";
    result = sceGxmColorSurfaceInit(
        &gxm->ge_stencil_load_surface, SCE_GXM_COLOR_FORMAT_U8_R,
        SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
        SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width, height, plane_stride, plane);
    if (result >= 0)
      result = sceGxmBeginScene(gxm->context, 0, target, &valid, NULL, NULL,
                                &gxm->ge_stencil_load_surface, NULL);
    if (result >= 0) {
      gxm->ge_scene_width = width;
      gxm->ge_scene_height = height;
      result = ge_alpha_to_stencil(gxm, frame_pixels, frame_stride, frame_format);
      sceGxmEndScene(gxm->context, NULL, ge_vertex_arena_signal(gxm, GE_BREAK_STENCIL));
    }
    if (result < 0)
      sceClibPrintf("[VitaMips] GE stencil load failed: 0x%08x\n", result);
  }
  gxm->ge_stencil_valid = 1;
  gxm->ge_stencil_dirty = 1;
}

int ge_begin_scene(VitaMipsVitaGxm *gxm, void *frame_pixels,
                   uint32_t frame_stride, uint32_t frame_format,
                   void *depth_pixels, uint32_t depth_stride,
                   uint32_t depth_address, int private_stencil,
                   uint32_t target_height, int needs_depth)
{
  int result;
  if (gxm->ge_stopping)
    return -1;
  if (!gxm->ge_list_active || !frame_pixels || frame_stride == 0u ||
      frame_stride > VITAMIPS_GXM_PSP_MAX_STRIDE || frame_format > 3u)
    return -1;
  if (gxm->ge_scene_active) {
    if (gxm->ge_frame_pixels == frame_pixels &&
        gxm->ge_frame_stride == frame_stride &&
        gxm->ge_frame_format == frame_format &&
        gxm->ge_scene_height == target_height &&
        (!needs_depth ||
         (gxm->ge_scene_depth_bound &&
          gxm->ge_depth_pixels == depth_pixels &&
          gxm->ge_depth_stride == depth_stride &&
          gxm->ge_depth_private == private_stencil)))
      return 0;
    gxm->last_stage = "GE endScene target switch";
    sceGxmEndScene(gxm->context, NULL, ge_vertex_arena_signal(gxm, GE_BREAK_TARGET));
    gxm->ge_scene_active = 0;
  }
  /* The plane mirrors one framebuffer, so its alpha goes home before another
     takes it. This draws, so it has to come before this scene's surfaces. */
  if (private_stencil && gxm->ge_stencil_dirty &&
      (gxm->ge_stencil_frame != frame_pixels ||
       gxm->ge_stencil_frame_stride != frame_stride ||
       gxm->ge_stencil_format != frame_format ||
       gxm->ge_stencil_height != target_height))
    vitamips_vita_gxm_ge_sync_stencil_alpha(gxm);
  /* FBW exactly 960 signals the Vita-extended 960x544 mode, and a 512-wide
     surface inside 480x272 is a PSP screen. Anything else is an off-screen
     surface with its own size, such as the 1024x512 FBW 1024 means. */
  {
    int extended = frame_stride == VITAMIPS_VITA_STRIDE;
    int screen = frame_stride == 512u && target_height == VITAMIPS_GXM_PSP_HEIGHT;
    uint32_t width = extended ? VITAMIPS_GXM_WIDTH :
        screen ? VITAMIPS_GXM_PSP_WIDTH : frame_stride;
    uint32_t height = target_height;
    VitaMipsGxmGeTarget *sized = NULL;
    /* GXM requires the depth surface to span the colour surface; a PSP
       depth buffer narrower than the target (sceGuInit leaves ZBW 512,
       and FBW 1024 off-screen passes rarely set their own) cannot back
       the scene, so it keeps the private depth/stencil. */
    int psp_depth = !private_stencil && depth_pixels && depth_stride >= width;
    /* libpspgu's default ZBP assumes a PSP-height colour buffer, so at 960x544
       it falls inside the framebuffer. A bound D16 surface loads and stores
       its whole range each scene, which would overwrite those pixels even
       with no depth draw, so such a target keeps the private surface. */
    if (psp_depth) {
      uintptr_t color = (uintptr_t)frame_pixels;
      uintptr_t depth = (uintptr_t)depth_pixels;
      uint32_t color_bytes =
          frame_stride * height * (frame_format == 3u ? 4u : 2u);
      uint32_t depth_bytes = depth_stride * height * 2u;
      if (depth < color + color_bytes && color < depth + depth_bytes)
        psp_depth = 0;
    }
    /* A GPU write outside its mapped memory freezes the console. */
    if (!vitamips_vita_gxm_shared_contains(
            gxm, frame_pixels,
            frame_stride * height * (frame_format == 3u ? 4u : 2u)))
      return -1;
    if (psp_depth && !vitamips_vita_gxm_shared_contains(
            gxm, depth_pixels, depth_stride * height * 2u))
      psp_depth = 0;
    if (!extended && !screen &&
        !(sized = ge_sized_target(gxm, width, height)))
      return -1;
    gxm->last_stage = "GE frame surface";
    result = sceGxmColorSurfaceInit(
        &gxm->ge_frame_surface, ge_frame_color_format(frame_format),
        SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
        SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width, height, frame_stride,
        frame_pixels);
    if (result < 0)
      return result;
    if (psp_depth) {
      gxm->last_stage = "GE PSP D16 surface";
      result = sceGxmDepthStencilSurfaceInit(
          &gxm->ge_depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_D16,
          SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, depth_stride,
          depth_pixels, NULL);
      if (result < 0)
        return result;
      sceGxmDepthStencilSurfaceSetForceLoadMode(
          &gxm->ge_depth_surface,
          SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
      sceGxmDepthStencilSurfaceSetForceStoreMode(
          &gxm->ge_depth_surface,
          SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
    }
    gxm->last_stage = "GE beginScene";
    {
      const SceGxmValidRegion valid = { width - 1u, height - 1u };
      SceGxmRenderTarget *target =
          extended ? gxm->ext_target : sized ? sized->target : gxm->psp_target;
      SceGxmDepthStencilSurface *depth_surface =
          psp_depth ? &gxm->ge_depth_surface :
          (extended ? &gxm->ext_depth_surface :
           sized ? &sized->depth_surface : &gxm->psp_depth_surface);
      if (private_stencil)
        ge_stencil_acquire(gxm, target, depth_surface->stencilData,
                           extended ? VITAMIPS_GXM_STRIDE :
                           sized ? sized->stencil_stride :
                                   VITAMIPS_GXM_PSP_WIDTH,
                           frame_pixels, frame_stride, frame_format, width,
                           height);
      /* A bound surface loads and stores in full every scene, so only a scene that
         uses depth or stencil gets one. */
      result = sceGxmBeginScene(
          gxm->context, 0, target, &valid,
          NULL, NULL, &gxm->ge_frame_surface,
          needs_depth ? depth_surface : NULL);
    }
    gxm->ge_scene_width = width;
    gxm->ge_scene_height = height;
    {
      static uint32_t logged;
      static uint32_t last_stride;
      if (logged < 12u && frame_stride != last_stride) {
        logged++;
        last_stride = frame_stride;
        sceClibPrintf("[VitaMips] GE scene: stride=%u fmt=%u ext=%d "
                      "fb=%p\n", (unsigned)frame_stride,
                      (unsigned)frame_format, extended, frame_pixels);
      }
    }
  }
  if (result >= 0) {
    gxm->ge_scene_count++;
    gxm->ge_scene_active = 1;
    gxm->ge_scene_drawn = 0;
    gxm->ge_frame_pixels = frame_pixels;
    gxm->ge_frame_stride = frame_stride;
    gxm->ge_frame_format = frame_format;
    gxm->ge_depth_pixels = depth_pixels;
    gxm->ge_depth_stride = depth_stride;
    gxm->ge_depth_private = private_stencil;
    gxm->ge_scene_depth_bound = needs_depth;
    if (gxm->ge_depth_address_valid &&
        depth_address != gxm->ge_last_depth_address)
      gxm->ge_depth_target_switches++;
    gxm->ge_last_depth_address = depth_address;
    gxm->ge_depth_address_valid = 1;
  }
  return result;
}

int vitamips_vita_gxm_ge_end_list(VitaMipsVitaGxm *gxm)
{
  int result = 0;
  if (!gxm || !gxm->ge_list_active)
    return -1;
  /* The guest can read framebuffer alpha once the list is done. */
  vitamips_vita_gxm_ge_sync_stencil_alpha(gxm);
  /* And write it: the next stencil scene starts over from memory. */
  gxm->ge_stencil_valid = 0;
  if (gxm->ge_scene_active) {
    /* The frame lives in the PSP framebuffer memory now; the 60Hz scanout
       presents whatever sceDisplaySetFrameBuf points at, like hardware. The
       fragment notification lets the *next* acquire of this arena (three
       lists from now) know when the GPU is actually done reading it. */
    gxm->last_stage = "GE endScene";
    result = sceGxmEndScene(gxm->context, NULL, ge_vertex_arena_signal(gxm, GE_BREAK_LIST_END));
  }
  gxm->ge_scene_active = 0;
  gxm->ge_list_active = 0;
  gxm->ge_list_us += sceKernelGetProcessTimeLow() - gxm->ge_list_started_us;
  vitamips_vita_gxm_unlock(gxm);
  return result;
}

/* Stall boundary of an incomplete list: flush the scene without presenting
   and release the shared mutex so framebuffer blits can interleave. The
   scene genuinely ends here (sceGxmEndScene is called for real), so the
   arena must be signaled exactly as at list end; resume_list does not
   re-acquire, so the arena stays current and its cursor is untouched. */
int vitamips_vita_gxm_ge_suspend_list(VitaMipsVitaGxm *gxm)
{
  int result = 0;
  if (!gxm || !gxm->ge_list_active)
    return -1;
  if (gxm->ge_scene_active) {
    gxm->last_stage = "GE endScene suspend";
    result = sceGxmEndScene(gxm->context, NULL, ge_vertex_arena_signal(gxm, GE_BREAK_SUSPEND));
    gxm->ge_scene_active = 0;
  }
  gxm->ge_list_active = 0;
  vitamips_vita_gxm_unlock(gxm);
  return result;
}

int vitamips_vita_gxm_ge_resume_list(VitaMipsVitaGxm *gxm)
{
  if (!gxm || !gxm->ge_initialized ||
      vitamips_vita_gxm_lock(gxm) < 0)
    return -1;
  if (gxm->ge_list_active) {
    vitamips_vita_gxm_unlock(gxm);
    return -1;
  }
  gxm->ge_list_active = 1;
  gxm->ge_scene_active = 0;
  /* The list continues: ge_vertex_arena_acquire() is deliberately not
     called here, so the arena (and its bump cursor) acquired by the
     top-level begin_list stays current across the stall. Texture cache
     eviction safety no longer depends on list boundaries at all -- it is
     gated per-entry by VitaMipsGpuFenceTag (see ge_texture.c). */
  return 0;
}

void vitamips_vita_gxm_ge_finish_gpu(VitaMipsVitaGxm *gxm)
{
  if (gxm->ge_scene_active) {
    gxm->last_stage = "GE endScene readback";
    sceGxmEndScene(gxm->context, NULL, ge_vertex_arena_signal(gxm, GE_BREAK_READBACK));
    gxm->ge_scene_active = 0;
  }
  if (gxm->ge_last_fence != 0u) {
    SceGxmNotification wait_copy =
        gxm->ge_vertex_notifications[gxm->ge_last_fence_arena];
    if (wait_copy.address && *wait_copy.address != gxm->ge_last_fence) {
      wait_copy.value = gxm->ge_last_fence;
      sceGxmNotificationWait(&wait_copy);
    }
  }
}

/* On a PSP framebuffer alpha IS the stencil. GXM keeps the plane apart, so once
   its scene is done a draw copies it into the alpha bits it stands for. */
void vitamips_vita_gxm_ge_sync_stencil_alpha(VitaMipsVitaGxm *gxm)
{
  if (!gxm->ge_stencil_dirty)
    return;
  gxm->ge_stencil_dirty = 0;
  if (!gxm->ge_stencil_plane || !gxm->ge_stencil_frame ||
      gxm->ge_stencil_format == 0u)
    return;
  if (gxm->ge_scene_active) {
    gxm->last_stage = "GE endScene stencil";
    sceGxmEndScene(gxm->context, NULL, ge_vertex_arena_signal(gxm, GE_BREAK_STENCIL));
    gxm->ge_scene_active = 0;
  }
  /* This scene samples the plane, so it does not bind it. */
  if (ge_begin_scene(gxm, gxm->ge_stencil_frame, gxm->ge_stencil_frame_stride,
                     gxm->ge_stencil_format, NULL, 0u, 0u, 0,
                     gxm->ge_stencil_height, 0) >= 0) {
    ge_stencil_to_alpha(gxm);
    gxm->last_stage = "GE endScene stencil";
    sceGxmEndScene(gxm->context, NULL, ge_vertex_arena_signal(gxm, GE_BREAK_STENCIL));
    gxm->ge_scene_active = 0;
  }
}

/* The alpha a read of this range would see is still in the stencil plane. */
void vitamips_vita_gxm_ge_sync_stencil_for_read(VitaMipsVitaGxm *gxm,
                                                const void *pixels,
                                                uint32_t bytes)
{
  uintptr_t start = (uintptr_t)pixels;
  uintptr_t frame = (uintptr_t)gxm->ge_stencil_frame;
  uint32_t frame_bytes = gxm->ge_stencil_frame_stride * gxm->ge_stencil_height *
      (gxm->ge_stencil_format == 3u ? 4u : 2u);
  if (gxm->ge_stencil_dirty && start < frame + frame_bytes &&
      frame < start + bytes)
    vitamips_vita_gxm_ge_sync_stencil_alpha(gxm);
}

/* A tile-based GPU writes a scene's pixels out when the scene ends, so a texture over
   the target would read what was there before the scene. The GE sees earlier draws. */
void vitamips_vita_gxm_ge_break_for_self_texture(VitaMipsVitaGxm *gxm,
                                                 const void *pixels, uint32_t bytes,
                                                 uint32_t row_bytes, uint32_t width,
                                                 uint32_t height, uint32_t texel_bytes)
{
  uintptr_t start = (uintptr_t)pixels;
  uintptr_t target = (uintptr_t)gxm->ge_frame_pixels;
  uint32_t target_texel = gxm->ge_frame_format == 3u ? 4u : 2u;
  uint32_t target_row = (uint32_t)gxm->ge_frame_stride * target_texel;
  uintptr_t drawn_start;
  uintptr_t drawn_end;
  if (!gxm->ge_scene_active || !gxm->ge_scene_drawn)
    return;
  drawn_start = target + (uint32_t)gxm->ge_dirty_y1 * target_row;
  drawn_end = target + ((uint32_t)gxm->ge_dirty_y2 + 1u) * target_row;
  if (start >= drawn_end || drawn_start >= start + bytes)
    return;
  /* Laid out like the target, the texture is a rectangle of it. */
  if (start >= target && row_bytes == target_row && texel_bytes == target_texel) {
    uint32_t offset = (uint32_t)(start - target);
    int x = (int)((offset % target_row) / target_texel);
    int y = (int)(offset / target_row);
    if (x + (int)width <= gxm->ge_dirty_x1 || x > gxm->ge_dirty_x2 ||
        y + (int)height <= gxm->ge_dirty_y1 || y > gxm->ge_dirty_y2)
      return;
  }
  gxm->last_stage = "GE endScene self-texture";
  sceGxmEndScene(gxm->context, NULL, ge_vertex_arena_signal(gxm, GE_BREAK_SELF_TEXTURE));
  gxm->ge_scene_active = 0;
}

void vitamips_vita_gxm_ge_flush_for_read(VitaMipsVitaGxm *gxm,
                                         const void *pixels, uint32_t bytes)
{
  uintptr_t start = (uintptr_t)pixels;
  uintptr_t target = (uintptr_t)gxm->ge_frame_pixels;
  uint32_t target_bytes = (uint32_t)gxm->ge_frame_stride *
      gxm->ge_scene_height * (gxm->ge_frame_format == 3u ? 4u : 2u);
  vitamips_vita_gxm_ge_sync_stencil_for_read(gxm, pixels, bytes);
  if (target != 0u && start < target + target_bytes && target < start + bytes)
    vitamips_vita_gxm_ge_finish_gpu(gxm);
}

void vitamips_vita_gxm_ge_transfer_begin(VitaMipsVitaGxm *gxm)
{
  /* The copy reads the alpha it may overwrite, so the mirror goes both ways. */
  vitamips_vita_gxm_ge_sync_stencil_alpha(gxm);
  gxm->ge_stencil_valid = 0;
  /* In order with the draws before it, and before the ones after it. */
  vitamips_vita_gxm_ge_finish_gpu(gxm);
}

int vitamips_vita_gxm_ge_transfer(VitaMipsVitaGxm *gxm, const void *gpu_source,
                                  const uint8_t *source, uint32_t src_stride,
                                  uint32_t src_x, uint32_t src_y,
                                  void *gpu_destination, uint8_t *destination,
                                  uint32_t dst_stride, uint32_t dst_x,
                                  uint32_t dst_y, uint32_t width,
                                  uint32_t height, uint32_t bpp)
{
  uint32_t src_bytes = (src_y + height) * src_stride;
  uint32_t dst_bytes = (dst_y + height) * dst_stride;
  uint32_t row_bytes = width * bpp;
  const uint8_t *src_start = source + src_y * src_stride + src_x * bpp;
  const uint8_t *dst_start = destination + dst_y * dst_stride + dst_x * bpp;
  uint32_t row;
  int overlap = src_start < dst_start + (height - 1u) * dst_stride + row_bytes &&
      dst_start < src_start + (height - 1u) * src_stride + row_bytes;
  /* Same pitch, the usual scroll or sprite copy within a surface: the bytes
     only collide if the rectangles do. */
  if (overlap && src_stride == dst_stride) {
    uint32_t distance = (uint32_t)(src_start < dst_start ? dst_start - src_start :
                                                           src_start - dst_start);
    uint32_t rows = distance / src_stride;
    uint32_t columns = distance % src_stride;
    overlap = rows < height &&
        (columns < row_bytes ||
         (rows + 1u < height && src_stride - columns < row_bytes));
  }
  vitamips_vita_gxm_ge_transfer_begin(gxm);
  if (!overlap && vitamips_vita_gxm_shared_contains(gxm, gpu_source, src_bytes) &&
      vitamips_vita_gxm_shared_contains(gxm, gpu_destination, dst_bytes)) {
    SceGxmTransferFormat format = bpp == 4u ?
        SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR :
        SCE_GXM_TRANSFER_FORMAT_U5U6U5_BGR;
    gxm->last_stage = "GE transfer";
    if (sceGxmTransferCopy(width, height, 0u, 0u, SCE_GXM_TRANSFER_COLORKEY_NONE,
                           format, SCE_GXM_TRANSFER_LINEAR, gpu_source, src_x,
                           src_y, (int32_t)src_stride, format,
                           SCE_GXM_TRANSFER_LINEAR, gpu_destination, dst_x,
                           dst_y, (int32_t)dst_stride, NULL, 0u, NULL) >= 0) {
      sceGxmTransferFinish();
      return 0;
    }
  }
  /* True overlap has no GPU equivalent: the GE walks rows from the top, so a
     copy down the same surface repeats what it just wrote. */
  for (row = 0u; row < height; row++)
    vitamips_ge_transfer_overlap_row(
        destination + (dst_y + row) * dst_stride + dst_x * bpp,
        source + (src_y + row) * src_stride + src_x * bpp, row_bytes);
  return 0;
}
