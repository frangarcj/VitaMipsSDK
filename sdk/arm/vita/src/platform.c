#include <psp2/appmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/rtc.h>

#include <stdio.h>
#include <string.h>

#include <vitamips/arm/services/clock.h>
#include <vitamips/arm/vita/platform.h>
#include <vitamips/rpc_contract.h>

#define VITAMIPS_PAYLOAD_OFFSET 0x600000u
#define VITAMIPS_PAYLOAD_LIMIT 0x100000u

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
  platform->last_stage = "alloc-cdram";
  result = sceCompatAllocCdramWithHole(&platform->cdram);
  if (result < 0)
    return result;
  platform->last_stage = "compat-init";
  result = sceCompatInitEx(1);
  if (result < 0)
    return result;
  platform->compat_initialized = 1;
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
  if (platform && platform->compat_initialized) {
    sceCompatUninit();
    platform->compat_initialized = 0;
  }
  if (platform)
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

int vitamips_vita_platform_suspend(VitaMipsVitaPlatform *platform)
{
  if (!platform || !platform->shared)
    return -1;
  /* Record the status-2 edge after the caller has quiesced producers. */
  if (vitamips_lifecycle_begin_suspend(
          vitamips_lifecycle_from_shared(platform->shared),
          (uint64_t)sceKernelGetProcessTimeWide()) < 0)
    return -1;
  return vitamips_lifecycle_confirm_suspended(
      vitamips_lifecycle_from_shared(platform->shared));
}

int vitamips_vita_platform_resume(VitaMipsVitaPlatform *platform)
{
  if (!platform || !platform->shared)
    return -1;
  if (vitamips_lifecycle_begin_resume(
          vitamips_lifecycle_from_shared(platform->shared),
          (uint64_t)sceKernelGetProcessTimeWide()) < 0)
    return -1;
  /* Republish process-time before epoch is committed, so the first MIPS
     poll that observes the new epoch also sees a current clock snapshot. */
  vitamips_vita_platform_publish_clock(platform);
  return vitamips_lifecycle_complete_resume(
      vitamips_lifecycle_from_shared(platform->shared));
}

static struct {
  VitaMipsVitaPlatform *platform;
  void (*quiesce)(void *context);
  void *context;
} g_suspend_ack;

extern int sceClibPrintf(const char *format, ...);

/* ScePspemu imports these two user functions from SceAppMgrUser. VitaSDK
   exports their stubs through SceAppMgr but does not declare the generic
   event queue in a public header. The payload at 0x81005c62 uses exactly this
   pair before checking events 0x10000001 and ON_RESUME (0x10000003). */
extern int sceAppMgrReceiveEventNum(int *event_count);
extern int sceAppMgrReceiveEvent(SceAppMgrSystemEvent *event);

/* Mirror ScePspemuPrepareSuspend (FUN_8100465c, reversed): register the sema
   pair so the kernel raises `prepare` on a power event and then blocks the
   whole transition on our `prepared` ack before it freezes the process. */
static int vitamips_suspend_thread(SceSize args, void *argp)
{
  SceUID prepare;
  SceUID prepared;
  (void)args;
  (void)argp;
  prepare = sceKernelCreateSema("VitaMipsPrepareSuspend", 0, 0, 1, 0);
  prepared = sceKernelCreateSema("VitaMipsPreparedSuspend", 0, 0, 1, 0);
  if (prepare < 0 || prepared < 0)
    return -1;
  sceCompatSetSuspendSema(prepare, prepared);
  for (;;) {
    int status;
    int ack_result;
    if (sceKernelWaitSema(prepare, 1, 0) != 0)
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
    if (g_suspend_ack.quiesce)
      g_suspend_ack.quiesce(g_suspend_ack.context);
    if (g_suspend_ack.platform &&
        vitamips_vita_platform_suspend(g_suspend_ack.platform) < 0) {
      sceClibPrintf("[VitaMips] suspend lifecycle begin failed\n");
      continue;
    }
    /* Set this before releasing the kernel: the process may be frozen as
       soon as SignalSema succeeds, leaving no instruction window after it. */
    if (g_suspend_ack.platform)
      g_suspend_ack.platform->suspend_acked = 1;
    ack_result = sceKernelSignalSema(prepared, 1);
    if (ack_result < 0 && g_suspend_ack.platform)
      g_suspend_ack.platform->suspend_acked = 0;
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
  int saw_resume_event;
  VitaMipsLifecycle *lifecycle;
  if (!platform || !platform->shared)
    return -1;

  status = sceCompatGetStatus();
  if (status != platform->last_compat_status) {
    sceClibPrintf("[VitaMips] compat status: %d -> %d acked=%d\n",
                  platform->last_compat_status, status,
                  platform->suspend_acked);
    platform->last_compat_status = status;
  }

  /* ScePspemu checks GetStatus before touching the generic AppMgr queue.
     Status 2 branches from 0x81005c3c to its separate special-request path
     at 0x81005f3e; ReceiveEventNum at 0x81005c62 is unreachable on that
     iteration.  ON_RESUME can already be queued while status is still 2.
     Consuming it here loses the only event, then leaves a later status 1
     with nothing that can authorize SuspendResume(1), breaking cycle two. */
  if (status == 2)
    return 0;

  /* Do not turn a status edge into a synthetic resume event. Only events
     0x10000001 and 0x10000003 enter ScePspemu's GetStatus/SuspendResume path;
     status 1 is necessary but not sufficient by itself. */
  event_count = 0;
  event_result = sceAppMgrReceiveEventNum(&event_count);
  if (event_result < 0 || event_count <= 0)
    return 0;

  saw_resume_event = 0;
  while (event_count-- > 0) {
    memset(&event, 0, sizeof(event));
    event_result = sceAppMgrReceiveEvent(&event);
    if (event_result < 0) {
      sceClibPrintf("[VitaMips] AppMgr receive failed: %d\n", event_result);
      return -1;
    }
    sceClibPrintf("[VitaMips] AppMgr event: 0x%08x status=%d acked=%d\n",
                  (unsigned)event.systemEvent, sceCompatGetStatus(),
                  platform->suspend_acked);
    if (event.systemEvent == 0x10000001 ||
        event.systemEvent == SCE_APPMGR_SYSTEMEVENT_ON_RESUME)
      saw_resume_event = 1;
  }
  if (!saw_resume_event || sceCompatGetStatus() != 1)
    return 0;

  /* This is the real ScePspemu ordering: AppMgr lifecycle event, then status
     1, then pass 1. The MIPS PCFF descriptor/cold callback services the
     internal shared-memory handshake performed by this call. */
  compat_result = sceCompatSuspendResume(1);
  sceClibPrintf("[VitaMips] compat resume: status=%d result=%d acked=%d\n",
                sceCompatGetStatus(), compat_result, platform->suspend_acked);
  if (compat_result != 0) {
    /* ScePspemu treats every nonzero return as fatal instead of reissuing
       SuspendResume on every main-loop iteration. */
    platform->suspend_acked = 0;
    return -1;
  }
  platform->suspend_acked = 0;
  lifecycle = vitamips_lifecycle_from_shared(platform->shared);
  if (vitamips_vita_platform_resume(platform) < 0) {
    sceClibPrintf("[VitaMips] resume lifecycle commit failed: state=%u\n",
                  (unsigned)lifecycle->state);
    return -1;
  }
  sceClibPrintf("[VitaMips] resume: epoch=%u compat_result=%d\n",
                (unsigned)lifecycle->epoch, compat_result);
  return 1;
}

int vitamips_vita_platform_start_suspend_ack(VitaMipsVitaPlatform *platform,
                                             void (*quiesce)(void *context),
                                             void *context)
{
  SceUID thread;
  int result;
  g_suspend_ack.platform = platform;
  g_suspend_ack.quiesce = quiesce;
  g_suspend_ack.context = context;
  thread = sceKernelCreateThread("VitaMipsSuspendAck",
                                 vitamips_suspend_thread, 0x5F, 0x1000,
                                 0, 0, 0);
  if (thread < 0)
    return thread;
  result = sceKernelStartThread(thread, 0, 0);
  if (result < 0)
    sceKernelDeleteThread(thread);
  return result;
}

void *vitamips_vita_map_token(VitaMipsVitaPlatform *platform, int token)
{
  uint32_t offset;
  if (!platform || !vitamips_request_token_offset(token, &offset))
    return 0;
  return (uint8_t *)platform->cdram.cached_cdram + offset;
}

void *vitamips_vita_map_mips(VitaMipsVitaPlatform *platform,
                             uint32_t address, uint32_t size)
{
  uint32_t offset;
  if (!platform || !vitamips_mips_cdram_offset(address, size, &offset))
    return 0;
  return (uint8_t *)platform->cdram.cached_cdram + offset;
}

void *vitamips_vita_map_mips_uncached(VitaMipsVitaPlatform *platform,
                                      uint32_t address, uint32_t size)
{
  uint32_t offset;
  if (!platform || !vitamips_mips_cdram_offset(address, size, &offset))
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
