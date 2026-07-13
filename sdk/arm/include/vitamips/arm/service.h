#ifndef VITAMIPS_ARM_SERVICE_H
#define VITAMIPS_ARM_SERVICE_H

#include <stdint.h>
#include <vitamips/rpc.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VITAMIPS_ARM_MAX_SERVICES 32u

typedef int (*VitaMipsArmServiceHandler)(
    void *context, const VitaMipsKermitRequest *request, uint64_t *response);

typedef struct VitaMipsArmService {
  const char *name;
  uint32_t mode;
  uint32_t channel;
  uint32_t command;
  VitaMipsArmServiceHandler handle;
  void *context;
} VitaMipsArmService;

typedef struct VitaMipsArmServiceRegistry {
  const VitaMipsArmService *entries[VITAMIPS_ARM_MAX_SERVICES];
  uint32_t count;
} VitaMipsArmServiceRegistry;

void vitamips_arm_service_registry_init(VitaMipsArmServiceRegistry *registry);
int vitamips_arm_service_register(VitaMipsArmServiceRegistry *registry,
                                  const VitaMipsArmService *service);
const VitaMipsArmService *vitamips_arm_service_find(
    const VitaMipsArmServiceRegistry *registry, uint32_t mode,
    uint32_t channel, uint32_t command);

#ifdef __cplusplus
}
#endif

#endif
