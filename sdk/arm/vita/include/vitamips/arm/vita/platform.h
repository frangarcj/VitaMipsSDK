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
  const char *last_stage;
} VitaMipsVitaPlatform;

int vitamips_vita_platform_start(VitaMipsVitaPlatform *platform,
                                 const VitaMipsVitaPlatformConfig *config);
void vitamips_vita_platform_stop(VitaMipsVitaPlatform *platform);
void vitamips_vita_platform_finish(VitaMipsVitaPlatform *platform);
void vitamips_vita_platform_publish_clock(VitaMipsVitaPlatform *platform);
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
