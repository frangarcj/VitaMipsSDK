#ifndef VITAMIPS_ARM_SERVICES_ME_H
#define VITAMIPS_ARM_SERVICES_ME_H

#include <stdint.h>

#include <vitamips/arm/service.h>

typedef struct VitaMipsArmMeOps {
  void (*boot)(void *context);
  int (*exec_short)(void *context, const uint32_t args[4]);
  int (*exec_long)(void *context, const uint32_t args[9]);
} VitaMipsArmMeOps;

typedef struct VitaMipsArmMeService {
  VitaMipsArmMeOps ops;
  void *backend_context;
} VitaMipsArmMeService;

int vitamips_arm_me_handle(void *context,
                           const VitaMipsKermitRequest *request,
                           uint64_t *response);

#endif
