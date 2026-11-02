#include "gxm_internal.h"

#include <string.h>


/* Queue a flip of the back buffer and swap the swapchain indices. The queue
   thread waits on display_sync[back] (the scene's fragmentSyncObject) and
   flips in the callback, so no sceGxmFinish is needed on the render path. */
volatile int vitamips_gxm_pending_flips;

int vitamips_vita_gxm_present_locked(VitaMipsVitaGxm *gxm,
                                     const char *complete_stage)
{
  uint32_t base = (uint32_t)(uintptr_t)gxm->framebuffers[gxm->back];
  /* Increment before AddEntry so an early callback (the queue thread can in
     principle run before this function returns) never observes a count that
     is one flip short. */
  __sync_fetch_and_add(&vitamips_gxm_pending_flips, 1);
#ifdef VITAMIPS_RAZOR
  /* A frame for Razor holds some GE work, not only a scanout of the last one. */
  {
    static uint32_t last_scenes;
    if (gxm->ge_scene_count != last_scenes) {
      last_scenes = gxm->ge_scene_count;
      sceGxmPadHeartbeat(&gxm->surfaces[gxm->back], gxm->display_sync[gxm->back]);
      vitamips_razor_frame();
    }
  }
#endif
  gxm->display_result = sceGxmDisplayQueueAddEntry(
      gxm->display_sync[gxm->front], gxm->display_sync[gxm->back], &base);
  if (gxm->display_result < 0) {
    /* AddEntry failed: display_flip_callback() will never run for this
       entry, so nothing will ever decrement the counter we just bumped --
       undo it here. front/back must not rotate either, since the back
       buffer was never actually handed to the display queue; rotating
       anyway would make scanout.c believe an unqueued buffer is on screen.
       Leave dirty state and present metrics untouched and let the next
       scanout/present attempt retry against the same buffers. */
    __sync_fetch_and_sub(&vitamips_gxm_pending_flips, 1);
    gxm->present_failures++;
    return gxm->display_result;
  }
  gxm->front = gxm->back;
  gxm->back = (gxm->back + 1u) % VITAMIPS_GXM_BUFFER_COUNT;
  gxm->ge_frame_dirty = 0;
  gxm->last_stage = complete_stage;
  if (strcmp(complete_stage, "blit complete") != 0 &&
      strcmp(complete_stage, "scanout complete") != 0)
    gxm->rendered_present_count++;
  return gxm->display_result;
}

uint32_t vitamips_vita_gxm_rendered_present_count(const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->rendered_present_count : 0u;
}

uint32_t vitamips_vita_gxm_present_failures(const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->present_failures : 0u;
}

int vitamips_vita_gxm_present_surface(VitaMipsVitaGxm *gxm,
                                      const char *complete_stage)
{
  int result;

  if ((result = sceGxmEndScene(gxm->context, NULL, NULL)) < 0)
    return result;
  return vitamips_vita_gxm_present_locked(gxm, complete_stage);
}

static void unpack_rgba(uint32_t rgba, float out[4]) {
  out[0] = (float)(rgba & 0xff) / 255.0f;
  out[1] = (float)((rgba >> 8) & 0xff) / 255.0f;
  out[2] = (float)((rgba >> 16) & 0xff) / 255.0f;
  out[3] = (float)((rgba >> 24) & 0xff) / 255.0f;
}


static int draw_legacy_locked(VitaMipsVitaGxm *gxm,
                              const int32_t *coords, uint32_t vcount,
                              uint32_t flat_color) {
  float bg[4];
  float col[4];
  void *uniforms;
  int res;
  uint32_t count = vcount;
  uint32_t i;
  if (!gxm->initialized || coords == NULL)
    return -1;
  if (count > VITAMIPS_GXM_MAX_VERTICES)
    count = VITAMIPS_GXM_MAX_VERTICES;
  count -= count % 3; /* whole triangles only */

  bg[0] = 0.06f;
  bg[1] = 0.09f;
  bg[2] = 0.16f;
  bg[3] = 1.0f;
  unpack_rgba(flat_color, col);
  col[3] = 1.0f;

  /* MIPS coords are 1/1024 fixed-point clip space (integer, no FPU on the
     Allegrex); convert to float here. Only x,y are used by the position
     shader. */
  for (i = 0; i < count; i++) {
    gxm->vertices[3 + i].x = (float)coords[2 * i] / 1024.0f;
    gxm->vertices[3 + i].y = (float)coords[2 * i + 1] / 1024.0f;
  }

  gxm->last_stage = "draw_list beginScene";
  if ((res = sceGxmBeginScene(gxm->context, 0, gxm->target, NULL, NULL,
                              gxm->display_sync[gxm->back],
                              &gxm->surfaces[gxm->back],
                              &gxm->depth_surface)) < 0)
    return res;

  sceGxmSetFrontDepthFunc(gxm->context, SCE_GXM_DEPTH_FUNC_ALWAYS);
  sceGxmSetBackDepthFunc(gxm->context, SCE_GXM_DEPTH_FUNC_ALWAYS);
  sceGxmSetFrontDepthWriteEnable(gxm->context, SCE_GXM_DEPTH_WRITE_DISABLED);
  sceGxmSetBackDepthWriteEnable(gxm->context, SCE_GXM_DEPTH_WRITE_DISABLED);
  sceGxmSetVertexProgram(gxm->context, gxm->vertex_program);
  sceGxmSetFragmentProgram(gxm->context, gxm->fragment_program);
  sceGxmSetVertexStream(gxm->context, 0, gxm->vertices);

  /* Background. */
  if ((res = sceGxmReserveFragmentDefaultUniformBuffer(gxm->context, &uniforms)) < 0)
    return res;
  sceGxmSetUniformDataF(uniforms, gxm->color_parameter, 0, 4, bg);
  if ((res = sceGxmDraw(gxm->context, SCE_GXM_PRIMITIVE_TRIANGLES,
                        SCE_GXM_INDEX_FORMAT_U16, &gxm->indices[0], 3)) < 0)
    return res;

  /* MIPS geometry, flat-tinted. */
  if (count >= 3) {
    gxm->last_stage = "draw_list draw mips geom";
    if ((res = sceGxmReserveFragmentDefaultUniformBuffer(gxm->context, &uniforms)) < 0)
      return res;
    sceGxmSetUniformDataF(uniforms, gxm->color_parameter, 0, 4, col);
    if ((res = sceGxmDraw(gxm->context, SCE_GXM_PRIMITIVE_TRIANGLES,
                          SCE_GXM_INDEX_FORMAT_U16, &gxm->indices[3], count)) < 0)
      return res;
  }

  gxm->last_stage = "draw_list endScene";
  if ((res = sceGxmEndScene(gxm->context, NULL, NULL)) < 0)
    return res;
  res = vitamips_vita_gxm_present_locked(gxm, "draw_list complete");
  return res < 0 ? res : 0;
}

int vitamips_vita_gxm_draw_legacy(VitaMipsVitaGxm *gxm,
                                  const int32_t *coords, uint32_t vcount,
                                  uint32_t flat_color)
{
  int result;
  if (vitamips_vita_gxm_lock(gxm) < 0)
    return -1;
  result = draw_legacy_locked(gxm, coords, vcount, flat_color);
  vitamips_vita_gxm_unlock(gxm);
  return result;
}

int vitamips_vita_gxm_display_result(const VitaMipsVitaGxm *gxm)
{
  return gxm ? gxm->display_result : -1;
}

static uint32_t psp_pixel(const void *pixels, uint32_t index, uint32_t format) {
  if (format == 3)
    return ((const uint32_t *)pixels)[index];
  {
    uint16_t value = ((const uint16_t *)pixels)[index];
    uint32_t r, green, b, a = 0xff;
    if (format == 0) {
      r = (value & 0x1f) * 255 / 31;
      green = ((value >> 5) & 0x3f) * 255 / 63;
      b = ((value >> 11) & 0x1f) * 255 / 31;
    } else if (format == 1) {
      r = (value & 0x1f) * 255 / 31;
      green = ((value >> 5) & 0x1f) * 255 / 31;
      b = ((value >> 10) & 0x1f) * 255 / 31;
      a = (value & 0x8000) ? 0xff : 0;
    } else {
      r = (value & 0xf) * 17;
      green = ((value >> 4) & 0xf) * 17;
      b = ((value >> 8) & 0xf) * 17;
      a = ((value >> 12) & 0xf) * 17;
    }
    return r | (green << 8) | (b << 16) | (a << 24);
  }
}

static int blit_locked(VitaMipsVitaGxm *gxm, const void *pixels,
                       uint32_t width, uint32_t height, uint32_t stride,
                       uint32_t pixel_format) {
  uint32_t *target;
  uint32_t x, y, scale;
  if (!gxm->initialized || !pixels || stride < width || pixel_format > 3 ||
      !((width == 480 && height == 272) ||
        (width == VITAMIPS_GXM_WIDTH && height == VITAMIPS_GXM_HEIGHT)))
    return -1;
  /* CPU writes have no scene whose sync object orders them against the
     pending flip, so drain the queue: afterwards the back buffer is
     guaranteed off-screen. */
  sceGxmDisplayQueueFinish();
  target = gxm->framebuffers[gxm->back];
  scale = width == 480 ? 2u : 1u;
  for (y = 0; y < height; y++) {
    uint32_t *line0 = target + (y * scale) * VITAMIPS_GXM_STRIDE;
    uint32_t *line1 = line0 + VITAMIPS_GXM_STRIDE;
    for (x = 0; x < width; x++) {
      uint32_t color = psp_pixel(pixels, y * stride + x, pixel_format);
      if (scale == 2u) {
        line0[x * 2u] = line0[x * 2u + 1u] = color;
        line1[x * 2u] = line1[x * 2u + 1u] = color;
      } else {
        line0[x] = color;
      }
    }
  }
  return vitamips_vita_gxm_present_locked(gxm, "blit complete");
}

int vitamips_vita_gxm_blit(VitaMipsVitaGxm *gxm, const void *pixels,
                           uint32_t width, uint32_t height, uint32_t stride,
                           uint32_t pixel_format)
{
  int result;
  if (vitamips_vita_gxm_lock(gxm) < 0)
    return -1;
  result = blit_locked(gxm, pixels, width, height, stride, pixel_format);
  vitamips_vita_gxm_unlock(gxm);
  return result;
}

int vitamips_vita_gxm_drain_presents(VitaMipsVitaGxm *gxm)
{
  int lock_result;
  if (!gxm || !gxm->initialized)
    return -1;
  /* Suspend quiesce, unlike the periodic scanout path, must actually wait:
     the kernel is about to freeze the process, so draining while a GE list
     is mid-decode/mid-emission on the transport thread would race that
     list's use of framebuffers/sync objects. Take the same mutex GE holds
     for a whole list (ge.c begin_list/end_list) so this cannot overlap one.
     No deadlock: the caller is the suspend-ack worker thread (platform.c),
     which never itself holds this mutex, and sceGxmDisplayQueueFinish()
     only waits on the GPU/display-queue thread -- display_flip_callback()
     (device.c) never touches gxm->mutex, so it cannot be blocked behind us
     while we wait for it.

     The wait is BOUNDED. Hardware-observed failure (gpSP under load,
     2026-07-26): an unbounded lock here kept the prepared ACK from ever
     being signalled while GE lists churned the mutex, the kernel's suspend
     patience ran out, and it killed the process instead of freezing it.
     By the time this runs the host loop has already stopped publishing
     clock/vblank (platform->suspending), so the MIPS stalls within a frame
     and one list-length is the expected wait; 500ms is generous. On
     timeout, skip the drain rather than block the ACK -- in-flight
     display-queue entries across a freeze are the state Sony's own
     framebuffer-copy-only quiesce tolerates, and a missed ACK is certain
     death. */
  lock_result = vitamips_vita_gxm_lock_timeout(gxm, 500000u);
  if (lock_result < 0)
    return lock_result;
  sceGxmDisplayQueueFinish();
  vitamips_vita_gxm_unlock(gxm);
  return 0;
}

const char *vitamips_vita_gxm_last_stage(const VitaMipsVitaGxm *gxm)
{
  return gxm && gxm->last_stage ? gxm->last_stage : "not started";
}
