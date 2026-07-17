#ifndef VITAMIPS_ARM_SERVICES_CONTROL_H
#define VITAMIPS_ARM_SERVICES_CONTROL_H

#include <stdint.h>

#include <vitamips/arm/service.h>
#include <vitamips/service_registry.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VITAMIPS_ARM_MAX_DESCRIPTORS 32u

/* Provider-side registry of service descriptors. Legacy services keep
   their frozen mode/channel through add_static, which also reserves the
   mode; new services get modes assigned deterministically at registration
   time through add_dynamic, before the transport routes are started. */
typedef struct VitaMipsArmServiceTable {
  VitaMipsServiceDescriptor entries[VITAMIPS_ARM_MAX_DESCRIPTORS];
  uint32_t count;
  uint8_t mode_reserved[VITAMIPS_NUM_MODES];
  uint8_t mode_users[VITAMIPS_NUM_MODES];
} VitaMipsArmServiceTable;

void vitamips_arm_service_table_init(VitaMipsArmServiceTable *table);
int vitamips_arm_service_table_add_static(
    VitaMipsArmServiceTable *table,
    const VitaMipsServiceDescriptor *descriptor);
/* Fills descriptor->mode/channel/dynamic and stores the entry. */
int vitamips_arm_service_table_add_dynamic(
    VitaMipsArmServiceTable *table, VitaMipsServiceDescriptor *descriptor);
const VitaMipsServiceDescriptor *vitamips_arm_service_table_find(
    const VitaMipsArmServiceTable *table, uint32_t service_id);

typedef void *(*VitaMipsArmControlMapOffset)(void *context, uint32_t offset,
                                             uint32_t size);
typedef void (*VitaMipsArmControlWriteback)(void *context, void *address,
                                            uint32_t size);

typedef struct VitaMipsArmControlService {
  const VitaMipsArmServiceTable *table;
  VitaMipsArmControlMapOffset map_offset;
  VitaMipsArmControlWriteback writeback;
  void *backend_context;
  uint32_t negotiations;
  uint32_t failures;
} VitaMipsArmControlService;

int vitamips_arm_control_handle(void *context,
                                const VitaMipsKermitRequest *request,
                                uint64_t *response);

#ifdef __cplusplus
}
#endif

#endif
