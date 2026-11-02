#include <psp2/power.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include <stdlib.h>
#include <string.h>

#include <vitamips/arm/services/input.h>
#include <vitamips/arm/services/log.h>
#include <vitamips/arm/vita/controller.h>
#include <vitamips/arm/vita/host.h>
#include <vitamips/input.h>
#include <vitamips/rpc_contract.h>

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));

static void host_default_log_sink(void *context, const char *data, size_t size)
{
  VitaMipsHost *host = context;
  while (size) {
    const char *newline = memchr(data, '\n', size);
    size_t chunk = newline ? (size_t)(newline - data) + 1u : size;
    if (host->log_line_start)
      sceClibPrintf("[MIPS] ");
    sceClibPrintf("%.*s", (int)chunk, data);
    host->log_line_start = newline != 0;
    data += chunk;
    size -= chunk;
  }
}

static void host_suspend_quiesce(void *context)
{
  /* drain_presents takes the GXM mutex with a bounded wait before draining, so
     this cannot race a GE list still mid-decode/mid-emission on the
     transport thread -- unlike the periodic scanout tick, suspend must
     actually wait for exclusive ownership rather than skip. */
  int drain_result = vitamips_vita_gxm_drain_presents(context);
  /* ScePspemu calls LCDCSync only for its Compat-owned framebuffer. VitaMips
     presents through native GXM; draining that queue is its matching
     producer boundary, and its CDRAM scanout is retained across the freeze. */
  sceClibPrintf("[VitaMips] suspend display quiesce: drain=%d\n",
                drain_result);
}

static void host_reset_arm_metrics(volatile VitaMipsShared *shared)
{
  uint32_t channel;
  for (channel = 0; channel < VITAMIPS_NUM_CHANNELS; channel++) {
    shared->wk_requests[channel] = 0;
    shared->wk_returns[channel] = 0;
    shared->wk_bad[channel] = 0;
    shared->wk_getreq_fail[channel] = 0;
  }
}

void *vitamips_host_map_mips(void *context, uint32_t address, uint32_t size)
{
  VitaMipsHost *host = context;
  return vitamips_vita_map_mips(&host->platform, address, size);
}

void *vitamips_host_map_offset(void *context, uint32_t offset, uint32_t size)
{
  VitaMipsHost *host = context;
  return vitamips_vita_map_offset(&host->platform, offset, size);
}

void vitamips_host_cache_invalidate(void *context, void *address,
                                    uint32_t size)
{
  (void)context;
  vitamips_vita_cache_invalidate(address, size);
}

void vitamips_host_cache_writeback(void *context, void *address,
                                   uint32_t size)
{
  (void)context;
  vitamips_vita_cache_writeback(address, size);
}

int vitamips_host_init(VitaMipsHost *host, const VitaMipsHostConfig *config)
{
  int result;
  if (!host || !config)
    return -1;
  memset(host, 0, sizeof(*host));
  host->enable_control = config->enable_control;
  host->log_sink = config->log_sink ? config->log_sink
                                    : host_default_log_sink;
  host->log_sink_context = config->log_sink ? config->log_sink_context
                                            : host;
  host->log_line_start = 1;
  host->payload_path = config->payload_path;
  host->platform_config = config->platform;
  vitamips_vita_transport_init(&host->transport, &host->platform);
  if (host->enable_control) {
    static const VitaMipsServiceDescriptor control_descriptor = {
      VITAMIPS_SERVICE_CONTROL, VITAMIPS_CONTROL_ABI, 0,
      VITAMIPS_RPC_NEGOTIATE, 0, 0, VITAMIPS_TRANSPORT_RPC,
      VITAMIPS_CONTROL_MODE, VITAMIPS_CONTROL_CHANNEL, 0
    };
    vitamips_arm_service_table_init(&host->table);
    result = vitamips_arm_service_table_add_static(&host->table,
                                                   &control_descriptor);
    if (result < 0)
      return result;
    host->control.table = &host->table;
    host->control.map_offset = vitamips_host_map_offset;
    host->control.writeback = vitamips_host_cache_writeback;
    host->control.backend_context = host;
    host->control_route.name = "vitamips.control";
    host->control_route.mode = VITAMIPS_CONTROL_MODE;
    host->control_route.channel = VITAMIPS_CONTROL_CHANNEL;
    host->control_route.command = VITAMIPS_RPC_NEGOTIATE;
    host->control_route.handle = vitamips_arm_control_handle;
    host->control_route.context = &host->control;
  }
  return 0;
}

int vitamips_host_advertise(VitaMipsHost *host,
                            const VitaMipsServiceDescriptor *descriptor)
{
  if (!host || !host->enable_control || host->started ||
      host->transport.start_attempted)
    return -1;
  return vitamips_arm_service_table_add_static(&host->table, descriptor);
}

int vitamips_host_add_service(VitaMipsHost *host, VitaMipsServiceOps *ops)
{
  int expanded;
  if (!host || !ops || host->started || host->transport.start_attempted)
    return -1;
  if (host->service_count >= VITAMIPS_HOST_MAX_SERVICES)
    return -2;
  expanded = vitamips_arm_service_ops_expand(
      ops, host->enable_control ? &host->table : 0,
      &host->route_pool[host->route_count],
      VITAMIPS_ARM_MAX_SERVICES - host->route_count);
  if (expanded < 0)
    return expanded;
  host->route_count += (uint32_t)expanded;
  host->services[host->service_count++] = ops;
  return 0;
}

/* The one teardown path, shared by shutdown and every start failure.
   Ordering is hardware-derived (research/pspemu_shutdown_flow.md): request
   workers are first gated and joined before Stop. Stop does not wake the
   per-mode waiters, so join is retried after Stop and once more after Uninit,
   which releases the process Compat object.

   A timeout never grants permission to destroy dependencies. A route may be
   parked inside sceCompatWaitAndGetRequest(), but it may also still be in a
   service handler; likewise the suspend worker may still be running the GXM
   quiesce callback. In either case services/GXM stay owned by the host until
   every producer has joined. A negative return leaves them available for a
   later retry or for process-exit cleanup without use-after-free. */
static int host_unwind(VitaMipsHost *host)
{
  uint32_t index;
  int join_result = 0;
  int suspend_result;

  host->started = 0;
  suspend_result = vitamips_vita_platform_stop_suspend_ack(&host->platform);
  if (suspend_result < 0)
    sceClibPrintf("[VitaMips] suspend-ack stop timed out: %d\n",
                  suspend_result);
  if (host->transport.start_attempted || host->platform_started) {
    vitamips_vita_transport_request_stop(&host->transport);
    join_result = host->transport.start_attempted
                      ? vitamips_vita_transport_join(&host->transport)
                      : 0;
    vitamips_vita_platform_stop(&host->platform);
    if (join_result < 0)
      join_result = vitamips_vita_transport_join(&host->transport);
  }

  /* A quiesce callback can be waiting for a route that held GXM during the
     first join. Retry after gating transport and stopping Compat, while all
     callback dependencies are still alive. */
  if (suspend_result < 0)
    suspend_result = vitamips_vita_platform_stop_suspend_ack(&host->platform);
  if (suspend_result < 0) {
    sceClibPrintf("[VitaMips] teardown deferred: suspend worker still owns "
                  "host dependencies (%d)\n", suspend_result);
    return suspend_result;
  }

  if (host->platform_started) {
    vitamips_vita_platform_finish(&host->platform);
    if (host->platform.compat_initialized) {
      sceClibPrintf("[VitaMips] teardown deferred: platform finish retained "
                    "live suspend state\n");
      return -1;
    }
    host->platform_started = 0;
  }

  if (join_result < 0) {
    join_result = vitamips_vita_transport_join(&host->transport);
    if (join_result < 0) {
      vitamips_vita_transport_log_stragglers(&host->transport);
      sceClibPrintf("[VitaMips] teardown deferred: transport still owns "
                    "service dependencies (%d)\n", join_result);
      return join_result;
    }
    sceClibPrintf("[VitaMips] transport stragglers joined after Uninit\n");
  }
  host->transport_started = 0;

  for (index = host->services_started; index-- > 0;) {
    VitaMipsServiceOps *ops = host->services[index];
    if (ops->stop)
      ops->stop(ops->context);
  }
  host->services_started = 0;
  if (host->gxm_created) {
    vitamips_vita_gxm_destroy(host->gxm);
    host->gxm = 0;
  }
  host->gxm_created = 0;
  return 0;
}

/* Optional payload override from disk (the pcbctool-encrypted artifact the
   build already produces). An absent file is the normal embedded case. A
   present but invalid file is a hard error: the developer who copied a file
   must never have a stale embedded payload run in its place. On success the
   platform config points at a malloc'd buffer returned through buffer_out;
   platform start memcpy's it into CDRAM, so the caller frees it as soon as
   that call returns. */
static int host_load_payload_file(VitaMipsHost *host, void **buffer_out)
{
  SceIoStat stat;
  SceUID fd;
  uint8_t *buffer;
  size_t size;
  size_t offset;
  *buffer_out = 0;
  memset(&stat, 0, sizeof(stat));
  if (sceIoGetstat(host->payload_path, &stat) < 0) {
    sceClibPrintf("[VitaMips] payload source: embedded (no %s)\n",
                  host->payload_path);
    return 0;
  }
  if (stat.st_size <= 0 || stat.st_size > (SceOff)VITAMIPS_PAYLOAD_LIMIT) {
    sceClibPrintf("[VitaMips] payload file %s size %lld invalid (1..%u)\n",
                  host->payload_path, (long long)stat.st_size,
                  (unsigned)VITAMIPS_PAYLOAD_LIMIT);
    return -1;
  }
  size = (size_t)stat.st_size;
  buffer = malloc(size);
  if (!buffer) {
    sceClibPrintf("[VitaMips] payload file %s: no memory for %u bytes\n",
                  host->payload_path, (unsigned)size);
    return -1;
  }
  fd = sceIoOpen(host->payload_path, SCE_O_RDONLY, 0);
  if (fd < 0) {
    sceClibPrintf("[VitaMips] payload file %s open failed: 0x%08x\n",
                  host->payload_path, (unsigned)fd);
    free(buffer);
    return fd;
  }
  for (offset = 0; offset < size;) {
    int read_bytes = sceIoRead(fd, buffer + offset,
                               (unsigned)(size - offset));
    if (read_bytes <= 0) {
      sceClibPrintf("[VitaMips] payload file %s read failed at %u: %d\n",
                    host->payload_path, (unsigned)offset, read_bytes);
      sceIoClose(fd);
      free(buffer);
      return read_bytes < 0 ? read_bytes : -1;
    }
    offset += (size_t)read_bytes;
  }
  sceIoClose(fd);
  host->platform_config.payload = buffer;
  host->platform_config.payload_size = size;
  sceClibPrintf("[VitaMips] payload source: file %s (%u bytes)\n",
                host->payload_path, (unsigned)size);
  *buffer_out = buffer;
  return 0;
}

int vitamips_host_start(VitaMipsHost *host)
{
  int result;
  uint32_t index;
  VitaMipsInputData input;
  void *file_payload = 0;
  if (!host || host->started || host->transport.start_attempted)
    return -1;
  if (host->payload_path) {
    result = host_load_payload_file(host, &file_payload);
    if (result < 0)
      return result;
  }
  result = vitamips_vita_platform_start(&host->platform,
                                        &host->platform_config);
  /* platform start copied the payload into CDRAM (stage "payload-copy") or
     failed before needing it again; either way the file buffer is done.
     Drop the config pointer too so nothing can dangle into freed memory. */
  if (file_payload) {
    host->platform_config.payload = 0;
    host->platform_config.payload_size = 0;
    free(file_payload);
  }
  if (result < 0) {
    sceClibPrintf("[VitaMips] platform start failed at %s: %d\n",
                  vitamips_vita_platform_last_stage(&host->platform), result);
    return result;
  }
  host->platform_started = 1;
  /* This process starts with the GPU at 41 MHz, four times too slow for a GE frame. */
  scePowerSetArmClockFrequency(444);
  scePowerSetBusClockFrequency(222);
  scePowerSetGpuClockFrequency(222);
  scePowerSetGpuXbarClockFrequency(166);
  result = vitamips_vita_gxm_create(&host->gxm);
  if (result < 0) {
    sceClibPrintf("[VitaMips] display init failed at %s: %d\n",
                  vitamips_vita_gxm_last_stage(host->gxm), result);
    host_unwind(host);
    return result;
  }
  host->gxm_created = 1;
#ifdef VITAMIPS_GE_ZERO_COPY
  result = vitamips_vita_gxm_map_shared_cdram(
      host->gxm, host->platform.cdram.cached_cdram,
      host->platform.guest_ram_mapped ? VITAMIPS_GUEST_HOLE_OFFSET :
                                        VITAMIPS_CDRAM_SIZE);
  sceClibPrintf("[VitaMips] GXM shared CDRAM map: result=%d base=%p\n",
                result, host->platform.cdram.cached_cdram);
  if (result >= 0 && host->platform.guest_ram_mapped) {
    uint32_t high = VITAMIPS_GUEST_HOLE_OFFSET + VITAMIPS_GUEST_HOLE_SIZE;
    int high_result = vitamips_vita_gxm_map_shared_high(
        host->gxm, (uint8_t *)host->platform.cdram.cached_cdram + high,
        VITAMIPS_GUEST_RAM_SIZE - high);
    sceClibPrintf("[VitaMips] GXM high guest RAM map: result=%d\n",
                  high_result);
  }
#ifdef VITAMIPS_GE_FORMAT_PROBE
  if (result >= 0)
    vitamips_vita_gxm_probe_palette_formats(
        (uint8_t *)host->platform.cdram.cached_cdram + 0x100000u,
        host->platform.cdram.cached_cdram);
#endif
#endif
  result = vitamips_vita_gxm_ge_init(host->gxm);
  if (result < 0) {
    sceClibPrintf("[VitaMips] GE shader init failed at %s: %d\n",
                  vitamips_vita_gxm_last_stage(host->gxm), result);
    host_unwind(host);
    return result;
  }
  sceClibPrintf("[VitaMips] GE dynamic Cg shader ready\n");
  host_reset_arm_metrics(host->platform.shared);
  host->kermit_trace = (volatile VitaMipsKermitTrace *)
      vitamips_vita_map_mips_uncached(&host->platform,
                                      VITAMIPS_KERMIT_TRACE_ADDR,
                                      sizeof(*host->kermit_trace));
  for (index = 0; index < host->service_count; index++) {
    VitaMipsServiceOps *ops = host->services[index];
    if (ops->start) {
      result = ops->start(ops->context);
      if (result < 0) {
        sceClibPrintf("[VitaMips] service %s start failed: %d\n",
                      ops->name ? ops->name : "?", result);
        host_unwind(host);
        return result;
      }
    }
    host->services_started = index + 1u;
  }
  result = 0;
  if (host->enable_control)
    result = vitamips_vita_transport_register(&host->transport,
                                              &host->control_route);
  for (index = 0; result >= 0 && index < host->route_count; index++)
    result = vitamips_vita_transport_register(&host->transport,
                                              &host->route_pool[index]);
  if (result >= 0)
    result = vitamips_vita_transport_start(&host->transport);
  if (result < 0) {
    sceClibPrintf("[VitaMips] transport start failed: %d\n", result);
    host_unwind(host);
    return result;
  }
  host->transport_started = 1;
  host->platform.shared->arm_ready = 1;
  result = vitamips_vita_platform_start_suspend_ack(&host->platform,
                                                    host_suspend_quiesce,
                                                    host->gxm);
  if (result < 0) {
    /* A host that advertises suspend support to the shell but cannot
       actually quiesce/ack it is unsafe: the kernel would block the whole
       suspend transition forever with the LED blinking. Treat this as
       fatal rather than continuing silently. */
    sceClibPrintf("[VitaMips] suspend ack install failed at %s: %d\n",
                  vitamips_vita_platform_last_stage(&host->platform), result);
    host_unwind(host);
    return result;
  }
  /* A homebrew titleid never receives AppMgr's cooperative close event, so
     Shell's PS/close gesture would kill the process mid-flight. Lock PS_BTN_2
     so that gesture cannot act; SELECT+START in the tick is the controlled
     exit instead (research/pspemu_ps_button_menu.md). */
  result = vitamips_vita_platform_lock_ps_button();
  sceClibPrintf("[VitaMips] PS button lock: %d\n", result);
  memset(&host->pad, 0, sizeof(host->pad));
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  sceCtrlPeekBufferPositive(0, &host->pad, 1);
  vitamips_arm_input_translate(&input, host->pad.timeStamp,
                               host->pad.buttons, host->pad.lx, host->pad.ly,
                               host->pad.rx, host->pad.ry);
  result = vitamips_vita_controller_publish(&input);
  if (result < 0)
    sceClibPrintf("[VitaMips] initial controller publish failed: %d\n",
                  result);
  host->now = (uint64_t)sceKernelGetProcessTimeWide();
  host->psp_display = (volatile VitaMipsDisplayState *)
      vitamips_vita_map_mips_uncached(&host->platform,
                                      VITAMIPS_DISPLAY_STATE_ADDR,
                                      sizeof(*host->psp_display));
  if (!host->psp_display)
    sceClibPrintf("[VitaMips] display state mapping failed\n");
  host->last_vblank = (uint32_t)sceDisplayGetVcount();
  if (host->psp_display) {
    host->psp_display->sequence = 0;
    /* Real display hardware never has a "nothing latched" state: the
       controller keeps scanning out whatever the previous owner (XMB, or
       the loader that launched this process) last set. Publish that
       inherited configuration now, before the MIPS guest has run a single
       instruction, so vitamips_display_read never observes an empty
       config and the Vita scanout path can treat it like any other
       latched frame with no special-casing. */
    vitamips_display_state_power_on(host->psp_display);
    host->psp_display->vblank_sequence = 0;
    vitamips_display_publish_vblank(host->psp_display, host->last_vblank,
                                    host->now);
  }
  host->next_clock = host->now;
  host->next_blit = host->now;
  host->next_input = host->now;
  host->started = 1;
  return 0;
}

/* The frame of the latest vblank, once the GXM mutex is free. */
static void host_retry_scanout(VitaMipsHost *host)
{
  const VitaMipsDisplayConfig *config = &host->display_active;
  void *pixels = vitamips_vita_map_mips(
      &host->platform, config->framebuffer,
      config->buffer_width * config->height *
          (config->pixel_format == 3u ? 4u : 2u));
  host->scanout_retry = pixels &&
      vitamips_vita_gxm_scanout_retry(host->gxm, pixels, config->width,
                                      config->height, config->buffer_width,
                                      config->pixel_format) == 2;
}

static void host_tick_display(VitaMipsHost *host, uint32_t vblank)
{
  VitaMipsDisplayConfig config;
  host->last_vblank = vblank;
  vitamips_display_publish_vblank(host->psp_display, vblank, host->now);
  /* Display controller emulation: every vblank, present whatever the PSP
     published through sceDisplaySetFrameBuf as one GPU quad sampling the
     framebuffer bytes zero-copy. Cheap enough for 60Hz (the old CPU
     conversion blit was the reason for the 10Hz cap; it survives only as
     a fallback when the shader compiler is unavailable). */
  /* The GE renders into framebuffer memory itself, so memory is the
     single source of truth and the scanout needs no coordination with
     rendering - exactly like the hardware display controller. */
  {
    static uint32_t logged;
    static uint32_t last_key;
    if (vitamips_display_read(host->psp_display, &config)) {
      uint32_t key = config.framebuffer ^ (config.width << 1) ^
                     (config.buffer_width << 12);
      if (logged < 16u && key != last_key) {
        logged++;
        last_key = key;
        sceClibPrintf("[VitaMips] display config: fb=%08x %ux%u stride=%u "
                      "fmt=%u\n", (unsigned)config.framebuffer,
                      (unsigned)config.width, (unsigned)config.height,
                      (unsigned)config.buffer_width,
                      (unsigned)config.pixel_format);
      }
    }
  }
  /* Like the display hardware, keep showing the last framebuffer that took effect
     while a newer one waits for its vblank, rather than show nothing. A guest that
     swaps just after vblank would otherwise lose every other frame. */
  if (vitamips_display_read(host->psp_display, &config) &&
      (int32_t)(vblank - config.activate_vcount) >= 0) {
    host->display_active = config;
  } else {
    config = host->display_active;
  }
  if (config.framebuffer &&
      ((config.width == VITAMIPS_DISPLAY_WIDTH &&
        config.height == VITAMIPS_DISPLAY_HEIGHT) ||
       (config.width == VITAMIPS_VITA_WIDTH &&
        config.height == VITAMIPS_VITA_HEIGHT)) &&
      config.pixel_format <= 3u) {
    uint32_t bytes_per_pixel = config.pixel_format == 3u ? 4u : 2u;
    uint32_t bytes = config.buffer_width * config.height * bytes_per_pixel;
    void *pixels = vitamips_vita_map_mips(&host->platform,
                                          config.framebuffer, bytes);
    if (pixels) {
      /* No ARM cache maintenance here: the GPU samples physical memory
         and the ARM CPU never touches these bytes. Invalidating the
         whole framebuffer per vblank cost ~60MB/s of cache ops at
         960x544. The CPU blit fallback is the one reader that needs
         coherent data. */
      int scanout_result = vitamips_vita_gxm_scanout_memory(
          host->gxm, pixels, config.width, config.height,
          config.buffer_width, config.pixel_format);
      /* A GE list holds the mutex for about a millisecond, and guests send theirs
         around vblank too: try again on the next ticks rather than lose the frame. */
      host->scanout_retry = scanout_result == 2;
      {
        /* Success (0), a full flip queue (1) and GE mutex contention (2)
           commonly alternate under load. Log each normal outcome once so
           CatLog does not perturb pacing; keep changed errors visible. */
        static uint32_t logged_normal_results;
        static int last_logged_error;
        int should_log = 0;
        if (scanout_result >= 0 && scanout_result < 32) {
          uint32_t bit = 1u << (uint32_t)scanout_result;
          if ((logged_normal_results & bit) == 0u) {
            logged_normal_results |= bit;
            should_log = 1;
          }
        } else if (scanout_result < 0 &&
                   scanout_result != last_logged_error) {
          last_logged_error = scanout_result;
          should_log = 1;
        }
        if (should_log) {
          sceClibPrintf("[VitaMips] scanout result=%d stage=%s\n",
                        scanout_result,
                        vitamips_vita_gxm_last_stage(host->gxm));
        }
      }
      if (scanout_result < 0 &&
          host->now >= host->next_blit) {
        vitamips_vita_cache_invalidate(pixels, bytes);
        vitamips_vita_gxm_blit(host->gxm, pixels, config.width,
                               config.height, config.buffer_width,
                               config.pixel_format);
        host->next_blit = host->now + 100000u;
      }
    }
  }
}

int vitamips_host_tick(VitaMipsHost *host)
{
  uint32_t vblank;
  uint32_t index;
  int result;
  if (!host || !host->started)
    return 0;
  host->now = (uint64_t)sceKernelGetProcessTimeWide();
  result = vitamips_vita_platform_poll_power(&host->platform);
  if (result < 0) {
    sceClibPrintf("[VitaMips] compat resume failed\n");
    return 0;
  }
  if (result > 0) {
    /* The PS-button lock does not survive a deep sleep. */
    vitamips_vita_platform_lock_ps_button();
    for (index = 0; index < host->service_count; index++) {
      VitaMipsServiceOps *ops = host->services[index];
      if (ops->resume)
        ops->resume(ops->context);
    }
  }
  if (vitamips_vita_platform_exit_requested(&host->platform)) {
    sceClibPrintf("[VitaMips] exit request received\n");
    return 0;
  }
  vblank = (uint32_t)sceDisplayGetVcount();
  if (host->now >= host->next_clock) {
    vitamips_vita_platform_publish_clock(&host->platform);
    /* kermit_display exposes scanline phase, so the MIPS monotonic clock
       needs substantially finer granularity than the old libc-only path. */
    host->next_clock = host->now + 1000u;
  }
  if (host->now >= host->next_input) {
    VitaMipsInputData input;
    sceCtrlPeekBufferPositive(0, &host->pad, 1);
    /* Controlled exit combo. The PS button cannot reach a homebrew process
       without a kernel ctrl bridge (research/pspemu_ps_button_menu.md), so
       SELECT+START is the user-facing close; poll_power's ordered teardown
       and exit_to_liveboard then run on the way out. */
    if ((host->pad.buttons & (SCE_CTRL_SELECT | SCE_CTRL_START)) ==
        (SCE_CTRL_SELECT | SCE_CTRL_START) &&
        !host->platform.exit_requested) {
      host->platform.exit_requested = 1;
      sceClibPrintf("[VitaMips] SELECT+START: exit requested\n");
    }
    vitamips_arm_input_translate(&input, host->pad.timeStamp,
                                 host->pad.buttons, host->pad.lx,
                                 host->pad.ly, host->pad.rx, host->pad.ry);
    vitamips_vita_controller_publish(&input);
    host->next_input = host->now + VITAMIPS_INPUT_DEFAULT_CYCLE_US;
  }
  if (host->psp_display && vblank != host->last_vblank)
    host_tick_display(host, vblank);
  else if (host->scanout_retry)
    host_retry_scanout(host);
  vitamips_arm_log_drain(host->platform.shared, host->log_sink,
                         host->log_sink_context);
  if (host->platform.shared->exception_count != 0u)
    return 0;
  for (index = 0; index < host->service_count; index++) {
    VitaMipsServiceOps *ops = host->services[index];
    if (ops->tick)
      ops->tick(ops->context, host->now);
  }
  sceKernelDelayThread(1000);
  return 1;
}

void vitamips_host_shutdown(VitaMipsHost *host)
{
  if (!host)
    return;
  if (!host->platform_started && !host->transport_started &&
      host->services_started == 0u && !host->gxm_created)
    return;
  vitamips_vita_platform_unlock_ps_button();
  /* No sceCompatStop here, although ScePspemu calls it. With it, about one exit
     in 14 froze the whole process and held eboot.bin (12 of 175 launches, 0 of 80
     without). The cause is unknown, and it does not depend on the suspend worker
     or a quiet guest. The kernel reclaims Compat, GXM and the parked routes when
     the process ends, as it does for VitaCompanion's quit. */
  /* GXM goes away with the process, so the GE worker must not be inside it by then. A
     guest still submitting lists otherwise faults there, and the core dump holds the
     last frame on screen, sometimes locking the console. */
  if (host->gxm_created)
    vitamips_vita_gxm_quiesce(host->gxm);
  vitamips_vita_platform_exit_to_liveboard(&host->platform);
  sceKernelExitProcess(0);
}

uint64_t vitamips_host_now(const VitaMipsHost *host)
{
  return host ? host->now : 0;
}

uint32_t vitamips_host_buttons(const VitaMipsHost *host)
{
  return host ? host->pad.buttons : 0;
}

void vitamips_host_request_exit(VitaMipsHost *host)
{
  if (host)
    host->platform.exit_requested = 1;
}
