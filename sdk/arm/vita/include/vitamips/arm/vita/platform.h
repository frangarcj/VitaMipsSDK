#ifndef VITAMIPS_ARM_VITA_PLATFORM_H
#define VITAMIPS_ARM_VITA_PLATFORM_H

#include <stddef.h>
#include <stdint.h>
#include <psp2/compat.h>

#include <vitamips/rpc.h>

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
  volatile int suspend_acked;
  int last_compat_status;
  const char *last_stage;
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
/* Drive the shared lifecycle state around the real Compat transition. The
   public monotonic is process-time and therefore freezes by itself. */
int vitamips_vita_platform_suspend(VitaMipsVitaPlatform *platform);
int vitamips_vita_platform_resume(VitaMipsVitaPlatform *platform);
/* Register the SceCompat suspend semaphore pair and start the ack thread
   (ScePspemu's ScePspemuPrepareSuspend, reversed): the kernel raises
   `prepare` on a power event and blocks the transition until our `prepared`
   ack - without it the console hangs with the LED blinking. `quiesce` runs
   before the ack only when sceCompatGetStatus() reaches 2. Call after GXM/GE
   init so the boot wake cannot race them. */
int vitamips_vita_platform_start_suspend_ack(VitaMipsVitaPlatform *platform,
                                             void (*quiesce)(void *context),
                                             void *context);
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
