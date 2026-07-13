#include <vitamips/arm/service.h>

void vitamips_arm_service_registry_init(VitaMipsArmServiceRegistry *registry)
{
  uint32_t i;
  if (!registry)
    return;
  registry->count = 0;
  for (i = 0; i < VITAMIPS_ARM_MAX_SERVICES; i++)
    registry->entries[i] = 0;
}

int vitamips_arm_service_register(VitaMipsArmServiceRegistry *registry,
                                  const VitaMipsArmService *service)
{
  if (!registry || !service || !service->name || !service->handle ||
      service->mode >= VITAMIPS_NUM_MODES ||
      service->channel >= VITAMIPS_NUM_CHANNELS || service->command == 0)
    return -1;
  if (vitamips_arm_service_find(registry, service->mode, service->channel,
                                service->command))
    return -2;
  if (registry->count >= VITAMIPS_ARM_MAX_SERVICES)
    return -3;
  registry->entries[registry->count++] = service;
  return 0;
}

const VitaMipsArmService *vitamips_arm_service_find(
    const VitaMipsArmServiceRegistry *registry, uint32_t mode,
    uint32_t channel, uint32_t command)
{
  uint32_t i;
  if (!registry)
    return 0;
  for (i = 0; i < registry->count; i++) {
    const VitaMipsArmService *service = registry->entries[i];
    if (service && service->mode == mode && service->channel == channel &&
        service->command == command)
      return service;
  }
  return 0;
}
