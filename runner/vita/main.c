#include <psp2/compat.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>

#include <stdint.h>
#include <string.h>

#include <vitamips/arm/service_ops.h>
#include <vitamips/arm/services/audio.h>
#include <vitamips/arm/services/display.h>
#include <vitamips/arm/services/echo.h>
#include <vitamips/arm/services/ge.h>
#include <vitamips/arm/services/msfs.h>
#include <vitamips/arm/vita/audio.h>
#include <vitamips/arm/vita/ge_gxm.h>
#include <vitamips/arm/vita/harness.h>
#include <vitamips/arm/vita/host.h>
#include <vitamips/arm/vita/msfs.h>
#include <vitamips/audio.h>
#include <vitamips/echo.h>
#include <vitamips/ge.h>
#include <vitamips/msfs.h>
#include <vitamips/rpc_contract.h>

#include "bsod.h"

#define LICENSE_NAME "AA0000-AAAA00000_00-0000000000000000"

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));
extern uint8_t _binary_res_payload_bin_start;
extern uint8_t _binary_res_payload_bin_size;
extern uint8_t _binary_res_license_rif_start;
extern uint8_t _binary_res_license_rif_size;

/* Reference composition root: one service surface for every sample. All
   standard bundles compile and register in every build; the payload selects
   what it actually uses through control-plane negotiation. Lifecycle,
   transport and loop policy live in the host, bench behaviour (timeout,
   capture, evidence dump) lives in the harness. */
static VitaMipsHost host;

static VitaMipsArmDisplayService display;
static VitaMipsArmEchoService echo;
static VitaMipsServiceDescriptor echo_descriptor;
static VitaMipsArmGeService ge;
static VitaMipsVitaGeGxm ge_gxm;
static VitaMipsVitaAudio audio;
static VitaMipsVitaMsfs msfs;

static int ping(void *context, const VitaMipsKermitRequest *request,
                uint64_t *response)
{
  (void)context;
  (void)request;
  *response = VITAMIPS_RPC_PING_REPLY;
  return 0;
}

static int legacy_draw(void *context, const int32_t *coords,
                       uint32_t vertex_count, uint32_t color)
{
  (void)context;
  return vitamips_vita_gxm_draw_legacy(host.gxm, coords, vertex_count, color);
}

static int display_start(void *context)
{
  VitaMipsArmDisplayService *service = context;
  service->shared = host.platform.shared;
  service->map_mips_address = vitamips_host_map_mips;
  service->map_offset = vitamips_host_map_offset;
  service->invalidate = vitamips_host_cache_invalidate;
  service->draw = legacy_draw;
  service->backend_context = &host;
  return 0;
}

static const uint32_t ping_commands[1] = { VITAMIPS_RPC_PING };
static VitaMipsServiceOps ping_ops = {
  .name = "kermit.ping",
  .mode = 15u,
  .channel = 0u,
  .commands = ping_commands,
  .command_count = 1u,
  .handle = ping,
};

static const uint32_t extra_commands[1] = { VITAMIPS_RPC_EXTRA_DRAW };
static VitaMipsServiceOps display_ops = {
  .name = "display.extra",
  .mode = 15u,
  .channel = 0u,
  .commands = extra_commands,
  .command_count = 1u,
  .handle = vitamips_arm_display_handle_extra,
  .context = &display,
  .start = display_start,
};

static const uint32_t echo_commands[1] = {
  VITAMIPS_ECHO_COMMAND_BASE + VITAMIPS_ECHO_COMMAND_MIX
};
static VitaMipsServiceOps echo_ops = {
  .name = "vitamips.echo",
  .descriptor = &echo_descriptor,
  .dynamic = 1,
  .commands = echo_commands,
  .command_count = 1u,
  .handle = vitamips_arm_echo_handle,
  .context = &echo,
};

/* The GE service has one backend_context and it belongs to the GXM
   backend; the map/cache callbacks must not reinterpret it as the host
   (that read lists from a garbage pointer - the third context-cast bug of
   the runner-on-host-library refactor). They use the globals instead. */
static void *ge_map_offset(void *context, uint32_t offset, uint32_t size)
{
  (void)context;
  /* Lists can live in any guest RAM, not only the 8 MiB RPC window. */
  return vitamips_vita_map_mips(&host.platform,
                                VITAMIPS_CDRAM_PSP_BASE + offset, size);
}

static void ge_cache_invalidate(void *context, void *address, uint32_t size)
{
  (void)context;
  vitamips_vita_cache_invalidate(address, size);
}

static void ge_cache_writeback(void *context, void *address, uint32_t size)
{
  (void)context;
  vitamips_vita_cache_writeback(address, size);
}

static int ge_start(void *context)
{
  VitaMipsArmGeService *service = context;
  vitamips_vita_ge_gxm_init(&ge_gxm, &host.platform, host.gxm);
  service->map_offset = ge_map_offset;
  service->invalidate = ge_cache_invalidate;
  service->writeback = ge_cache_writeback;
  service->begin_list = vitamips_vita_ge_gxm_begin_list;
  service->end_list = vitamips_vita_ge_gxm_end_list;
  service->suspend_list = vitamips_vita_ge_gxm_suspend_list;
  service->resume_list = vitamips_vita_ge_gxm_resume_list;
  service->wait_idle = vitamips_vita_ge_gxm_wait_idle;
  service->last_fence = vitamips_vita_ge_gxm_last_fence;
  service->draw = vitamips_vita_ge_gxm_draw;
  service->backend_context = &ge_gxm;
  return 0;
}

static void ge_tick(void *context, uint64_t now_us)
{
  (void)context;
  (void)now_us;
  vitamips_vita_ge_gxm_publish_retired(&ge_gxm);
}

static const uint32_t ge_commands[1] = { VITAMIPS_GE_SUBMIT };
static VitaMipsServiceOps ge_ops = {
  .name = "vitamips.ge",
  .mode = VITAMIPS_GE_MODE,
  .channel = VITAMIPS_GE_CHANNEL,
  .commands = ge_commands,
  .command_count = 1u,
  .handle = vitamips_arm_ge_handle,
  .context = &ge,
  .start = ge_start,
  .tick = ge_tick,
};

static int audio_start(void *context)
{
  /* ops.context points at the inner VitaMipsArmAudioService for the handler;
     init wants the outer backend struct. Casting context here corrupted
     adjacent BSS and left the real ops table empty. */
  int result;
  (void)context;
  result = vitamips_vita_audio_init(&audio, &host.platform);
  if (result < 0)
    sceClibPrintf("[VitaMips] audio init failed: %d\n", result);
  return result;
}

static void audio_stop(void *context)
{
  (void)context;
  vitamips_vita_audio_finish(&audio);
}

static const uint32_t audio_commands[6] = {
  VITAMIPS_AUDIO_REGISTER, VITAMIPS_AUDIO_GET_STATE,
  VITAMIPS_AUDIO_STOP, VITAMIPS_AUDIO_START,
  VITAMIPS_AUDIO_GET_REST, VITAMIPS_AUDIO_OUTPUT
};
static VitaMipsServiceOps audio_ops = {
  .name = "kermit.audio",
  .mode = VITAMIPS_AUDIO_OUT_MODE,
  .channel = VITAMIPS_AUDIO_OUT_CHANNEL,
  .commands = audio_commands,
  .command_count = 6u,
  .handle = vitamips_arm_audio_handle,
  .context = &audio.service,
  .start = audio_start,
  .stop = audio_stop,
};

static int msfs_start(void *context)
{
  /* Same shape as audio_start: ops.context is the inner service struct for
     the handler; init takes the outer backend. The old cast initialized the
     wrong memory and every MSFS command answered ENOSYS. */
  int result;
  (void)context;
  sceIoMkdir("ux0:data/VitaMips", 0777);
  sceIoMkdir("ux0:data/VitaMips/ms0", 0777);
#ifdef VITAMIPS_MSFS_TRUSTED
  result = vitamips_vita_msfs_init_with_policy(
      &msfs, &host.platform, "ux0:data/VitaMips/ms0",
      VITAMIPS_ARM_MSFS_TRUSTED_NATIVE);
  sceClibPrintf("[VitaMips] WARNING: trusted native MSFS paths enabled\n");
#else
  result = vitamips_vita_msfs_init(&msfs, &host.platform,
                                   "ux0:data/VitaMips/ms0");
#endif
  if (result < 0)
    sceClibPrintf("[VitaMips] MSFS init failed: %d\n", result);
  return result;
}

static void msfs_stop(void *context)
{
  (void)context;
  vitamips_vita_msfs_finish(&msfs);
}

static const uint32_t msfs_commands[19] = {
  VITAMIPS_MSFS_OPEN, VITAMIPS_MSFS_CLOSE, VITAMIPS_MSFS_READ,
  VITAMIPS_MSFS_WRITE, VITAMIPS_MSFS_LSEEK, VITAMIPS_MSFS_MKDIR,
  VITAMIPS_MSFS_RMDIR, VITAMIPS_MSFS_RENAME, VITAMIPS_MSFS_REMOVE,
  VITAMIPS_MSFS_GETSTAT, VITAMIPS_MSFS_DOPEN, VITAMIPS_MSFS_DCLOSE,
  VITAMIPS_MSFS_DREAD, VITAMIPS_MSFS_CHSTAT, VITAMIPS_MSFS_CHDIR,
  VITAMIPS_MSFS_DEVCTL, VITAMIPS_MSFS_IOCTL, VITAMIPS_MSFS_INIT,
  VITAMIPS_MSFS_EXIT
};

static VitaMipsServiceOps msfs_ops = {
  .name = "msfs",
  .mode = VITAMIPS_MSFS_MODE,
  .channel = VITAMIPS_MSFS_CHANNEL,
  .commands = msfs_commands,
  .command_count = 19u,
  .handle = vitamips_arm_msfs_handle,
  .context = &msfs.service,
  .start = msfs_start,
  .stop = msfs_stop,
};

/* The frozen legacy map, advertised so MIPS negotiation matches the
   pre-contract runner. Bundles stay descriptor-less; these entries only
   feed the control plane. */
static const VitaMipsServiceDescriptor legacy_descriptors[] = {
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

static int register_bundles(void)
{
  uint32_t index;
  int result;
  for (index = 0;
       index < sizeof(legacy_descriptors) / sizeof(legacy_descriptors[0]);
       index++) {
    result = vitamips_host_advertise(&host, &legacy_descriptors[index]);
    if (result < 0)
      return result;
  }
  memset(&echo_descriptor, 0, sizeof(echo_descriptor));
  echo_descriptor.service_id = VITAMIPS_SERVICE_ECHO;
  echo_descriptor.abi_version = VITAMIPS_ECHO_ABI;
  echo_descriptor.capabilities = VITAMIPS_ECHO_CAP_MIX;
  echo_descriptor.command_base = VITAMIPS_ECHO_COMMAND_BASE;
  echo_descriptor.transport = VITAMIPS_TRANSPORT_RPC;
  result = vitamips_host_add_service(&host, &ping_ops);
  if (result >= 0)
    result = vitamips_host_add_service(&host, &display_ops);
  if (result >= 0)
    result = vitamips_host_add_service(&host, &echo_ops);
  if (result >= 0)
    result = vitamips_host_add_service(&host, &ge_ops);
  if (result >= 0)
    result = vitamips_host_add_service(&host, &audio_ops);
  if (result >= 0)
    result = vitamips_host_add_service(&host, &msfs_ops);
  return result;
}

int main(void)
{
  VitaMipsHostConfig config;
  VitaMipsHarnessConfig harness_config;
  VitaMipsHarness harness;
  int result;

  sceClibPrintf("[VitaMips] runner starting\n");
#ifdef VITAMIPS_RUN_SECONDS
  /* Unattended run: nobody touches the console, which otherwise locks the
     screen and suspends about 10 s in. */
  sceKernelPowerLock(SCE_KERNEL_POWER_TICK_DEFAULT);
#endif
  memset(&config, 0, sizeof(config));
  config.platform.payload = &_binary_res_payload_bin_start;
  config.platform.payload_size = (size_t)&_binary_res_payload_bin_size;
  config.platform.license = &_binary_res_license_rif_start;
  config.platform.license_size = (size_t)&_binary_res_license_rif_size;
  config.platform.license_name = LICENSE_NAME;
  config.enable_control = 1;
#ifdef VITAMIPS_PAYLOAD_FROM_FILE
  /* Opt-in fast iteration: deploy an encrypted payload file instead of
     rebuilding the VPK. The embedded payload remains the fallback when the
     file is absent; a present but invalid file fails start loudly. */
  config.payload_path = "ux0:data/VitaMips/payload.bin";
#endif
  result = vitamips_host_init(&host, &config);
  if (result >= 0)
    result = register_bundles();
  if (result < 0) {
    sceClibPrintf("[VitaMips] composition failed: %d\n", result);
    return result;
  }
  result = vitamips_host_start(&host);
  if (result < 0)
    return result;
#ifdef VITAMIPS_UPSTREAM_INTERRUPT_SAMPLE
  /* Exact direction exercised by the upstream VitaMips sample: ARM raises
     virtual interrupt 1 and bare-metal MIPS handles it. Keep this separate
     from Kermit request/response so a broken direction cannot mask the other. */
  result = sceCompatInterrupt(1);
  sceClibPrintf("[VitaMips] upstream sceCompatInterrupt(1): %d\n", result);
#endif
  memset(&harness_config, 0, sizeof(harness_config));
#if defined(VITAMIPS_SUSPEND_SAMPLE)
  /* Long enough for a person to press the power button and wake again. */
  harness_config.stop_after_us = 120000000ull;
#elif defined(VITAMIPS_PAYLOAD_FROM_FILE)
  /* Interactive development runner: the application owns its lifetime; the
     PS-button/lifecycle path remains the way out. */
#ifdef VITAMIPS_RUN_SECONDS
  /* Timed test run: exit cleanly, because this runner outlives destroy and
     kill and would keep eboot.bin open. */
  harness_config.stop_after_us = VITAMIPS_RUN_SECONDS * 1000000ull;
#else
  harness_config.stop_after_us = 0;
#endif
#else
  harness_config.stop_after_us = 9000000ull;
#endif
  /* GE samples capture after a completed list. A sample may opt into a
     direct-display capture when it specifically validates scanout. */
  harness_config.ge = &ge;
  harness_config.ge_capture_path = "ux0:data/VitaMips/ge-frame.ppm";
#ifdef VITAMIPS_DISPLAY_CAPTURE_SAMPLE
  harness_config.capture_display = 1;
  harness_config.capture_delay_us = 2000000ull;
#endif
#ifdef VITAMIPS_PAYLOAD_FROM_FILE
  /* Frame recapture stays off by default even for bring-up: each multi-second
     ux0 write blocks the dispatcher and times out in-flight Kermit requests,
     which broke every MSFS open while it ran at 5 s. Opt in explicitly when
     display output is the thing being debugged. */
#ifdef VITAMIPS_FRAME_RECAPTURE
  harness_config.recapture_interval_us = 5000000ull;
#endif
#endif
  vitamips_harness_init(&harness, &host, &harness_config);
#ifdef VITAMIPS_PAYLOAD_FROM_FILE
  {
    /* Interactive bring-up heartbeat: surface the MIPS stage while an
       application produces no output of its own, plus the presented-frame
       rate so performance regressions show up in the log. */
    uint64_t next_heartbeat = 0;
    uint64_t last_heartbeat = 0;
    uint32_t last_presents = 0;
    /* One-shot screenshot well after boot, when the application is
       rendering; a single ux0 write does not starve the dispatcher the
       way the periodic recapture did. */
#ifdef VITAMIPS_RUN_SECONDS
    uint64_t capture_at = vitamips_host_now(&host) +
        (VITAMIPS_RUN_SECONDS - 10u) * 1000000ull;
#else
    uint64_t capture_at = vitamips_host_now(&host) + 45000000ull;
#endif
    uint32_t last_scenes = 0;
    uint32_t last_lists = 0;
    while (vitamips_host_tick(&host)) {
      uint64_t now;
      if (vitamips_harness_should_stop(&harness, &host))
        break;
      volatile VitaMipsShared *exit_shared = host.platform.shared;
      /* 0x200+ is the exception stage range - that path renders the crash
         screen instead of reporting a clean exit. */
      if (exit_shared && exit_shared->last_error >= 0x100 &&
          exit_shared->last_error < 0x200 &&
          exit_shared->log.head == exit_shared->log.tail) {
        /* The payload called _exit and its log is drained: leave, so the
           next companion launch gets a fresh process instead of poking a
           finished one. */
        sceClibPrintf("[VitaMips] payload exited: status=%d\n",
                      (int)exit_shared->last_error - 0x100);
        break;
      }
      now = vitamips_host_now(&host);
      if (capture_at != 0 && now >= capture_at) {
        int capture_result = vitamips_vita_gxm_capture_ppm(
            host.gxm, "ux0:data/VitaMips/ge-frame.ppm");
        sceClibPrintf("[VitaMips] one-shot capture: %d\n", capture_result);
        capture_at = 0;
      }
      if (now >= next_heartbeat) {
        volatile VitaMipsShared *shared = host.platform.shared;
#ifdef VITAMIPS_RUN_SECONDS
        /* The power lock alone does not stop the idle timers. */
        sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
#endif
        {
          uint32_t scenes = vitamips_vita_gxm_ge_scene_count(host.gxm);
          uint32_t lists = vitamips_vita_gxm_ge_list_count(host.gxm);
          sceClibPrintf("[VitaMips] hb ge: scenes=%u lists=%u rejected=%u "
                        "stalls=%u vhigh=%u\n",
                        (unsigned)(scenes - last_scenes),
                        (unsigned)(lists - last_lists),
                        (unsigned)ge.state.rejected_draws,
                        (unsigned)vitamips_vita_gxm_ge_vertex_arena_stalls(
                            host.gxm),
                        (unsigned)vitamips_vita_gxm_ge_vertex_high_water(
                            host.gxm));
          last_scenes = scenes;
          last_lists = lists;
        }
        {
          static uint64_t last_list_us;
          static uint64_t last_stage_us;
          uint64_t list_us = vitamips_vita_gxm_ge_list_us(host.gxm);
          uint64_t stage_us = vitamips_vita_gxm_ge_stage_us(host.gxm);
          sceClibPrintf("[VitaMips] hb ge-time: lists_ms=%u stage_ms=%u\n",
                        (unsigned)((list_us - last_list_us) / 1000u),
                        (unsigned)((stage_us - last_stage_us) / 1000u));
          last_list_us = list_us;
          last_stage_us = stage_us;
        }
        {
          const uint32_t *breaks = vitamips_vita_gxm_ge_scene_breaks(host.gxm);
          sceClibPrintf("[VitaMips] hb ge-breaks: target=%u list=%u suspend=%u "
                        "self=%u readback=%u stencil=%u arena=%u\n",
                        (unsigned)breaks[0], (unsigned)breaks[1],
                        (unsigned)breaks[2], (unsigned)breaks[3],
                        (unsigned)breaks[4], (unsigned)breaks[5],
                        (unsigned)breaks[6]);
        }
        sceClibPrintf("[VitaMips] hb audio: blocks=%u gaps=%u errors=%u/%u\n",
                      (unsigned)audio.native_blocks, (unsigned)audio.gaps,
                      (unsigned)audio.producer_errors,
                      (unsigned)audio.consumer_errors);
        if (shared)
          sceClibPrintf("[VitaMips] hb: stage=%d exc=%u cause=%08x "
                        "epc=%08x bad=%08x log=%u/%u dropped=%u\n",
                        (int)shared->last_error,
                        (unsigned)shared->exception_count,
                        (unsigned)shared->exception_cause,
                        (unsigned)shared->exception_epc,
                        (unsigned)shared->exception_bad_vaddr,
                        (unsigned)shared->log.head,
                        (unsigned)shared->log.tail,
                        (unsigned)shared->log.dropped);
        {
          uint32_t presents = vitamips_vita_gxm_scanout_presents(host.gxm);
          uint32_t skips = vitamips_vita_gxm_scanout_skips(host.gxm) -
              vitamips_vita_gxm_scanout_retries(host.gxm);
          if (last_heartbeat != 0 && now > last_heartbeat) {
            uint64_t elapsed = now - last_heartbeat;
            uint32_t fps_x10 = (uint32_t)((uint64_t)(presents -
                last_presents) * 10000000ull / elapsed);
            sceClibPrintf("[VitaMips] hb scanout: %u.%u fps "
                          "presents=%u skips=%u tex=%u/%u/%u gpuw=%u "
                          "stage=%s\n",
                          fps_x10 / 10u, fps_x10 % 10u, presents, skips,
                          (unsigned)vitamips_vita_gxm_ge_texture_cache_hits(
                              host.gxm),
                          (unsigned)
                          vitamips_vita_gxm_ge_texture_cache_misses(
                              host.gxm),
                          (unsigned)
                          vitamips_vita_gxm_ge_texture_cache_resets(
                              host.gxm),
                          (unsigned)vitamips_vita_gxm_ge_gpu_idle_waits(
                              host.gxm),
                          vitamips_vita_gxm_last_stage(host.gxm));
            /* Unsupported-GE telemetry (roadmap: no silent opcode drops):
               only when something was actually recorded, so a clean title
               keeps a clean log. mask words print high-to-low, opcodes
               0xE0-0xFF first. */
            if (ge.state.unsupported_words != 0u)
              sceClibPrintf("[VitaMips] hb ge-unsupported: words=%u "
                            "mask=%08x%08x%08x%08x%08x%08x%08x%08x\n",
                            (unsigned)ge.state.unsupported_words,
                            (unsigned)ge.state.unsupported_mask[7],
                            (unsigned)ge.state.unsupported_mask[6],
                            (unsigned)ge.state.unsupported_mask[5],
                            (unsigned)ge.state.unsupported_mask[4],
                            (unsigned)ge.state.unsupported_mask[3],
                            (unsigned)ge.state.unsupported_mask[2],
                            (unsigned)ge.state.unsupported_mask[1],
                            (unsigned)ge.state.unsupported_mask[0]);
          }
          last_presents = presents;
          last_heartbeat = now;
        }
        next_heartbeat = now + 3000000ull;
      }
    }
  }
#else
  while (vitamips_host_tick(&host)) {
    if (vitamips_harness_should_stop(&harness, &host))
      break;
  }
#endif
  if (host.platform.shared && host.platform.shared->exception_count != 0u)
    vitamips_bsod_run(host.gxm, host.platform.shared);
  vitamips_vita_platform_unlock_ps_button();
  vitamips_harness_report(&harness, &host);
#ifdef VITAMIPS_RUN_SECONDS
  /* Shutdown does not return, and a process still holding this one never ends. */
  sceKernelPowerUnlock(SCE_KERNEL_POWER_TICK_DEFAULT);
#endif
  vitamips_host_shutdown(&host);
  return 0;
}
