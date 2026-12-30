#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/arm/services/control.h>
#include <vitamips/arm/services/echo.h>
#include <vitamips/echo.h>
#include <vitamips/rpc_contract.h>
#include <vitamips/service_registry.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

typedef struct FakeCdram {
  uint8_t bytes[0x1000];
  uint32_t maps;
  uint32_t writebacks;
} FakeCdram;

static void *fake_map(void *context, uint32_t offset, uint32_t size)
{
  FakeCdram *cdram = context;
  if (offset > sizeof(cdram->bytes) ||
      size > sizeof(cdram->bytes) - offset)
    return 0;
  cdram->maps++;
  return cdram->bytes + offset;
}

static void fake_writeback(void *context, void *address, uint32_t size)
{
  FakeCdram *cdram = context;
  (void)address;
  (void)size;
  cdram->writebacks++;
}

static VitaMipsServiceDescriptor make_descriptor(uint32_t service_id,
                                                 uint32_t abi,
                                                 uint32_t capabilities,
                                                 uint32_t command_base,
                                                 uint8_t mode,
                                                 uint8_t channel)
{
  VitaMipsServiceDescriptor descriptor;
  memset(&descriptor, 0, sizeof(descriptor));
  descriptor.service_id = service_id;
  descriptor.abi_version = abi;
  descriptor.capabilities = capabilities;
  descriptor.command_base = command_base;
  descriptor.transport = VITAMIPS_TRANSPORT_RPC;
  descriptor.mode = mode;
  descriptor.channel = channel;
  return descriptor;
}

int main(void)
{
  VitaMipsArmServiceTable table;
  VitaMipsServiceDescriptor descriptor;
  VitaMipsArmControlService control;
  VitaMipsArmEchoService echo;
  VitaMipsKermitRequest request;
  FakeCdram cdram;
  uint64_t response;

  /* The frozen legacy map reserves its modes; IDs are unique. */
  vitamips_arm_service_table_init(&table);
  CHECK(table.mode_reserved[VITAMIPS_CONTROL_MODE] == 1u);
  CHECK(table.mode_reserved[0] == 1u);
  descriptor = make_descriptor(VITAMIPS_SERVICE_CONTROL,
                               VITAMIPS_CONTROL_ABI, 0,
                               VITAMIPS_RPC_NEGOTIATE,
                               VITAMIPS_CONTROL_MODE,
                               VITAMIPS_CONTROL_CHANNEL);
  CHECK(vitamips_arm_service_table_add_static(&table, &descriptor) == 0);
  descriptor = make_descriptor(VITAMIPS_SERVICE_MSFS,
                               VITAMIPS_ABI_VERSION(1, 0), 0, 0xC63u,
                               3, 0);
  CHECK(vitamips_arm_service_table_add_static(&table, &descriptor) == 0);
  descriptor = make_descriptor(VITAMIPS_SERVICE_AUDIO_OUT,
                               VITAMIPS_ABI_VERSION(1, 0), 0, 0x3E4u,
                               5, 1);
  CHECK(vitamips_arm_service_table_add_static(&table, &descriptor) == 0);
  descriptor = make_descriptor(VITAMIPS_SERVICE_ME,
                               VITAMIPS_ABI_VERSION(1, 0), 0, 0xC60u,
                               6, 2);
  CHECK(vitamips_arm_service_table_add_static(&table, &descriptor) == 0);
  descriptor = make_descriptor(VITAMIPS_SERVICE_GE,
                               VITAMIPS_ABI_VERSION(1, 0), 0, 0xE010u,
                               15, 0);
  CHECK(vitamips_arm_service_table_add_static(&table, &descriptor) == 0);
  CHECK(table.mode_reserved[3] && table.mode_reserved[5] &&
        table.mode_reserved[6] && table.mode_reserved[15]);

  /* Duplicate IDs and out-of-range IDs are rejected. */
  descriptor = make_descriptor(VITAMIPS_SERVICE_GE,
                               VITAMIPS_ABI_VERSION(1, 0), 0, 0xE010u,
                               14, 0);
  CHECK(vitamips_arm_service_table_add_static(&table, &descriptor) == -2);
  descriptor = make_descriptor(0, VITAMIPS_ABI_VERSION(1, 0), 0, 1u, 0, 0);
  CHECK(vitamips_arm_service_table_add_static(&table, &descriptor) == -1);
  descriptor = make_descriptor(VITAMIPS_SERVICE_ID_LIMIT,
                               VITAMIPS_ABI_VERSION(1, 0), 0, 1u, 0, 0);
  CHECK(vitamips_arm_service_table_add_static(&table, &descriptor) == -1);

  /* Dynamic assignment picks the lowest free unreserved mode and derives
     the channel from the Sony routing policy. Mode 0 is never given. */
  descriptor = make_descriptor(VITAMIPS_SERVICE_ECHO, VITAMIPS_ECHO_ABI,
                               VITAMIPS_ECHO_CAP_MIX,
                               VITAMIPS_ECHO_COMMAND_BASE, 0, 0);
  CHECK(vitamips_arm_service_table_add_dynamic(&table, &descriptor) == 0);
  CHECK(descriptor.mode == 1u && descriptor.channel == 0u &&
        descriptor.dynamic == 1u);
  CHECK(vitamips_arm_service_table_find(&table, VITAMIPS_SERVICE_ECHO)
            ->mode == 1u);

  /* Negotiation: success path fills the CDRAM descriptor block. */
  memset(&cdram, 0, sizeof(cdram));
  memset(&control, 0, sizeof(control));
  control.table = &table;
  control.map_offset = fake_map;
  control.writeback = fake_writeback;
  control.backend_context = &cdram;
  memset(&request, 0, sizeof(request));
  request.command = VITAMIPS_RPC_NEGOTIATE;
  request.args[0] = VITAMIPS_SERVICE_ECHO;
  request.args[1] = VITAMIPS_ECHO_ABI;
  request.args[2] = VITAMIPS_ECHO_CAP_MIX;
  request.args[3] = 0x100u;
  CHECK(vitamips_arm_control_handle(&control, &request, &response) == 0);
  CHECK(vitamips_negotiate_status(response) == VITAMIPS_NEGOTIATE_OK);
  CHECK(vitamips_negotiate_mode(response) == 1u);
  CHECK(vitamips_negotiate_channel(response) == 0u);
  CHECK(vitamips_negotiate_transport(response) == VITAMIPS_TRANSPORT_RPC);
  CHECK(vitamips_negotiate_command_base(response) ==
        VITAMIPS_ECHO_COMMAND_BASE);
  CHECK(vitamips_negotiate_abi(response) == VITAMIPS_ECHO_ABI);
  {
    const VitaMipsServiceDescriptor *block =
        (const VitaMipsServiceDescriptor *)(void *)(cdram.bytes + 0x100);
    CHECK(block->service_id == VITAMIPS_SERVICE_ECHO);
    CHECK(block->capabilities == VITAMIPS_ECHO_CAP_MIX);
    CHECK(block->mode == 1u && block->dynamic == 1u);
  }
  CHECK(cdram.writebacks == 1u && control.negotiations == 1u);

  /* Rejections: unknown id, ABI major mismatch, missing capabilities,
     wrong command. A newer requested minor is also rejected. */
  request.args[0] = VITAMIPS_SERVICE_ID_LIMIT + 5u;
  CHECK(vitamips_arm_control_handle(&control, &request, &response) == 0);
  CHECK(vitamips_negotiate_status(response) ==
        VITAMIPS_NEGOTIATE_UNKNOWN_SERVICE);
  request.args[0] = VITAMIPS_SERVICE_ECHO;
  request.args[1] = VITAMIPS_ABI_VERSION(2, 0);
  CHECK(vitamips_arm_control_handle(&control, &request, &response) == 0);
  CHECK(vitamips_negotiate_status(response) ==
        VITAMIPS_NEGOTIATE_ABI_MISMATCH);
  request.args[1] = VITAMIPS_ABI_VERSION(1, 9);
  CHECK(vitamips_arm_control_handle(&control, &request, &response) == 0);
  CHECK(vitamips_negotiate_status(response) ==
        VITAMIPS_NEGOTIATE_ABI_MISMATCH);
  request.args[1] = VITAMIPS_ECHO_ABI;
  request.args[2] = VITAMIPS_ECHO_CAP_MIX | 0x80u;
  CHECK(vitamips_arm_control_handle(&control, &request, &response) == 0);
  CHECK(vitamips_negotiate_status(response) ==
        VITAMIPS_NEGOTIATE_MISSING_CAPABILITIES);
  request.args[2] = VITAMIPS_ECHO_CAP_MIX;
  request.command = VITAMIPS_RPC_NEGOTIATE + 1u;
  CHECK(vitamips_arm_control_handle(&control, &request, &response) == 0);
  CHECK(vitamips_negotiate_status(response) ==
        VITAMIPS_NEGOTIATE_BAD_REQUEST);
  CHECK(control.failures == 4u);

  /* Response-only negotiation without a descriptor block. */
  request.command = VITAMIPS_RPC_NEGOTIATE;
  request.args[3] = 0;
  CHECK(vitamips_arm_control_handle(&control, &request, &response) == 0);
  CHECK(vitamips_negotiate_status(response) == VITAMIPS_NEGOTIATE_OK);
  CHECK(cdram.writebacks == 1u);

  /* Template echo handler end to end. */
  memset(&echo, 0, sizeof(echo));
  memset(&request, 0, sizeof(request));
  request.command = VITAMIPS_ECHO_COMMAND_BASE + VITAMIPS_ECHO_COMMAND_MIX;
  request.args[0] = 0x1122334455667788ull;
  request.args[1] = 0x0000000100000001ull;
  request.args[2] = 0xf0f0f0f0f0f0f0f0ull;
  CHECK(vitamips_arm_echo_handle(&echo, &request, &response) == 0);
  CHECK(response == vitamips_echo_expected(request.args[0],
                                           request.args[1],
                                           request.args[2]));
  CHECK(echo.calls == 1u);
  request.command = VITAMIPS_ECHO_COMMAND_BASE + 7u;
  CHECK(vitamips_arm_echo_handle(&echo, &request, &response) == 0);
  CHECK(response == UINT64_MAX && echo.calls == 1u);

  /* A second dynamic service gets the next free mode; mode 15 keeps two
     static services (control and GE) legally sharing the control plane. */
  {
    VitaMipsServiceDescriptor second =
        make_descriptor(VITAMIPS_SERVICE_LOG, VITAMIPS_ABI_VERSION(1, 0),
                        0, 0xE300u, 0, 0);
    uint32_t used_modes[VITAMIPS_NUM_MODES] = {0};
    uint32_t index;
    CHECK(vitamips_arm_service_table_add_dynamic(&table, &second) == 0);
    CHECK(second.mode == 2u && second.channel == 0u);
    for (index = 0; index < table.count; index++)
      used_modes[table.entries[index].mode]++;
    CHECK(used_modes[VITAMIPS_CONTROL_MODE] == 2u);
    CHECK(used_modes[0] == 0u && used_modes[1] == 1u &&
          used_modes[2] == 1u);
  }

  puts("ok: service table, negotiation control plane and echo template");
  return 0;
}
