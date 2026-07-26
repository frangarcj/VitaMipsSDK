#include <psp2/ctrl.h>
#include <psp2/io/stat.h>

#include <string.h>

#include <vitamips/arm/vita/harness.h>

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));

void vitamips_harness_init(VitaMipsHarness *harness, VitaMipsHost *host,
                           const VitaMipsHarnessConfig *config)
{
  memset(harness, 0, sizeof(*harness));
  if (config)
    harness->config = *config;
  if (harness->config.stop_after_us)
    harness->stop_at = vitamips_host_now(host) + harness->config.stop_after_us;
  if (harness->config.capture_delay_us)
    harness->next_capture_at =
        vitamips_host_now(host) + harness->config.capture_delay_us;
}

static void harness_capture_frame(VitaMipsHarness *harness, VitaMipsHost *host)
{
  VitaMipsArmGeService *ge = harness->config.ge;
  int result;
  /* GE captures wait until a list has fully completed (OK, no continuation
     pending): a capture between spans would miss later draws. Direct-display
     captures instead use an explicit delay. The multi-second ux0 write blocks
     the dispatcher, so either path must avoid in-flight Kermit requests. */
  if (!harness->config.ge_capture_path ||
      (!ge && !harness->config.capture_display))
    return;
  if (harness->config.recapture_interval_us == 0) {
    if (harness->frame_capture_attempted)
      return;
  } else if (vitamips_host_now(host) < harness->next_capture_at) {
    return;
  }
  /* The GE-state gating only guards the one-shot sample capture; recapture
     mode also wants frames produced by the direct LCDC blit path, which
     involves no GE list at all. */
  if (harness->config.recapture_interval_us == 0 &&
      vitamips_host_now(host) < harness->next_capture_at)
    return;
  if (harness->config.recapture_interval_us == 0 &&
      !harness->config.capture_display &&
      (ge->last_primitive_count < 2u ||
       ge->last_result != VITAMIPS_GE_DECODE_OK || ge->contexts[0].active))
    return;
  if (harness->config.recapture_interval_us == 0) {
    /* The capture reads the swapchain front buffer, so it must wait until
       the GUEST's own sceDisplaySetFrameBuf publication has been scanned
       out. The power-on latch (sequence 2) also produces presents, and its
       8888 interpretation of a 565 frame captures as garbage - so require
       the display sequence to have moved past power-on AND one further
       scanout present after that observation. */
    if (!harness->publish_seen) {
      if (!host->psp_display || host->psp_display->sequence < 4u)
        return;
      harness->publish_seen = 1;
      harness->presents_at_publish =
          vitamips_vita_gxm_scanout_presents(host->gxm);
      return;
    }
    if (vitamips_vita_gxm_scanout_presents(host->gxm) <=
        harness->presents_at_publish)
      return;
  }
  harness->frame_capture_attempted = 1;
  harness->next_capture_at = vitamips_host_now(host) +
                             harness->config.recapture_interval_us;
  sceIoMkdir("ux0:data/VitaMips", 0777);
  result = vitamips_vita_gxm_capture_ppm(host->gxm,
                                         harness->config.ge_capture_path);
  sceClibPrintf("[VitaMips] GE frame capture: result=%d path=%s\n", result,
                harness->config.ge_capture_path);
}

int vitamips_harness_should_stop(VitaMipsHarness *harness, VitaMipsHost *host)
{
  if (!harness || !host)
    return 1;
  harness_capture_frame(harness, host);
  if (harness->stop_at && vitamips_host_now(host) >= harness->stop_at) {
    harness->stop_reason = "timeout";
    return 1;
  }
  {
    /* Interactive payloads own the pad; a bare START belongs to the game.
       The classic PSP-homebrew exit chord stops the runner. */
    uint32_t exit_chord = SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER |
                          SCE_CTRL_SELECT | SCE_CTRL_START;
    if ((vitamips_host_buttons(host) & exit_chord) == exit_chord) {
      harness->stop_reason = "exit-chord";
      return 1;
    }
  }
  return 0;
}

void vitamips_harness_report(const VitaMipsHarness *harness,
                             VitaMipsHost *host)
{
  volatile VitaMipsShared *shared;
  volatile VitaMipsKermitTrace *kermit_trace;
  const char *stop_reason;
  if (!harness || !host || !host->platform.shared)
    return;
  shared = host->platform.shared;
  kermit_trace = host->kermit_trace;
  stop_reason = harness->stop_reason;
  if (!stop_reason && shared->exception_count != 0u)
    stop_reason = "mips-exception";
  else if (!stop_reason && host->platform.exit_requested)
    stop_reason = "exit-request";
  else if (!stop_reason && shared->last_error >= 0x100 &&
           shared->last_error < 0x200)
    stop_reason = "payload-exit";
  else if (!stop_reason)
    stop_reason = "host-tick";
  sceClibPrintf("[VitaMips] runner stopping: reason=%s stage=%d arm=%d "
                "ch0=%u/%u/%u/%u ch1=%u/%u/%u/%u "
                "irq=%u pending=%08x seen=%u/%u/%u\n",
                stop_reason, shared->last_error, shared->arm_ready,
                shared->mips_request[0], shared->mips_heartbeat[0],
                shared->wk_requests[0], shared->wk_getreq_fail[0],
                shared->mips_request[1], shared->mips_heartbeat[1],
                shared->wk_requests[1], shared->wk_getreq_fail[1],
                shared->interrupt_count, shared->dbg_last_pending,
                shared->dbg_response_seen[0], shared->dbg_response_seen[1],
                shared->dbg_response_seen[2]);
  if (shared->exception_count != 0u) {
    sceClibPrintf("[VitaMips] MIPS exception: count=%u code=%u "
                  "cause=%08x epc=%08x badvaddr=%08x status=%08x\n",
                  shared->exception_count,
                  vitamips_exception_code(shared->exception_cause),
                  shared->exception_cause, shared->exception_epc,
                  shared->exception_bad_vaddr, shared->exception_status);
  }
  if (harness->config.ge) {
    sceClibPrintf("[VitaMips] GE service: result=%d words=%u consumed=%u "
                  "primitives=%u stage=%s\n",
                  harness->config.ge->last_result,
                  harness->config.ge->last_word_count,
                  harness->config.ge->last_words_consumed,
                  harness->config.ge->last_primitive_count,
                  vitamips_vita_gxm_last_stage(host->gxm));
    /* "revalidated" is appended after the fields deploy.sh pins for sample
       24 so that hardware assertion keeps matching verbatim. */
    sceClibPrintf("[VitaMips] GE texture cache: hits=%u misses=%u resets=%u "
                  "revalidated=%u\n",
                  vitamips_vita_gxm_ge_texture_cache_hits(host->gxm),
                  vitamips_vita_gxm_ge_texture_cache_misses(host->gxm),
                  vitamips_vita_gxm_ge_texture_cache_resets(host->gxm),
                  vitamips_vita_gxm_ge_texture_cache_revalidated(host->gxm));
    sceClibPrintf("[VitaMips] GE depth target: switches=%u\n",
                  vitamips_vita_gxm_ge_depth_target_switches(host->gxm));
  }
  if (kermit_trace && kermit_trace->magic == VITAMIPS_KERMIT_TRACE_MAGIC) {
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
