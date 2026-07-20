#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/arm/service_ops.h>
#include <vitamips/echo.h>

static int count_calls;

static int counting_handler(void *context, const VitaMipsKermitRequest *request,
                            uint64_t *response)
{
  (void)context;
  (void)request;
  *response = 0;
  count_calls++;
  return 0;
}

static void test_legacy_route_expansion(void)
{
  static const uint32_t commands[3] = {0x10u, 0x11u, 0x12u};
  VitaMipsArmService pool[4];
  int marker;
  VitaMipsServiceOps ops;
  int result;

  memset(&ops, 0, sizeof(ops));
  ops.name = "legacy.route";
  ops.mode = 15u;
  ops.channel = 0u;
  ops.commands = commands;
  ops.command_count = 3u;
  ops.handle = counting_handler;
  ops.context = &marker;

  result = vitamips_arm_service_ops_expand(&ops, 0, pool, 4u);
  assert(result == 3);
  assert(pool[0].mode == 15u && pool[0].channel == 0u);
  assert(pool[0].command == 0x10u && pool[2].command == 0x12u);
  assert(pool[1].handle == counting_handler && pool[1].context == &marker);
  assert(pool[0].name && strcmp(pool[0].name, "legacy.route") == 0);
}

static void test_dynamic_descriptor_assignment(void)
{
  static const uint32_t commands[2] = {
    VITAMIPS_ECHO_COMMAND_BASE, VITAMIPS_ECHO_COMMAND_BASE + 1u
  };
  VitaMipsArmServiceTable table;
  VitaMipsArmService pool[2];
  VitaMipsServiceDescriptor descriptor;
  VitaMipsServiceOps ops;
  const VitaMipsServiceDescriptor *stored;
  int result;

  vitamips_arm_service_table_init(&table);
  memset(&descriptor, 0, sizeof(descriptor));
  descriptor.service_id = VITAMIPS_SERVICE_APP_BASE;
  descriptor.abi_version = VITAMIPS_ABI_VERSION(1, 0);
  descriptor.command_base = VITAMIPS_ECHO_COMMAND_BASE;
  descriptor.transport = VITAMIPS_TRANSPORT_RPC;

  memset(&ops, 0, sizeof(ops));
  ops.name = "app.counter";
  ops.descriptor = &descriptor;
  ops.dynamic = 1;
  ops.commands = commands;
  ops.command_count = 2u;
  ops.handle = counting_handler;

  result = vitamips_arm_service_ops_expand(&ops, &table, pool, 2u);
  assert(result == 2);
  assert(descriptor.dynamic == 1);
  /* Routes must carry the mode/channel the table assigned. */
  assert(pool[0].mode == descriptor.mode);
  assert(pool[0].channel == descriptor.channel);
  stored = vitamips_arm_service_table_find(&table, VITAMIPS_SERVICE_APP_BASE);
  assert(stored && stored->mode == descriptor.mode);
}

static void test_static_descriptor_route(void)
{
  static const uint32_t commands[1] = {0xE500u};
  VitaMipsArmServiceTable table;
  VitaMipsArmService pool[1];
  VitaMipsServiceDescriptor descriptor;
  VitaMipsServiceOps ops;
  int result;

  vitamips_arm_service_table_init(&table);
  memset(&descriptor, 0, sizeof(descriptor));
  descriptor.service_id = VITAMIPS_SERVICE_MSFS;
  descriptor.abi_version = VITAMIPS_ABI_VERSION(1, 0);
  descriptor.command_base = 0xE500u;
  descriptor.transport = VITAMIPS_TRANSPORT_RPC;
  descriptor.mode = 3u;
  descriptor.channel = 0u;

  memset(&ops, 0, sizeof(ops));
  ops.name = "msfs";
  ops.descriptor = &descriptor;
  ops.commands = commands;
  ops.command_count = 1u;
  ops.handle = counting_handler;

  result = vitamips_arm_service_ops_expand(&ops, &table, pool, 1u);
  assert(result == 1);
  assert(pool[0].mode == 3u && pool[0].channel == 0u);
  /* Static registration must freeze the mode against dynamic reuse. */
  assert(table.mode_reserved[3] == 1);
}

static void test_app_id_range(void)
{
  VitaMipsArmServiceTable table;
  VitaMipsServiceDescriptor descriptor;
  int result;

  vitamips_arm_service_table_init(&table);
  memset(&descriptor, 0, sizeof(descriptor));
  descriptor.abi_version = VITAMIPS_ABI_VERSION(1, 0);
  descriptor.transport = VITAMIPS_TRANSPORT_RPC;

  descriptor.service_id = VITAMIPS_SERVICE_APP_LIMIT;
  result = vitamips_arm_service_table_add_dynamic(&table, &descriptor);
  assert(result < 0);
  descriptor.service_id = VITAMIPS_SERVICE_ID_LIMIT;
  result = vitamips_arm_service_table_add_dynamic(&table, &descriptor);
  assert(result < 0);
  descriptor.service_id = VITAMIPS_SERVICE_APP_LIMIT - 1u;
  result = vitamips_arm_service_table_add_dynamic(&table, &descriptor);
  assert(result == 0);
}

static void test_expand_errors(void)
{
  static const uint32_t commands[3] = {1u, 2u, 3u};
  VitaMipsArmServiceTable table;
  VitaMipsArmService pool[3];
  VitaMipsServiceDescriptor descriptor;
  VitaMipsServiceOps ops;

  memset(&ops, 0, sizeof(ops));
  ops.name = "bad";
  ops.commands = commands;
  ops.command_count = 3u;
  /* Missing handler. */
  assert(vitamips_arm_service_ops_expand(&ops, 0, pool, 3u) == -1);
  ops.handle = counting_handler;
  /* Pool too small. */
  assert(vitamips_arm_service_ops_expand(&ops, 0, pool, 2u) == -2);
  /* Duplicate descriptor id propagates the table error. */
  vitamips_arm_service_table_init(&table);
  memset(&descriptor, 0, sizeof(descriptor));
  descriptor.service_id = VITAMIPS_SERVICE_APP_BASE;
  descriptor.abi_version = VITAMIPS_ABI_VERSION(1, 0);
  descriptor.transport = VITAMIPS_TRANSPORT_RPC;
  ops.descriptor = &descriptor;
  ops.dynamic = 1;
  assert(vitamips_arm_service_ops_expand(&ops, &table, pool, 3u) == 3);
  assert(vitamips_arm_service_ops_expand(&ops, &table, pool, 3u) < 0);
}

int main(void)
{
  test_legacy_route_expansion();
  test_dynamic_descriptor_assignment();
  test_static_descriptor_route();
  test_app_id_range();
  test_expand_errors();
  printf("service ops contract tests passed\n");
  return 0;
}
