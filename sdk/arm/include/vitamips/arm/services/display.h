#ifndef VITAMIPS_ARM_SERVICES_DISPLAY_H
#define VITAMIPS_ARM_SERVICES_DISPLAY_H

#include <stddef.h>
#include <stdint.h>

#include <vitamips/arm/service.h>

typedef void *(*VitaMipsArmMapCdram)(void *context, uint32_t value,
                                    uint32_t size);
typedef void (*VitaMipsArmCacheInvalidate)(void *context, void *address,
                                          uint32_t size);
typedef int (*VitaMipsArmDrawList)(void *context, const int32_t *coords,
                                  uint32_t vertex_count, uint32_t color);

typedef struct VitaMipsArmDisplayService {
  volatile VitaMipsShared *shared;
  VitaMipsArmMapCdram map_mips_address;
  VitaMipsArmMapCdram map_offset;
  VitaMipsArmCacheInvalidate invalidate;
  VitaMipsArmDrawList draw;
  void *backend_context;
} VitaMipsArmDisplayService;

int vitamips_arm_display_handle_me(
    void *context, const VitaMipsKermitRequest *request, uint64_t *response);
int vitamips_arm_display_handle_extra(
    void *context, const VitaMipsKermitRequest *request, uint64_t *response);

#endif
