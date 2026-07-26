#ifndef VITAMIPS_ARM_VITA_PLATFORM_H
#define VITAMIPS_ARM_VITA_PLATFORM_H

#include <stddef.h>
#include <stdint.h>
#include <psp2/compat.h>

#include <vitamips/rpc.h>

/* Hard cap enforced by platform start; the PCBC container and the CDRAM
   payload window are both 1 MiB. */
/* Payload window: CDRAM 0x08600000..0x087e0000 (the 128 KiB above is the
   MIPS stack). Raised from 1 MiB for the gpSP image. */
#define VITAMIPS_PAYLOAD_LIMIT 0x1e0000u

typedef struct VitaMipsVitaPlatformConfig {
  const void *payload;
  size_t payload_size;
  const void *license;
  size_t license_size;
  const char *license_name;
} VitaMipsVitaPlatformConfig;

typedef struct VitaMipsVitaPlatform {
  SceCompatCdram cdram;
  volatile VitaMipsShared *shared;
  int compat_initialized;
  int compat_started;
  int last_compat_status;
  const char *last_stage;
  int exit_requested;
  /* Suspend-ack worker state (see vitamips_vita_platform_start_suspend_ack
     and _stop_suspend_ack below). -1 in a SceUID field means "no live
     kernel object"; these replace what used to be a process-global
     singleton so the platform fully owns and can join this thread. */
  SceUID suspend_thread;
  SceUID suspend_prepare_sema;
  SceUID suspend_prepared_sema;
  void (*suspend_quiesce)(void *context);
  void *suspend_quiesce_context;
  volatile int suspend_stop_requested;
  /* Set by the suspend-ack worker the moment a real suspend (status 2) is
     being acknowledged; cleared by poll_power once the resume commits. The
     host loop reads it to stop publishing clock/vblank/input, which stalls
     the MIPS producer within a frame so the GXM drain in the quiesce can
     take the mutex quickly -- see the bounded wait in
     vitamips_vita_gxm_drain_presents(). */
  volatile int suspending;
} VitaMipsVitaPlatform;

int vitamips_vita_platform_start(VitaMipsVitaPlatform *platform,
                                 const VitaMipsVitaPlatformConfig *config);
void vitamips_vita_platform_stop(VitaMipsVitaPlatform *platform);
void vitamips_vita_platform_finish(VitaMipsVitaPlatform *platform);
void vitamips_vita_platform_publish_clock(VitaMipsVitaPlatform *platform);
/* Mirror ScePspemu's main-thread half of the power protocol. Only an AppMgr
   lifecycle event (0x10000001/ON_RESUME) followed by Compat status 1 selects
   SuspendResume(1); status transitions alone are not lifecycle events. */
int vitamips_vita_platform_poll_power(VitaMipsVitaPlatform *platform);
/* True once poll_power latched an exit request. Only records it; the runner
   main loop decides when and how to unwind, since suspend/resume and
   termination share the same AppMgr queue but are distinct transitions. The
   runner also sets it directly on the SELECT+START controlled-exit combo. */
int vitamips_vita_platform_exit_requested(const VitaMipsVitaPlatform *platform);
/* Lock PS_BTN_2 (Adrenaline's bit) so Shell's PS/close gesture cannot suspend
   or kill the process, leaving SELECT+START as the controlled exit. The PS
   button itself is unreachable to a homebrew process without a resident
   kernel ctrl bridge (hardware-validated, research/pspemu_ps_button_menu.md).
   The lock does not survive a deep sleep: re-lock after every resume. */
int vitamips_vita_platform_lock_ps_button(void);
int vitamips_vita_platform_unlock_ps_button(void);
/* Mirror ScePspemuErrDlg's last step after sceCompatUninit(): tell AppMgr
   the process is done so it can navigate back to LiveArea. Call only once,
   after the ordered Compat teardown, and only on a genuine user exit
   request (PS double click or Shell close) - not on a debug/timeout exit. */
void vitamips_vita_platform_exit_to_liveboard(VitaMipsVitaPlatform *platform);
/* Register the SceCompat suspend semaphore pair and start the ack thread
   (ScePspemu's ScePspemuPrepareSuspend, reversed): the kernel raises
   `prepare` on a power event and blocks the transition until our `prepared`
   ack - without it the console hangs with the LED blinking. `quiesce` runs
   before the ack only when sceCompatGetStatus() reaches 2. Call after GXM/GE
   init so the boot wake cannot race them. */
int vitamips_vita_platform_start_suspend_ack(VitaMipsVitaPlatform *platform,
                                             void (*quiesce)(void *context),
                                             void *context);
/* Stop and fully tear down the suspend-ack worker: signal it to wake, join
   with a bounded timeout, then delete the thread and both Compat
   semaphores. A no-op if the worker was never started or was already
   stopped. Returns 0 on success; on a join timeout returns the negative
   sceKernelWaitThreadEnd status and retains the thread UID so a caller can
   retry cleanup instead of leaking/forgetting a still-live thread. Call
   this before sceCompatUninit(); it does not itself require Compat to be
   stopped, since the worker is woken through our own semaphore, not
   Compat's. */
int vitamips_vita_platform_stop_suspend_ack(VitaMipsVitaPlatform *platform);
void *vitamips_vita_map_token(VitaMipsVitaPlatform *platform, int token);
void *vitamips_vita_map_mips(VitaMipsVitaPlatform *platform,
                             uint32_t address, uint32_t size);
void *vitamips_vita_map_mips_uncached(VitaMipsVitaPlatform *platform,
                                      uint32_t address, uint32_t size);
void *vitamips_vita_map_offset(VitaMipsVitaPlatform *platform,
                               uint32_t offset, uint32_t size);
void vitamips_vita_cache_invalidate(void *address, uint32_t size);
void vitamips_vita_cache_writeback(void *address, uint32_t size);
const char *vitamips_vita_platform_last_stage(
    const VitaMipsVitaPlatform *platform);

#endif
