#include <psp2/appmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/rtc.h>
#include <psp2/shellutil.h>

#include <stdio.h>
#include <string.h>

#include <vitamips/arm/services/clock.h>
#include <vitamips/arm/vita/platform.h>
#include <vitamips/ge.h>
#include <vitamips/rpc_contract.h>

#define VITAMIPS_PAYLOAD_OFFSET 0x600000u

extern int sceClibPrintf(const char *format, ...);

static int write_file(const char *path, const void *data, size_t size)
{
  SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
  int written;
  if (fd < 0)
    return fd;
  written = sceIoWrite(fd, data, size);
  sceIoClose(fd);
  return written;
}

/* The hole's layout is a firmware fact, not an API guarantee: a mismatch keeps
   the 8 MiB contract instead of letting a mapped pointer fault the ARM. */
static int guest_ram_block_mapped(void *address, uint32_t size)
{
  SceKernelMemBlockInfo info;
  memset(&info, 0, sizeof(info));
  info.size = sizeof(info);
  return sceKernelGetMemBlockInfoByAddr(address, &info) >= 0 &&
      info.mappedBase == address && info.mappedSize >= size;
}

static int guest_ram_view_mapped(void *base)
{
  uint32_t high = VITAMIPS_GUEST_HOLE_OFFSET + VITAMIPS_GUEST_HOLE_SIZE;
  return guest_ram_block_mapped(base, VITAMIPS_GUEST_HOLE_OFFSET) &&
      guest_ram_block_mapped((uint8_t *)base + high,
                             VITAMIPS_GUEST_RAM_SIZE - high);
}

int vitamips_vita_platform_start(VitaMipsVitaPlatform *platform,
                                 const VitaMipsVitaPlatformConfig *config)
{
  char path[160];
  int result;
  if (!platform || !config || !config->payload || !config->payload_size ||
      config->payload_size > VITAMIPS_PAYLOAD_LIMIT || !config->license ||
      !config->license_size || !config->license_name)
    return -1;
  memset(platform, 0, sizeof(*platform));
  platform->last_compat_status = -1;
  platform->suspend_thread = -1;
  platform->suspend_prepare_sema = -1;
  platform->suspend_prepared_sema = -1;
  platform->last_stage = "alloc-cdram";
  result = sceCompatAllocCdramWithHole(&platform->cdram);
  if (result < 0)
    return result;
  platform->guest_ram_mapped = guest_ram_view_mapped(platform->cdram.cached_cdram) &&
      guest_ram_view_mapped(platform->cdram.uncached_cdram);
  sceClibPrintf("[VitaMips] guest RAM visible to ARM: %s\n",
                platform->guest_ram_mapped ? "48 MiB" : "8 MiB");
  platform->last_stage = "compat-init";
  result = sceCompatInitEx(1);
  if (result < 0)
    return result;
  platform->compat_initialized = 1;
  /* CDRAM keeps the previous process's bytes, and the display scans out eDRAM
     from power-on: left alone, the first frames show them as a garbled image
     until the guest publishes its own framebuffer. */
  memset((uint8_t *)platform->cdram.uncached_cdram +
             (VITAMIPS_GE_EDRAM_PSP_ADDR - VITAMIPS_CDRAM_PSP_BASE),
         0, VITAMIPS_GE_EDRAM_SIZE);
  platform->last_stage = "payload-copy";
  memcpy((uint8_t *)platform->cdram.uncached_cdram + VITAMIPS_PAYLOAD_OFFSET,
         config->payload, config->payload_size);

  sceIoMkdir("ux0:pspemu", 0777);
  sceIoMkdir("ux0:pspemu/PSP", 0777);
  sceIoMkdir("ux0:pspemu/PSP/LICENSE", 0777);
  snprintf(path, sizeof(path), "ux0:pspemu/PSP/LICENSE/%s.rif",
           config->license_name);
  platform->last_stage = "license-write";
  result = write_file(path, config->license, config->license_size);
  if (result < 0)
    goto fail;
  platform->last_stage = "license-set";
  result = sceCompatSetRif(config->license_name);
  if (result < 0)
    goto fail;
  platform->last_stage = "compat-start";
  result = sceCompatStart();
  if (result < 0)
    goto fail;
  platform->compat_started = 1;
  platform->last_stage = "special-request";
  result = sceCompatWaitSpecialRequest(1);
  if (result < 0)
    goto fail;
  platform->shared = (volatile VitaMipsShared *)platform->cdram.uncached_cdram;
  vitamips_lifecycle_init(vitamips_lifecycle_from_shared(platform->shared));
  vitamips_vita_platform_publish_clock(platform);
  platform->last_stage = "running";
  return 0;

fail:
  vitamips_vita_platform_stop(platform);
  vitamips_vita_platform_finish(platform);
  return result;
}

void vitamips_vita_platform_stop(VitaMipsVitaPlatform *platform)
{
  if (platform && platform->compat_started) {
    sceCompatStop();
    platform->compat_started = 0;
  }
}

void vitamips_vita_platform_finish(VitaMipsVitaPlatform *platform)
{
  int stop_result;
  if (!platform)
    return;
  /* Defensive: the normal path stops the suspend-ack worker explicitly in
     host_unwind before this runs. Cover callers that reach finish directly
     (e.g. the fail: path in start above) without freeing Compat state below
     a live worker. A timeout deliberately retains all dependencies; callers
     may retry, while process exit remains the final recovery path. */
  if (platform->suspend_thread >= 0) {
    stop_result = vitamips_vita_platform_stop_suspend_ack(platform);
    if (stop_result < 0) {
      sceClibPrintf("[VitaMips] platform finish deferred: suspend worker "
                    "still live (%d)\n", stop_result);
      return;
    }
  }
  if (platform->compat_initialized) {
    sceCompatUninit();
    platform->compat_initialized = 0;
  }
  platform->shared = 0;
}

static uint64_t wall_calendar_us(void)
{
  SceDateTime date;
  time_t seconds;
  if (sceRtcGetCurrentClock(&date, 0) < 0 ||
      sceRtcGetTime_t(&date, &seconds) < 0)
    return 0;
  return (uint64_t)seconds * 1000000ull + date.microsecond;
}

void vitamips_vita_platform_publish_clock(VitaMipsVitaPlatform *platform)
{
  uint64_t realtime;
  if (!platform || !platform->shared)
    return;
  /* ScePspemu derives PSP timing from the process clock. It stops while the
     process is suspended, so the published monotonic cannot jump on resume
     and needs no lifecycle correction. */
  vitamips_arm_clock_publish_monotonic(
      platform->shared, (uint64_t)sceKernelGetProcessTimeWide());
  realtime = wall_calendar_us();
  if (realtime)
    vitamips_arm_clock_publish_realtime(platform->shared, realtime);
}

static int begin_suspend(VitaMipsVitaPlatform *platform)
{
  VitaMipsLifecycle *lifecycle;
  if (!platform || !platform->shared)
    return -1;
  lifecycle = vitamips_lifecycle_from_shared(platform->shared);
  /* Record the status-2 edge after the caller has quiesced producers. */
  if (vitamips_lifecycle_begin_suspend(lifecycle) < 0)
    return -1;
  return vitamips_lifecycle_confirm_suspended(lifecycle);
}

static int complete_resume(VitaMipsVitaPlatform *platform)
{
  VitaMipsLifecycle *lifecycle;
  if (!platform || !platform->shared)
    return -1;
  lifecycle = vitamips_lifecycle_from_shared(platform->shared);
  if (vitamips_lifecycle_begin_resume(lifecycle) < 0)
    return -1;
  /* Republish process-time before epoch is committed, so the first MIPS
     poll that observes the new epoch also sees a current clock snapshot. */
  vitamips_vita_platform_publish_clock(platform);
  return vitamips_lifecycle_complete_resume(lifecycle);
}

/* ScePspemu imports these two user functions from SceAppMgrUser. VitaSDK
   exports their stubs through SceAppMgr but does not declare the generic
   event queue in a public header. The payload at 0x81005c62 uses exactly this
   pair before checking events 0x10000001 and ON_RESUME (0x10000003). */
extern int sceAppMgrReceiveEventNum(int *event_count);
extern int sceAppMgrReceiveEvent(SceAppMgrSystemEvent *event);

#define VITAMIPS_APPMGR_EVENT_RESUME_PREPARE 0x10000001u
/* Shell close/destroy, reversed from ScePspemuMain's event loop at
   0x81005c62 (see research/pspemu_shutdown_flow.md). AppMgr queues this on
   the same generic event queue as the resume pair above; it is not a status
   edge and must not be turned into one. */
#define VITAMIPS_APPMGR_EVENT_EXIT_REQUEST 0x20000001u

/* Mirror ScePspemuPrepareSuspend (FUN_8100465c, reversed): the kernel raises
   `prepare` on a power event and then blocks the whole transition on our
   `prepared` ack before it freezes the process. The semaphore pair is now
   created/registered by vitamips_vita_platform_start_suspend_ack() below and
   owned by the platform, not by this worker; the worker only waits on and
   signals the UIDs it is handed through argp. */
static int vitamips_suspend_thread(SceSize args, void *argp)
{
  VitaMipsVitaPlatform *platform;
  SceUID prepare;
  SceUID prepared;
  (void)args;
  platform = *(VitaMipsVitaPlatform **)argp;
  prepare = platform->suspend_prepare_sema;
  prepared = platform->suspend_prepared_sema;
  for (;;) {
    int status;
    int ack_result;
    if (sceKernelWaitSema(prepare, 1, 0) != 0)
      break;
    /* Woken either by a real power event or by stop_suspend_ack's wakeup
       signal; check the stop flag before touching Compat/lifecycle state. */
    if (platform->suspend_stop_requested)
      break;
    status = sceCompatGetStatus();
    /* ScePspemu waits at 1 ms intervals, with a 10 s bound, for a transient
       status 1 to settle at 2. If it does not, it follows the non-suspend
       signal path without running quiesce. */
    for (ack_result = 0; status == 1 && ack_result < 10000; ack_result++) {
      sceKernelDelayThread(1000);
      status = sceCompatGetStatus();
    }
    if (status != 2) {
      ack_result = sceKernelSignalSema(prepared, 1);
      sceClibPrintf("[VitaMips] suspend prepare passthrough: status=%d "
                    "signal=%d\n", status, ack_result);
      continue;
    }
    /* The MIPS power worker closes the Kermit producer gate and drains
       published requests, matching kermit_power's PowerLock boundary.  Do
       not stop ARM clock/vblank publication here: a busy guest may need its
       next scheduling point to release an asynchronous request. */
    if (begin_suspend(platform) < 0)
      sceClibPrintf("[VitaMips] suspend lifecycle begin failed\n");
    if (platform->suspend_quiesce)
      platform->suspend_quiesce(platform->suspend_quiesce_context);
    ack_result = sceKernelSignalSema(prepared, 1);
    sceClibPrintf("[VitaMips] suspend ack: status=%d signal=%d\n",
                  status, ack_result);
  }
  return 0;
}

int vitamips_vita_platform_poll_power(VitaMipsVitaPlatform *platform)
{
  SceAppMgrSystemEvent event;
  int event_count;
  int event_result;
  int status;
  int compat_result;
  VitaMipsLifecycle *lifecycle;
  if (!platform || !platform->shared)
    return -1;

  status = sceCompatGetStatus();
  if (status != platform->last_compat_status) {
    sceClibPrintf("[VitaMips] compat status: %d -> %d\n",
                  platform->last_compat_status, status);
    platform->last_compat_status = status;
  }

  /* The runner stays at status 2 while running, so the AppMgr queue has to be
     read here or an exit request is never seen and destroy cannot stop it.
     ScePspemu reads it only outside status 2 because its status 2 path is
     separate (0x81005c3c -> 0x81005f3e). ON_RESUME can already be queued
     during status 2 and is the only event that authorizes SuspendResume(1),
     so it is latched for the later status 1 instead of being lost. */
  /* Do not turn a status edge into a synthetic resume event. Only events
     0x10000001 and 0x10000003 enter ScePspemu's GetStatus/SuspendResume path;
     status 1 is necessary but not sufficient by itself. */
  event_count = 0;
  event_result = sceAppMgrReceiveEventNum(&event_count);
  if (event_result < 0)
    event_count = 0;

  while (event_count-- > 0) {
    memset(&event, 0, sizeof(event));
    event_result = sceAppMgrReceiveEvent(&event);
    if (event_result < 0) {
      sceClibPrintf("[VitaMips] AppMgr receive failed: %d\n", event_result);
      return -1;
    }
    sceClibPrintf("[VitaMips] AppMgr event: 0x%08x status=%d\n",
                  (unsigned)event.systemEvent, sceCompatGetStatus());
    if (event.systemEvent == VITAMIPS_APPMGR_EVENT_RESUME_PREPARE ||
        event.systemEvent == SCE_APPMGR_SYSTEMEVENT_ON_RESUME)
      platform->resume_event_pending = 1;
    else if (event.systemEvent == VITAMIPS_APPMGR_EVENT_EXIT_REQUEST)
      platform->exit_requested = 1;
  }
  if (!platform->resume_event_pending || sceCompatGetStatus() != 1)
    return 0;
  platform->resume_event_pending = 0;

  /* This is the real ScePspemu ordering: AppMgr lifecycle event, then status
     1, then pass 1. The MIPS PCFF descriptor/cold callback services the
     internal shared-memory handshake performed by this call. */
  compat_result = sceCompatSuspendResume(1);
  sceClibPrintf("[VitaMips] compat resume: status=%d result=%d\n",
                sceCompatGetStatus(), compat_result);
  if (compat_result != 0) {
    /* ScePspemu treats every nonzero return as fatal instead of reissuing
       SuspendResume on every main-loop iteration. */
    return -1;
  }
  lifecycle = vitamips_lifecycle_from_shared(platform->shared);
  if (complete_resume(platform) < 0) {
    sceClibPrintf("[VitaMips] resume lifecycle commit failed: state=%u\n",
                  (unsigned)lifecycle->state);
    return -1;
  }
  sceClibPrintf("[VitaMips] resume: epoch=%u compat_result=%d\n",
                (unsigned)lifecycle->epoch, compat_result);
  return 1;
}

int vitamips_vita_platform_exit_requested(const VitaMipsVitaPlatform *platform)
{
  return platform ? platform->exit_requested : 0;
}

/* PS_BTN_2 (Adrenaline's bit) blocks Shell's PS/close gesture so it cannot
   suspend or kill the process; SELECT+START in the runner is the controlled
   exit instead. Hardware-validated that the PS button is unreachable to a
   homebrew process by any userland path (research/pspemu_ps_button_menu.md):
   locked, the press is stripped from SceCtrl; unlocked, it only arrives as
   the INTERCEPTED bit while Shell suspends us; the impose route never fires.
   A real PS close would need a resident kernel ctrl bridge, out of scope. */
#define VITAMIPS_PS_BUTTON_LOCK \
  ((SceShellUtilLockType)SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN_2)

int vitamips_vita_platform_lock_ps_button(void)
{
  static int events_initialized;
  if (!events_initialized) {
    int result = sceShellUtilInitEvents(0);
    if (result < 0)
      return result;
    events_initialized = 1;
  }
  return sceShellUtilLock(VITAMIPS_PS_BUTTON_LOCK);
}

int vitamips_vita_platform_unlock_ps_button(void)
{
  return sceShellUtilUnlock(VITAMIPS_PS_BUTTON_LOCK);
}

/* Reversed from ScePspemuErrDlg's teardown thread (FUN_810043a8 -> call at
   0x81004410, see research/pspemu_shutdown_flow.md). Not declared in the
   public VitaSDK appmgr.h, though vita-headers' db lists the NID
   (0x89D1DA55) under SceAppMgr. */
extern int sceAppMgrExitToLiveboardForGameApp(void);

void vitamips_vita_platform_exit_to_liveboard(VitaMipsVitaPlatform *platform)
{
  int result;
  if (!platform)
    return;
  result = sceAppMgrExitToLiveboardForGameApp();
  sceClibPrintf("[VitaMips] exit to liveboard: result=%d\n", result);
}

int vitamips_vita_platform_start_suspend_ack(VitaMipsVitaPlatform *platform,
                                             void (*quiesce)(void *context),
                                             void *context)
{
  SceUID prepare;
  SceUID prepared;
  SceUID thread;
  int result;
  if (!platform)
    return -1;
  platform->last_stage = "suspend-ack";
  prepare = sceKernelCreateSema("VitaMipsPrepareSuspend", 0, 0, 1, 0);
  if (prepare < 0)
    return prepare;
  prepared = sceKernelCreateSema("VitaMipsPreparedSuspend", 0, 0, 1, 0);
  if (prepared < 0) {
    sceKernelDeleteSema(prepare);
    return prepared;
  }
  result = sceCompatSetSuspendSema(prepare, prepared);
  if (result < 0) {
    sceKernelDeleteSema(prepared);
    sceKernelDeleteSema(prepare);
    return result;
  }
  platform->suspend_prepare_sema = prepare;
  platform->suspend_prepared_sema = prepared;
  platform->suspend_quiesce = quiesce;
  platform->suspend_quiesce_context = context;
  platform->suspend_stop_requested = 0;
  thread = sceKernelCreateThread("VitaMipsSuspendAck", vitamips_suspend_thread,
                                 0x5F, 0x1000, 0, 0, 0);
  if (thread < 0) {
    result = thread;
    goto fail;
  }
  result = sceKernelStartThread(thread, sizeof(platform), &platform);
  if (result < 0) {
    sceKernelDeleteThread(thread);
    goto fail;
  }
  platform->suspend_thread = thread;
  return 0;

fail:
  /* No documented sceCompat call unregisters or neutralizes a suspend sema
     pair (compat.h only exposes Set, never Clear/unregister), and
     re-registering with invalid IDs is unverified on hardware we cannot
     test against here. Deleting the semaphores we just created is still
     correct kernel-object hygiene; the residual risk is a real power event
     racing this failure path before vitamips_host_start's caller unwinds
     and exits the process, which is an existing hardware-only risk this
     change cannot close without a documented unregister API. */
  sceKernelDeleteSema(prepared);
  sceKernelDeleteSema(prepare);
  platform->suspend_prepare_sema = -1;
  platform->suspend_prepared_sema = -1;
  return result;
}

int vitamips_vita_platform_stop_suspend_ack(VitaMipsVitaPlatform *platform)
{
  SceUInt timeout;
  int wait_result;
  if (!platform || platform->suspend_thread < 0)
    return 0;
  platform->suspend_stop_requested = 1;
  /* Wake the worker if it is parked on prepare; a genuine power event that
     signals concurrently is harmless; the worker checks the stop flag
     immediately after waking, before touching Compat/lifecycle state. */
  sceKernelSignalSema(platform->suspend_prepare_sema, 1);
  timeout = 2000000; /* 2s bound, matching the transport route-ready cap. */
  wait_result = sceKernelWaitThreadEnd(platform->suspend_thread, 0, &timeout);
  if (wait_result < 0)
    /* Still live: keep the UID (and the stop flag set) so a retry can
       attempt the join again instead of silently forgetting a live
       thread with a pointer to a host/GXM object that may be destroyed
       next. */
    return wait_result;
  sceKernelDeleteThread(platform->suspend_thread);
  platform->suspend_thread = -1;
  /* See the matching comment in start_suspend_ack's fail: path: there is no
     documented way to unregister/neutralize the Compat suspend sema pair,
     so we do not attempt to re-register it here. Deleting the semaphores is
     safe on the normal teardown path because the caller (host_unwind) stops
     this worker before or alongside sceCompatStop(); once Compat is being
     torn down no further prepare edge is expected. */
  sceKernelDeleteSema(platform->suspend_prepared_sema);
  sceKernelDeleteSema(platform->suspend_prepare_sema);
  platform->suspend_prepared_sema = -1;
  platform->suspend_prepare_sema = -1;
  platform->suspend_quiesce = 0;
  platform->suspend_quiesce_context = 0;
  platform->suspend_stop_requested = 0;
  return 0;
}

void *vitamips_vita_map_token(VitaMipsVitaPlatform *platform, int token)
{
  uint32_t offset;
  if (!platform || !vitamips_request_token_offset(token, &offset))
    return 0;
  return (uint8_t *)platform->cdram.cached_cdram + offset;
}

static int guest_offset(const VitaMipsVitaPlatform *platform, uint32_t address,
                        uint32_t size, uint32_t *offset)
{
  return platform->guest_ram_mapped ?
      vitamips_guest_ram_offset(address, size, offset) :
      vitamips_mips_cdram_offset(address, size, offset);
}

void *vitamips_vita_map_mips(VitaMipsVitaPlatform *platform,
                             uint32_t address, uint32_t size)
{
  uint32_t offset;
  if (!platform || !guest_offset(platform, address, size, &offset))
    return 0;
  return (uint8_t *)platform->cdram.cached_cdram + offset;
}

void *vitamips_vita_map_mips_uncached(VitaMipsVitaPlatform *platform,
                                      uint32_t address, uint32_t size)
{
  uint32_t offset;
  if (!platform || !guest_offset(platform, address, size, &offset))
    return 0;
  return (uint8_t *)platform->cdram.uncached_cdram + offset;
}

void *vitamips_vita_map_offset(VitaMipsVitaPlatform *platform,
                               uint32_t offset, uint32_t size)
{
  if (!platform || !vitamips_cdram_range_valid(offset, size))
    return 0;
  return (uint8_t *)platform->cdram.cached_cdram + offset;
}

void vitamips_vita_cache_invalidate(void *address, uint32_t size)
{
  sceCompatCache(SCE_COMPAT_CACHE_INVALIDATE, address, size);
}

void vitamips_vita_cache_writeback(void *address, uint32_t size)
{
  sceCompatCache(SCE_COMPAT_CACHE_WRITEBACK, address, size);
}

const char *vitamips_vita_platform_last_stage(
    const VitaMipsVitaPlatform *platform)
{
  return platform && platform->last_stage ? platform->last_stage : "invalid";
}
