#include <vitamips/arm/services/control.h>
#include <vitamips/rpc_contract.h>

#include <string.h>

void vitamips_arm_service_table_init(VitaMipsArmServiceTable *table)
{
  if (!table)
    return;
  memset(table, 0, sizeof(*table));
  /* The control plane itself is never assignable. */
  table->mode_reserved[VITAMIPS_CONTROL_MODE] = 1;
  /* Nor is mode 0: SceCompat creates its request semaphore with a count of 1
     and those of the other modes with 0. On the first start after a boot the
     waiter takes a request that is not there, and the read index stays one
     ahead of what the MIPS side sends. */
  table->mode_reserved[0] = 1;
}

static int table_validate(const VitaMipsArmServiceTable *table,
                          const VitaMipsServiceDescriptor *descriptor)
{
  if (!table || !descriptor ||
      !vitamips_service_id_valid(descriptor->service_id) ||
      descriptor->transport > VITAMIPS_TRANSPORT_SNAPSHOT)
    return -1;
  if (vitamips_arm_service_table_find(table, descriptor->service_id))
    return -2; /* IDs are unique by construction */
  if (table->count >= VITAMIPS_ARM_MAX_DESCRIPTORS)
    return -3;
  return 0;
}

int vitamips_arm_service_table_add_static(
    VitaMipsArmServiceTable *table,
    const VitaMipsServiceDescriptor *descriptor)
{
  int result = table_validate(table, descriptor);
  if (result < 0)
    return result;
  if (descriptor->mode >= VITAMIPS_NUM_MODES ||
      descriptor->channel >= VITAMIPS_NUM_CHANNELS)
    return -1;
  table->entries[table->count] = *descriptor;
  table->entries[table->count].dynamic = 0;
  table->count++;
  /* Legacy modes are frozen: dynamic assignment must not reuse them. */
  table->mode_reserved[descriptor->mode] = 1;
  table->mode_users[descriptor->mode]++;
  return 0;
}

int vitamips_arm_service_table_add_dynamic(
    VitaMipsArmServiceTable *table, VitaMipsServiceDescriptor *descriptor)
{
  uint32_t mode;
  uint32_t best = VITAMIPS_NUM_MODES;
  int result = table_validate(table, descriptor);
  if (result < 0)
    return result;
  /* Deterministic policy: the lowest free unreserved mode; when none is
     free, share the unreserved mode with the fewest services. */
  for (mode = 0; mode < VITAMIPS_NUM_MODES; mode++) {
    if (table->mode_reserved[mode])
      continue;
    if (table->mode_users[mode] == 0u) {
      best = mode;
      break;
    }
    if (best == VITAMIPS_NUM_MODES ||
        table->mode_users[mode] < table->mode_users[best])
      best = mode;
  }
  if (best == VITAMIPS_NUM_MODES)
    return -4;
  descriptor->mode = (uint8_t)best;
  descriptor->channel = (uint8_t)vitamips_channel_for_mode(best);
  descriptor->dynamic = 1;
  table->entries[table->count] = *descriptor;
  table->count++;
  table->mode_users[best]++;
  return 0;
}

const VitaMipsServiceDescriptor *vitamips_arm_service_table_find(
    const VitaMipsArmServiceTable *table, uint32_t service_id)
{
  uint32_t index;
  if (!table)
    return 0;
  for (index = 0; index < table->count; index++)
    if (table->entries[index].service_id == service_id)
      return &table->entries[index];
  return 0;
}

int vitamips_arm_control_handle(void *context,
                                const VitaMipsKermitRequest *request,
                                uint64_t *response)
{
  VitaMipsArmControlService *service = context;
  const VitaMipsServiceDescriptor *descriptor;
  uint32_t service_id;
  uint32_t requested_abi;
  uint32_t required_capabilities;
  uint32_t descriptor_offset;
  uint32_t status;

  if (!service || !request || !response)
    return -1;
  *response = vitamips_negotiate_pack(VITAMIPS_NEGOTIATE_BAD_REQUEST, 0);
  if (request->command != VITAMIPS_RPC_NEGOTIATE)
    return 0;
  service_id = (uint32_t)request->args[0];
  requested_abi = (uint32_t)request->args[1];
  required_capabilities = (uint32_t)request->args[2];
  descriptor_offset = (uint32_t)request->args[3];

  descriptor = vitamips_arm_service_table_find(service->table, service_id);
  if (!descriptor)
    status = VITAMIPS_NEGOTIATE_UNKNOWN_SERVICE;
  else if (!vitamips_abi_compatible(descriptor->abi_version, requested_abi))
    status = VITAMIPS_NEGOTIATE_ABI_MISMATCH;
  else if ((descriptor->capabilities & required_capabilities) !=
           required_capabilities)
    status = VITAMIPS_NEGOTIATE_MISSING_CAPABILITIES;
  else
    status = VITAMIPS_NEGOTIATE_OK;

  if (status == VITAMIPS_NEGOTIATE_OK && descriptor_offset != 0u &&
      service->map_offset &&
      (descriptor_offset & 3u) == 0u &&
      vitamips_cdram_range_valid(descriptor_offset,
                                 (uint32_t)sizeof(*descriptor))) {
    VitaMipsServiceDescriptor *block = service->map_offset(
        service->backend_context, descriptor_offset,
        (uint32_t)sizeof(*descriptor));
    if (block) {
      *block = *descriptor;
      if (service->writeback)
        service->writeback(service->backend_context, block,
                           (uint32_t)sizeof(*descriptor));
    }
  }
  if (status == VITAMIPS_NEGOTIATE_OK)
    service->negotiations++;
  else
    service->failures++;
  *response = vitamips_negotiate_pack(
      status, status == VITAMIPS_NEGOTIATE_OK ? descriptor : 0);
  return 0;
}
