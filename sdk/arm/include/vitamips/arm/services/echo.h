#ifndef VITAMIPS_ARM_SERVICES_ECHO_H
#define VITAMIPS_ARM_SERVICES_ECHO_H

#include <stdint.h>

#include <vitamips/arm/service.h>
#include <vitamips/echo.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct VitaMipsArmEchoService {
  uint32_t calls;
} VitaMipsArmEchoService;

int vitamips_arm_echo_handle(void *context,
                             const VitaMipsKermitRequest *request,
                             uint64_t *response);

#ifdef __cplusplus
}
#endif

#endif
