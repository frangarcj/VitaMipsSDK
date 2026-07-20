#include <vitamips/arm/service_ops.h>

int vitamips_arm_service_ops_expand(VitaMipsServiceOps *ops,
                                    VitaMipsArmServiceTable *table,
                                    VitaMipsArmService *pool,
                                    uint32_t pool_capacity)
{
  uint32_t mode;
  uint32_t channel;
  uint32_t index;
  if (!ops || !ops->handle || !ops->commands || !ops->command_count || !pool)
    return -1;
  if (ops->command_count > pool_capacity)
    return -2;
  if (ops->descriptor && table) {
    int result = ops->dynamic
        ? vitamips_arm_service_table_add_dynamic(table, ops->descriptor)
        : vitamips_arm_service_table_add_static(table, ops->descriptor);
    if (result < 0)
      return result;
  }
  if (ops->descriptor) {
    mode = ops->descriptor->mode;
    channel = ops->descriptor->channel;
  } else {
    mode = ops->mode;
    channel = ops->channel;
  }
  for (index = 0; index < ops->command_count; index++) {
    pool[index].name = ops->name;
    pool[index].mode = mode;
    pool[index].channel = channel;
    pool[index].command = ops->commands[index];
    pool[index].handle = ops->handle;
    pool[index].context = ops->context;
  }
  return (int)ops->command_count;
}
