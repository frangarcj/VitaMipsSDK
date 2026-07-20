#include <psp2/compat.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/arm/service.h>
#include <vitamips/arm/services/control.h>
#include <vitamips/arm/services/display.h>
#include <vitamips/arm/services/echo.h>
#include <vitamips/arm/services/ge.h>
#include <vitamips/arm/services/audio.h>
#include <vitamips/arm/services/input.h>
#include <vitamips/arm/services/log.h>
#include <vitamips/arm/services/msfs.h>
#include <vitamips/arm/vita/platform.h>
#include <vitamips/arm/vita/controller.h>
#include <vitamips/arm/vita/audio.h>
#include <vitamips/arm/vita/ge_gxm.h>
#include <vitamips/arm/vita/gxm.h>
#include <vitamips/arm/vita/msfs.h>
#include <vitamips/arm/vita/transport.h>
#include <vitamips/msfs.h>
#include <vitamips/audio.h>
#include <vitamips/rpc_contract.h>

#define LICENSE_NAME "AA0000-AAAA00000_00-0000000000000000"

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));
extern uint8_t _binary_res_payload_bin_start;
extern uint8_t _binary_res_payload_bin_size;
extern uint8_t _binary_res_license_rif_start;
extern uint8_t _binary_res_license_rif_size;

typedef struct RunnerBackend {
  VitaMipsVitaPlatform *platform;
  VitaMipsVitaGxm *gxm;
  int log_line_start;
} RunnerBackend;

#ifndef VITAMIPS_MSFS_SAMPLE
static int ping(void *context, const VitaMipsKermitRequest *request,
                uint64_t *response)
{
  (void)context;
  (void)request;
  *response = VITAMIPS_RPC_PING_REPLY;
  return 0;
}

static void *map_mips(void *context, uint32_t address, uint32_t size)
{
  RunnerBackend *backend = context;
  return vitamips_vita_map_mips(backend->platform, address, size);
}

static void *map_offset(void *context, uint32_t offset, uint32_t size)
{
  RunnerBackend *backend = context;
  return vitamips_vita_map_offset(backend->platform, offset, size);
}

static void invalidate(void *context, void *address, uint32_t size)
{
  (void)context;
  vitamips_vita_cache_invalidate(address, size);
}

static void writeback(void *context, void *address, uint32_t size)
{
  (void)context;
  vitamips_vita_cache_writeback(address, size);
}

static int draw(void *context, const int32_t *coords, uint32_t vertex_count,
                uint32_t color)
{
  RunnerBackend *backend = context;
  return vitamips_vita_gxm_draw_legacy(backend->gxm, coords, vertex_count,
                                       color);
}
#endif

static void log_sink(void *context, const char *data, size_t size)
{
  RunnerBackend *backend = context;
  while (size) {
    const char *newline = memchr(data, '\n', size);
    size_t chunk = newline ? (size_t)(newline - data) + 1u : size;
    if (backend->log_line_start)
      sceClibPrintf("[MIPS] ");
    sceClibPrintf("%.*s", (int)chunk, data);
    backend->log_line_start = newline != 0;
    data += chunk;
    size -= chunk;
  }
}

static void suspend_quiesce(void *context)
{
  int drain_result = vitamips_vita_gxm_drain_presents(context);
  /* ScePspemu calls LCDCSync only for its Compat-owned framebuffer. VitaMips
     presents through native GXM; draining that queue is its matching
     producer boundary, and its CDRAM scanout is retained across the freeze. */
  sceClibPrintf("[VitaMips] suspend display quiesce: drain=%d\n",
                drain_result);
}

static void reset_arm_metrics(volatile VitaMipsShared *shared)
{
  uint32_t channel;
  for (channel = 0; channel < VITAMIPS_NUM_CHANNELS; channel++) {
    shared->wk_requests[channel] = 0;
    shared->wk_returns[channel] = 0;
    shared->wk_bad[channel] = 0;
    shared->wk_getreq_fail[channel] = 0;
  }
}

int main(void)
{
  VitaMipsVitaPlatform platform;
  VitaMipsVitaGxm *gxm = NULL;
  VitaMipsVitaPlatformConfig config = {
    &_binary_res_payload_bin_start,
    (size_t)&_binary_res_payload_bin_size,
    &_binary_res_license_rif_start,
    (size_t)&_binary_res_license_rif_size,
    LICENSE_NAME
  };
  VitaMipsVitaTransport transport;
#ifdef VITAMIPS_MSFS_SAMPLE
  VitaMipsVitaMsfs msfs;
  VitaMipsArmService msfs_services[19];
  static const uint32_t msfs_commands[19] = {
    VITAMIPS_MSFS_OPEN, VITAMIPS_MSFS_CLOSE, VITAMIPS_MSFS_READ,
    VITAMIPS_MSFS_WRITE, VITAMIPS_MSFS_LSEEK, VITAMIPS_MSFS_MKDIR,
    VITAMIPS_MSFS_RMDIR, VITAMIPS_MSFS_RENAME, VITAMIPS_MSFS_REMOVE,
    VITAMIPS_MSFS_GETSTAT, VITAMIPS_MSFS_DOPEN, VITAMIPS_MSFS_DCLOSE,
    VITAMIPS_MSFS_DREAD, VITAMIPS_MSFS_CHSTAT, VITAMIPS_MSFS_CHDIR,
    VITAMIPS_MSFS_DEVCTL, VITAMIPS_MSFS_IOCTL, VITAMIPS_MSFS_INIT,
    VITAMIPS_MSFS_EXIT
  };
#else
  VitaMipsArmDisplayService display;
  VitaMipsArmService ping_service;
  VitaMipsArmService extra_service;
  VitaMipsArmServiceTable service_table;
  VitaMipsArmControlService control;
  VitaMipsArmService control_service;
  VitaMipsArmEchoService echo;
  VitaMipsArmService echo_service;
  VitaMipsServiceDescriptor echo_descriptor;
#ifdef VITAMIPS_GE_SAMPLE
  VitaMipsArmGeService ge;
  VitaMipsArmService ge_service;
  VitaMipsVitaGeGxm ge_gxm;
  int frame_capture_attempted = 0;
#endif
#ifdef VITAMIPS_AUDIO_SAMPLE
  VitaMipsVitaAudio audio;
  VitaMipsArmService audio_services[6];
#endif
#endif
  RunnerBackend backend;
  SceCtrlData pad;
  VitaMipsInputData input;
  int result;
  uint64_t now;
  uint64_t next_clock;
  uint64_t next_input;
  uint64_t next_blit;
  uint64_t stop_at;
  uint32_t last_vblank;
  volatile VitaMipsDisplayState *psp_display;
  volatile VitaMipsKermitTrace *kermit_trace;

  sceClibPrintf("[VitaMips] runner starting\n");
  result = vitamips_vita_platform_start(&platform, &config);
  if (result < 0) {
    sceClibPrintf("[VitaMips] platform start failed at %s: %d\n",
                  vitamips_vita_platform_last_stage(&platform), result);
    return result;
  }
  result = vitamips_vita_gxm_create(&gxm);
  if (result < 0) {
    sceClibPrintf("[VitaMips] display init failed at %s: %d\n",
                  vitamips_vita_gxm_last_stage(gxm), result);
    vitamips_vita_platform_stop(&platform);
    vitamips_vita_platform_finish(&platform);
    return result;
  }
#ifdef VITAMIPS_GE_SAMPLE
#ifdef VITAMIPS_GE_ZERO_COPY
  result = vitamips_vita_gxm_map_shared_cdram(
      gxm, platform.cdram.cached_cdram, VITAMIPS_CDRAM_SIZE);
  sceClibPrintf("[VitaMips] GXM shared CDRAM map: result=%d base=%p\n",
                result, platform.cdram.cached_cdram);
#ifdef VITAMIPS_GE_FORMAT_PROBE
  if (result >= 0)
    vitamips_vita_gxm_probe_palette_formats(
        (uint8_t *)platform.cdram.cached_cdram + 0x100000u,
        platform.cdram.cached_cdram);
#endif
#endif
  result = vitamips_vita_gxm_ge_init(gxm);
  if (result < 0) {
    sceClibPrintf("[VitaMips] GE shader init failed at %s: %d\n",
                  vitamips_vita_gxm_last_stage(gxm), result);
    vitamips_vita_gxm_destroy(gxm);
    vitamips_vita_platform_stop(&platform);
    vitamips_vita_platform_finish(&platform);
    return result;
  }
  sceClibPrintf("[VitaMips] GE dynamic Cg shader ready\n");
#endif

  reset_arm_metrics(platform.shared);
  kermit_trace = (volatile VitaMipsKermitTrace *)
      vitamips_vita_map_mips_uncached(&platform, VITAMIPS_KERMIT_TRACE_ADDR,
                                      sizeof(*kermit_trace));
  backend.platform = &platform;
  backend.gxm = gxm;
  backend.log_line_start = 1;
#ifndef VITAMIPS_MSFS_SAMPLE
  memset(&display, 0, sizeof(display));
  display.shared = platform.shared;
  display.map_mips_address = map_mips;
  display.map_offset = map_offset;
  display.invalidate = invalidate;
  display.draw = draw;
  display.backend_context = &backend;

  ping_service.name = "kermit.ping";
  ping_service.mode = 15;
  ping_service.channel = 0;
  ping_service.command = VITAMIPS_RPC_PING;
  ping_service.handle = ping;
  ping_service.context = 0;

  extra_service.name = "display.extra";
  extra_service.mode = 15;
  extra_service.channel = 0;
  extra_service.command = VITAMIPS_RPC_EXTRA_DRAW;
  extra_service.handle = vitamips_arm_display_handle_extra;
  extra_service.context = &display;

  /* Provider registry: the frozen legacy map plus dynamically assigned
     services, discovered by MIPS through the control plane. */
  vitamips_arm_service_table_init(&service_table);
  {
    static const VitaMipsServiceDescriptor legacy_services[] = {
      { VITAMIPS_SERVICE_CONTROL, VITAMIPS_CONTROL_ABI, 0,
        VITAMIPS_RPC_NEGOTIATE, 0, 0, VITAMIPS_TRANSPORT_RPC,
        VITAMIPS_CONTROL_MODE, VITAMIPS_CONTROL_CHANNEL, 0 },
      { VITAMIPS_SERVICE_MSFS, VITAMIPS_ABI_VERSION(1, 0), 0,
        VITAMIPS_MSFS_INIT, 0, 0, VITAMIPS_TRANSPORT_RPC,
        VITAMIPS_MSFS_MODE, VITAMIPS_MSFS_CHANNEL, 0 },
      { VITAMIPS_SERVICE_AUDIO_OUT, VITAMIPS_ABI_VERSION(1, 0), 0,
        VITAMIPS_AUDIO_OUTPUT, 0, 0, VITAMIPS_TRANSPORT_RPC,
        VITAMIPS_AUDIO_OUT_MODE, VITAMIPS_AUDIO_OUT_CHANNEL, 0 },
      { VITAMIPS_SERVICE_ME, VITAMIPS_ABI_VERSION(1, 0), 0,
        VITAMIPS_RPC_ME_EXEC, 0, 0, VITAMIPS_TRANSPORT_RPC, 6, 2, 0 },
      { VITAMIPS_SERVICE_GE, VITAMIPS_ABI_VERSION(1, 0), 0,
        VITAMIPS_GE_SUBMIT, 0, 0, VITAMIPS_TRANSPORT_RPC,
        VITAMIPS_GE_MODE, VITAMIPS_GE_CHANNEL, 0 },
    };
    uint32_t index;
    for (index = 0;
         index < sizeof(legacy_services) / sizeof(legacy_services[0]);
         index++)
      vitamips_arm_service_table_add_static(&service_table,
                                            &legacy_services[index]);
  }
  memset(&echo_descriptor, 0, sizeof(echo_descriptor));
  echo_descriptor.service_id = VITAMIPS_SERVICE_ECHO;
  echo_descriptor.abi_version = VITAMIPS_ECHO_ABI;
  echo_descriptor.capabilities = VITAMIPS_ECHO_CAP_MIX;
  echo_descriptor.command_base = VITAMIPS_ECHO_COMMAND_BASE;
  echo_descriptor.transport = VITAMIPS_TRANSPORT_RPC;
  vitamips_arm_service_table_add_dynamic(&service_table, &echo_descriptor);

  memset(&control, 0, sizeof(control));
  control.table = &service_table;
  control.map_offset = map_offset;
  control.writeback = writeback;
  control.backend_context = &backend;
  control_service.name = "vitamips.control";
  control_service.mode = VITAMIPS_CONTROL_MODE;
  control_service.channel = VITAMIPS_CONTROL_CHANNEL;
  control_service.command = VITAMIPS_RPC_NEGOTIATE;
  control_service.handle = vitamips_arm_control_handle;
  control_service.context = &control;

  memset(&echo, 0, sizeof(echo));
  echo_service.name = "vitamips.echo";
  echo_service.mode = echo_descriptor.mode;
  echo_service.channel = echo_descriptor.channel;
  echo_service.command = VITAMIPS_ECHO_COMMAND_BASE +
                         VITAMIPS_ECHO_COMMAND_MIX;
  echo_service.handle = vitamips_arm_echo_handle;
  echo_service.context = &echo;
#ifdef VITAMIPS_GE_SAMPLE
  memset(&ge, 0, sizeof(ge));
  vitamips_vita_ge_gxm_init(&ge_gxm, &platform, gxm);
  ge.map_offset = map_offset;
  ge.invalidate = invalidate;
  ge.writeback = writeback;
  ge.begin_list = vitamips_vita_ge_gxm_begin_list;
  ge.end_list = vitamips_vita_ge_gxm_end_list;
  ge.suspend_list = vitamips_vita_ge_gxm_suspend_list;
  ge.resume_list = vitamips_vita_ge_gxm_resume_list;
  ge.draw = vitamips_vita_ge_gxm_draw;
  ge.backend_context = &ge_gxm;
  ge_service.name = "vitamips.ge";
  ge_service.mode = VITAMIPS_GE_MODE;
  ge_service.channel = VITAMIPS_GE_CHANNEL;
  ge_service.command = VITAMIPS_GE_SUBMIT;
  ge_service.handle = vitamips_arm_ge_handle;
  ge_service.context = &ge;
#endif
#ifdef VITAMIPS_AUDIO_SAMPLE
  result = vitamips_vita_audio_init(&audio, &platform);
  if (result < 0) {
    sceClibPrintf("[VitaMips] audio init failed: %d\n", result);
    vitamips_vita_gxm_destroy(gxm);
    vitamips_vita_platform_stop(&platform);
    vitamips_vita_platform_finish(&platform);
    return result;
  }
  {
    static const uint32_t commands[6] = {
      VITAMIPS_AUDIO_REGISTER, VITAMIPS_AUDIO_GET_STATE,
      VITAMIPS_AUDIO_STOP, VITAMIPS_AUDIO_START,
      VITAMIPS_AUDIO_GET_REST, VITAMIPS_AUDIO_OUTPUT
    };
    uint32_t index;
    for (index = 0; index < 6u; index++) {
      audio_services[index].name = "kermit.audio";
      audio_services[index].mode = VITAMIPS_AUDIO_OUT_MODE;
      audio_services[index].channel = VITAMIPS_AUDIO_OUT_CHANNEL;
      audio_services[index].command = commands[index];
      audio_services[index].handle = vitamips_arm_audio_handle;
      audio_services[index].context = &audio.service;
    }
  }
#endif
#endif

#ifdef VITAMIPS_MSFS_SAMPLE
  sceIoMkdir("ux0:data/VitaMips", 0777);
  sceIoMkdir("ux0:data/VitaMips/ms0", 0777);
#ifdef VITAMIPS_MSFS_TRUSTED
  result = vitamips_vita_msfs_init_with_policy(
      &msfs, &platform, "ux0:data/VitaMips/ms0",
      VITAMIPS_ARM_MSFS_TRUSTED_NATIVE);
  sceClibPrintf("[VitaMips] WARNING: trusted native MSFS paths enabled\n");
#else
  result = vitamips_vita_msfs_init(&msfs, &platform,
                                   "ux0:data/VitaMips/ms0");
#endif
  if (result < 0) {
    sceClibPrintf("[VitaMips] MSFS init failed: %d\n", result);
    vitamips_vita_gxm_destroy(gxm);
    vitamips_vita_platform_stop(&platform);
    vitamips_vita_platform_finish(&platform);
    return result;
  }
  {
    uint32_t index;
    for (index = 0; index < 19u; index++) {
      msfs_services[index].name = "msfs";
      msfs_services[index].mode = VITAMIPS_MSFS_MODE;
      msfs_services[index].channel = VITAMIPS_MSFS_CHANNEL;
      msfs_services[index].command = msfs_commands[index];
      msfs_services[index].handle = vitamips_arm_msfs_handle;
      msfs_services[index].context = &msfs.service;
    }
  }
#endif

  vitamips_vita_transport_init(&transport, &platform);
#ifdef VITAMIPS_MSFS_SAMPLE
  result = 0;
  {
    uint32_t index;
    for (index = 0; result >= 0 && index < 19u; index++)
      result = vitamips_vita_transport_register(&transport,
                                                &msfs_services[index]);
  }
#else
  result = vitamips_vita_transport_register(&transport, &ping_service);
  if (result >= 0)
    result = vitamips_vita_transport_register(&transport, &extra_service);
  if (result >= 0)
    result = vitamips_vita_transport_register(&transport, &control_service);
  if (result >= 0)
    result = vitamips_vita_transport_register(&transport, &echo_service);
#ifdef VITAMIPS_GE_SAMPLE
  if (result >= 0)
    result = vitamips_vita_transport_register(&transport, &ge_service);
#endif
#ifdef VITAMIPS_AUDIO_SAMPLE
  {
    uint32_t index;
    for (index = 0; result >= 0 && index < 6u; index++)
      result = vitamips_vita_transport_register(&transport,
                                                &audio_services[index]);
  }
#endif
#endif
  if (result >= 0)
    result = vitamips_vita_transport_start(&transport);
  if (result < 0) {
    sceClibPrintf("[VitaMips] transport start failed: %d\n", result);
    vitamips_vita_transport_request_stop(&transport);
    vitamips_vita_platform_stop(&platform);
    vitamips_vita_transport_join(&transport);
#ifdef VITAMIPS_MSFS_SAMPLE
    vitamips_vita_msfs_finish(&msfs);
#elif defined(VITAMIPS_AUDIO_SAMPLE)
    vitamips_vita_audio_finish(&audio);
#endif
    vitamips_vita_gxm_destroy(gxm);
    vitamips_vita_platform_finish(&platform);
    return result;
  }
  platform.shared->arm_ready = 1;
  result = vitamips_vita_platform_start_suspend_ack(&platform,
                                                    suspend_quiesce, gxm);
  if (result < 0)
    sceClibPrintf("[VitaMips] suspend ack thread failed: %d\n", result);
  /* A homebrew titleid never receives AppMgr's cooperative close event, so
     Shell's PS/close gesture would kill the process mid-flight. Lock PS_BTN_2
     so that gesture cannot act; SELECT+START in the loop is the controlled
     exit instead (research/pspemu_ps_button_menu.md). */
  result = vitamips_vita_platform_lock_ps_button();
  sceClibPrintf("[VitaMips] PS button lock: %d\n", result);
#ifdef VITAMIPS_UPSTREAM_INTERRUPT_SAMPLE
  /* Exact direction exercised by the upstream VitaMips sample: ARM raises
     virtual interrupt 1 and bare-metal MIPS handles it. Keep this separate
     from Kermit request/response so a broken direction cannot mask the other. */
  result = sceCompatInterrupt(1);
  sceClibPrintf("[VitaMips] upstream sceCompatInterrupt(1): %d\n", result);
#endif
  memset(&pad, 0, sizeof(pad));
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  sceCtrlPeekBufferPositive(0, &pad, 1);
  vitamips_arm_input_translate(&input, pad.timeStamp, pad.buttons,
                               pad.lx, pad.ly, pad.rx, pad.ry);
  result = vitamips_vita_controller_publish(&input);
  if (result < 0)
    sceClibPrintf("[VitaMips] initial controller publish failed: %d\n", result);
  now = (uint64_t)sceKernelGetProcessTimeWide();
  psp_display = (volatile VitaMipsDisplayState *)
      vitamips_vita_map_mips_uncached(&platform, VITAMIPS_DISPLAY_STATE_ADDR,
                                      sizeof(*psp_display));
  if (!psp_display) {
    sceClibPrintf("[VitaMips] display state mapping failed\n");
  }
  last_vblank = (uint32_t)sceDisplayGetVcount();
  if (psp_display) {
    psp_display->vblank_sequence = 0;
    vitamips_display_publish_vblank(psp_display, last_vblank, now);
  }
  next_clock = now;
  next_blit = now;
  next_input = now;
  /* Process time is the clock shared with MIPS and stops during suspend, so
     neither PSP timers nor this deadline consume the sleeping interval. */
  {
    uint64_t stop_after = 9000000ull;
#ifdef VITAMIPS_SUSPEND_SAMPLE
    /* Long enough for a person to press the power button and wake again. */
    stop_after = 120000000ull;
#endif
    stop_at = now + stop_after;
  while ((now = (uint64_t)sceKernelGetProcessTimeWide()) < stop_at) {
    uint32_t vblank;
    result = vitamips_vita_platform_poll_power(&platform);
    if (result < 0) {
      sceClibPrintf("[VitaMips] compat resume failed\n");
      break;
    }
    if (result > 0)
      vitamips_vita_platform_lock_ps_button();
    if (vitamips_vita_platform_exit_requested(&platform)) {
      sceClibPrintf("[VitaMips] exit request received\n");
      break;
    }
    vblank = (uint32_t)sceDisplayGetVcount();
    if (now >= next_clock) {
      vitamips_vita_platform_publish_clock(&platform);
      /* kermit_display exposes scanline phase, so the MIPS monotonic clock
         needs substantially finer granularity than the old libc-only path. */
      next_clock = now + 1000u;
    }
    if (now >= next_input) {
      sceCtrlPeekBufferPositive(0, &pad, 1);
      /* Controlled exit combo. The PS button cannot reach a homebrew process
         without a kernel ctrl bridge (research/pspemu_ps_button_menu.md), so
         SELECT+START is the user-facing close; poll_power's ordered teardown
         and exit_to_liveboard then run on the way out. */
      if ((pad.buttons & (SCE_CTRL_SELECT | SCE_CTRL_START)) ==
          (SCE_CTRL_SELECT | SCE_CTRL_START) && !platform.exit_requested) {
        platform.exit_requested = 1;
        sceClibPrintf("[VitaMips] SELECT+START: exit requested\n");
      }
      vitamips_arm_input_translate(&input, pad.timeStamp, pad.buttons,
                                   pad.lx, pad.ly, pad.rx, pad.ry);
      result = vitamips_vita_controller_publish(&input);
      next_input = now + VITAMIPS_INPUT_DEFAULT_CYCLE_US;
    }
    if (psp_display && vblank != last_vblank) {
      VitaMipsDisplayConfig config_display;
      last_vblank = vblank;
      vitamips_display_publish_vblank(psp_display, vblank, now);
      /* The blit path drains the display queue, which waits out the pending
         flip - up to a whole frame. Blitting every vblank therefore pins the
         loop to 60Hz and starves the 1ms clock publish, stretching MIPS
         sceKernelDelayThread(1000) to ~17ms. ~10Hz is plenty for the PSP
         framebuffer view and keeps the loop fast between blits. */
      if (now >= next_blit &&
          vitamips_display_read(psp_display, &config_display) &&
          config_display.framebuffer &&
          (int32_t)(vblank - config_display.activate_vcount) >= 0 &&
          ((config_display.width == VITAMIPS_DISPLAY_WIDTH &&
            config_display.height == VITAMIPS_DISPLAY_HEIGHT) ||
           (config_display.width == VITAMIPS_VITA_WIDTH &&
            config_display.height == VITAMIPS_VITA_HEIGHT)) &&
          config_display.pixel_format <= 3u) {
        uint32_t bytes_per_pixel = config_display.pixel_format == 3u ? 4u : 2u;
        uint32_t bytes = config_display.buffer_width *
                         config_display.height * bytes_per_pixel;
        void *pixels = vitamips_vita_map_mips(&platform,
                                              config_display.framebuffer,
                                              bytes);
        if (pixels) {
          vitamips_vita_cache_invalidate(pixels, bytes);
          vitamips_vita_gxm_blit(gxm, pixels, config_display.width,
                                 config_display.height,
                                 config_display.buffer_width,
                                 config_display.pixel_format);
          next_blit = now + 100000u;
        }
      }
    }
    vitamips_arm_log_drain(platform.shared, log_sink, &backend);
    if (platform.shared->exception_count != 0u)
      break;
#ifdef VITAMIPS_GE_SAMPLE
    /* Capture only once a list has fully completed (OK, no continuation
       pending): a capture between spans would miss the draws of the later
       spans, and the multi-second ux0 write blocks the dispatcher, timing
       out any Kermit request the MIPS issues meanwhile. */
    if (!frame_capture_attempted && ge.last_primitive_count >= 2u &&
        ge.last_result == VITAMIPS_GE_DECODE_OK && !ge.contexts[0].active) {
      frame_capture_attempted = 1;
      sceIoMkdir("ux0:data/VitaMips", 0777);
      result = vitamips_vita_gxm_capture_ppm(
          gxm, "ux0:data/VitaMips/ge-frame.ppm");
      sceClibPrintf("[VitaMips] GE frame capture: result=%d path=%s\n",
                    result, "ux0:data/VitaMips/ge-frame.ppm");
    }
#endif
    if (pad.buttons & SCE_CTRL_START)
      break;
    sceKernelDelayThread(1000);
  }
  }
  vitamips_vita_platform_unlock_ps_button();

  {
    sceClibPrintf("[VitaMips] runner stopping: stage=%d arm=%d "
                  "ch0=%u/%u/%u/%u ch1=%u/%u/%u/%u "
                  "irq=%u pending=%08x seen=%u/%u/%u\n",
                  platform.shared->last_error, platform.shared->arm_ready,
                  platform.shared->mips_request[0],
                  platform.shared->mips_heartbeat[0],
                  platform.shared->wk_requests[0],
                  platform.shared->wk_getreq_fail[0],
                  platform.shared->mips_request[1],
                  platform.shared->mips_heartbeat[1],
                  platform.shared->wk_requests[1],
                  platform.shared->wk_getreq_fail[1],
                  platform.shared->interrupt_count,
                  platform.shared->dbg_last_pending,
                  platform.shared->dbg_response_seen[0],
                  platform.shared->dbg_response_seen[1],
                  platform.shared->dbg_response_seen[2]);
    if (platform.shared->exception_count != 0u) {
      sceClibPrintf("[VitaMips] MIPS exception: count=%u code=%u "
                    "cause=%08x epc=%08x badvaddr=%08x status=%08x\n",
                    platform.shared->exception_count,
                    vitamips_exception_code(platform.shared->exception_cause),
                    platform.shared->exception_cause,
                    platform.shared->exception_epc,
                    platform.shared->exception_bad_vaddr,
                    platform.shared->exception_status);
    }
#ifdef VITAMIPS_GE_SAMPLE
    sceClibPrintf("[VitaMips] GE service: result=%d words=%u consumed=%u "
                  "primitives=%u stage=%s\n",
                  ge.last_result, ge.last_word_count,
                  ge.last_words_consumed, ge.last_primitive_count,
                  vitamips_vita_gxm_last_stage(gxm));
    sceClibPrintf("[VitaMips] GE texture cache: hits=%u misses=%u resets=%u\n",
                  vitamips_vita_gxm_ge_texture_cache_hits(gxm),
                  vitamips_vita_gxm_ge_texture_cache_misses(gxm),
                  vitamips_vita_gxm_ge_texture_cache_resets(gxm));
#endif
    if (kermit_trace &&
        kermit_trace->magic == VITAMIPS_KERMIT_TRACE_MAGIC) {
      sceClibPrintf("[VitaMips] Kermit trace: seq=%u phase=%u "
                    "slot=%08x/%08x bit=%08x bus=%08x/%08x/%08x "
                    "raise=%08x/%08x/%08x timeout=%u response=%u "
                    "response_addr=%08x\n",
                    kermit_trace->sequence, kermit_trace->phase,
                    kermit_trace->mode_command, kermit_trace->request_addr,
                    kermit_trace->request_bit, kermit_trace->bus_before,
                    kermit_trace->bus_command_after, kermit_trace->bus_after,
                    kermit_trace->raise_before, kermit_trace->raise_cleared,
                    kermit_trace->raise_set, kermit_trace->timeouts,
                    kermit_trace->responses, kermit_trace->reserved);
    }
  }
  /* Ordered teardown mirroring ScePspemuErrDlg's reversed shutdown path
     (research/pspemu_shutdown_flow.md): join every Compat producer before
     Stop, so Compat never drops to state 1 while a transport thread is
     still mid sceCompatWaitAndGetRequest/sceCompatReturnValueEx. */
  vitamips_vita_transport_request_stop(&transport);
  vitamips_vita_transport_join(&transport);
  vitamips_vita_platform_stop(&platform);
#ifdef VITAMIPS_MSFS_SAMPLE
  vitamips_vita_msfs_finish(&msfs);
#elif defined(VITAMIPS_AUDIO_SAMPLE)
  vitamips_vita_audio_finish(&audio);
#endif
  vitamips_vita_gxm_destroy(gxm);
  vitamips_vita_platform_finish(&platform);
  if (vitamips_vita_platform_exit_requested(&platform))
    vitamips_vita_platform_exit_to_liveboard(&platform);
  return 0;
}
