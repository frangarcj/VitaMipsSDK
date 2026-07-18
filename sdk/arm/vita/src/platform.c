#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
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

void vitamips_vita_platform_publish_clock(VitaMipsVitaPlatform *platform)
{
  SceDateTime date;
  time_t seconds;
  uint64_t raw;
  if (!platform || !platform->shared)
    return;
  /* Monotonic time hides the suspended interval so MIPS timers do not fire
     in a burst on resume; realtime tracks the raw wall clock. */
  raw = (uint64_t)sceKernelGetSystemTimeWide();
  vitamips_arm_clock_publish_monotonic(
      platform->shared,
      vitamips_lifecycle_monotonic(
          vitamips_lifecycle_from_shared(platform->shared), raw));
  if (sceRtcGetCurrentClock(&date, 0) >= 0 &&
      sceRtcGetTime_t(&date, &seconds) >= 0) {
    uint64_t realtime = (uint64_t)seconds * 1000000ull + date.microsecond;
    vitamips_arm_clock_publish_realtime(platform->shared, realtime);
  }
}

int vitamips_vita_platform_suspend(VitaMipsVitaPlatform *platform)
{
  if (!platform || !platform->shared)
    return -1;
  /* Record the suspend instant and freeze monotonic time. The caller
     quiesces the transport before the kernel actually freezes us. */
  if (vitamips_lifecycle_begin_suspend(
          vitamips_lifecycle_from_shared(platform->shared),
          (uint64_t)sceKernelGetSystemTimeWide()) < 0)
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
          (uint64_t)sceKernelGetSystemTimeWide()) < 0)
    return -1;
  /* Republish the corrected monotonic base before completing so the first
     post-resume MIPS read is already continuous. */
  vitamips_vita_platform_publish_clock(platform);
  return vitamips_lifecycle_complete_resume(
      vitamips_lifecycle_from_shared(platform->shared));
}

static struct {
  void (*quiesce)(void *context);
  void *context;
} g_suspend_ack;

extern int sceClibPrintf(const char *format, ...);

/* Mirror ScePspemuPrepareSuspend (FUN_8100465c, reversed): register the sema
   pair so the kernel raises `prepare` on a power event and then blocks the
   whole transition on our `prepared` ack before it freezes the process. The
   thread's only job is that ack (plus the display quiesce on a real
   suspend); the clock correction stays in the main loop's gap detector, so
   a spurious wake can never freeze the monotonic clock. */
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
    if (sceKernelWaitSema(prepare, 1, 0) != 0)
      break;
    status = sceCompatGetStatus();
    if (status == 2 && g_suspend_ack.quiesce)
      g_suspend_ack.quiesce(g_suspend_ack.context);
    sceClibPrintf("[VitaMips] suspend ack: status=%d\n", status);
    sceKernelSignalSema(prepared, 1);
  }
  return 0;
}

int vitamips_vita_platform_start_suspend_ack(void (*quiesce)(void *context),
                                             void *context)
{
  SceUID thread;
  int result;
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

int vitamips_vita_platform_note_gap(VitaMipsVitaPlatform *platform,
                                    uint64_t previous_raw,
                                    uint64_t current_raw, uint64_t threshold)
{
  VitaMipsLifecycle *lifecycle;
  if (!platform || !platform->shared)
    return 0;
  /* The main loop iterates far faster than the threshold, so a jump this
     large means the kernel froze the whole process: a suspend that has
     already ended. Credit the interval as one atomic suspend/resume so the
     monotonic clock never exposes it. This needs no reversing and cannot
     miss a resume the way a semaphore handshake could. */
  if (current_raw <= previous_raw ||
      current_raw - previous_raw < threshold)
    return 0;
  lifecycle = vitamips_lifecycle_from_shared(platform->shared);
  if (vitamips_lifecycle_begin_suspend(lifecycle, previous_raw) < 0)
    return 0;
  vitamips_lifecycle_confirm_suspended(lifecycle);
  vitamips_lifecycle_begin_resume(lifecycle, current_raw);
  vitamips_vita_platform_publish_clock(platform);
  vitamips_lifecycle_complete_resume(lifecycle);
  return 1;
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
