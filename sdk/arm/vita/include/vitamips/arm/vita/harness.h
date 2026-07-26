#ifndef VITAMIPS_ARM_VITA_HARNESS_H
#define VITAMIPS_ARM_VITA_HARNESS_H

#include <stdint.h>

#include <vitamips/arm/services/ge.h>
#include <vitamips/arm/vita/host.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Test-bench behaviour layered on top of the host as a client: bounded run
   time, the legacy START debug exit, one-shot GE frame capture and the
   hardware-log evidence dump. Samples and regression runs link this; real
   applications do not. */
typedef struct VitaMipsHarnessConfig {
  /* 0 disables the timeout. Process time stops during suspend, so the
     deadline does not consume the sleeping interval. */
  uint64_t stop_after_us;
  /* A path plus either a completed GE list or capture_display arms the
     one-shot frame capture. */
  VitaMipsArmGeService *ge;
  const char *ge_capture_path;
  /* Capture a direct display scanout even when the payload submits no GE
     list. Useful for validating framebuffer address/format/stride paths. */
  int capture_display;
  /* Delay a one-shot capture so guest-side setup/RPC work can finish before
     the blocking ux0 write temporarily pauses the dispatcher. */
  uint64_t capture_delay_us;
  /* 0 keeps the one-shot capture. Nonzero re-captures the latest completed
     frame at most once per interval - a bring-up aid; each ux0 write blocks
     the dispatcher, so keep the interval in seconds. */
  uint64_t recapture_interval_us;
} VitaMipsHarnessConfig;

typedef struct VitaMipsHarness {
  VitaMipsHarnessConfig config;
  uint64_t stop_at;
  int frame_capture_attempted;
  uint64_t next_capture_at;
  uint32_t presents_at_publish;
  int publish_seen;
  const char *stop_reason;
} VitaMipsHarness;

/* Call after vitamips_host_start so the deadline anchors to the loop clock. */
void vitamips_harness_init(VitaMipsHarness *harness, VitaMipsHost *host,
                           const VitaMipsHarnessConfig *config);
/* Run once per loop iteration after vitamips_host_tick. Returns nonzero
   when the bench wants the loop to end (deadline or START). */
int vitamips_harness_should_stop(VitaMipsHarness *harness, VitaMipsHost *host);
/* Print the stopping evidence: worker metrics, MIPS exception state, GE
   statistics when compiled in, and the Kermit trace block. */
void vitamips_harness_report(const VitaMipsHarness *harness,
                             VitaMipsHost *host);

#ifdef __cplusplus
}
#endif

#endif
