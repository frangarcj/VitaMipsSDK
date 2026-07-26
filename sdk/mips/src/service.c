#include <vitamips/mips/service.h>

#include <stdint.h>

#include <vitamips/mips/cdram.h>
#include <vitamips/mips/runtime.h>
#include <vitamips/rpc_contract.h>

/* Private staging storage: the runtime copies this into the target
   channel's own stable slot, draining any in-flight owner first, so a
   negotiate/RPC call can never overwrite bytes another module is still
   using on the same channel. */
static VitaMipsKermitRequest g_request_storage;
static volatile VitaMipsKermitRequest *const g_request =
    (volatile VitaMipsKermitRequest *)&g_request_storage;

/* ARM writes the negotiated descriptor here; exclusive cache lines and
   uncached access follow the GE event-block pattern. */
static union {
  VitaMipsServiceDescriptor descriptor;
  uint8_t pad[64];
} g_negotiated __attribute__((aligned(64)));

static uint32_t physical_address(const void *address)
{
  return (uint32_t)(uintptr_t)address & 0x1fffffffu;
}

static volatile VitaMipsServiceDescriptor *descriptor_uncached(void)
{
  return (volatile VitaMipsServiceDescriptor *)(uintptr_t)
      (physical_address(&g_negotiated.descriptor) | 0xa0000000u);
}

static void clear_request(void)
{
  volatile uint32_t *word = (volatile uint32_t *)g_request;
  uint32_t index;
  for (index = 0; index < sizeof(*g_request) / sizeof(*word); index++)
    word[index] = 0;
}

int vitamips_service_negotiate(uint32_t service_id, uint32_t abi_version,
                               uint32_t capabilities,
                               VitaMipsServiceDescriptor *descriptor)
{
  volatile VitaMipsServiceDescriptor *block = 0;
  uint32_t block_offset = 0;
  uint64_t response = 0;
  uint32_t status;
  int transport;

  if (!descriptor)
    return VITAMIPS_MIPS_ERR_ARGUMENT;
  if (vitamips_mips_cdram_offset(physical_address(&g_negotiated.descriptor),
                                 sizeof(g_negotiated.descriptor),
                                 &block_offset)) {
    volatile uint32_t *word;
    uint32_t index;
    block = descriptor_uncached();
    word = (volatile uint32_t *)block;
    for (index = 0;
         index < sizeof(VitaMipsServiceDescriptor) / sizeof(*word); index++)
      word[index] = 0;
  } else {
    block_offset = 0;
  }
  clear_request();
  g_request->args[0] = service_id;
  g_request->args[1] = abi_version;
  g_request->args[2] = capabilities;
  g_request->args[3] = block_offset;
  transport = vitamips_kermit_request(VITAMIPS_CONTROL_MODE,
                                      VITAMIPS_RPC_NEGOTIATE,
                                      VITAMIPS_CONTROL_CHANNEL, g_request,
                                      &response);
  if (transport != VITAMIPS_MIPS_OK)
    return transport;
  status = vitamips_negotiate_status(response);
  if (status != VITAMIPS_NEGOTIATE_OK)
    return (int)status;
  if (block && block->service_id == service_id) {
    /* The full descriptor (capabilities, shared regions) came back. */
    volatile const uint32_t *source = (volatile const uint32_t *)block;
    uint32_t *target = (uint32_t *)descriptor;
    uint32_t index;
    for (index = 0;
         index < sizeof(VitaMipsServiceDescriptor) / sizeof(uint32_t);
         index++)
      target[index] = source[index];
  } else {
    /* Response-only fallback: enough for RPC, verified capabilities. */
    descriptor->service_id = service_id;
    descriptor->abi_version = vitamips_negotiate_abi(response);
    descriptor->capabilities = capabilities;
    descriptor->command_base = vitamips_negotiate_command_base(response);
    descriptor->shared_offset = 0;
    descriptor->shared_size = 0;
    descriptor->transport =
        (uint8_t)vitamips_negotiate_transport(response);
    descriptor->mode = (uint8_t)vitamips_negotiate_mode(response);
    descriptor->channel = (uint8_t)vitamips_negotiate_channel(response);
    descriptor->dynamic = 1;
  }
  return 0;
}

int vitamips_service_rpc(const VitaMipsServiceDescriptor *descriptor,
                         uint32_t command_offset, const uint64_t *args,
                         uint32_t arg_count, uint64_t *response)
{
  uint32_t index;
  if (!descriptor || !response || arg_count > 14u ||
      (arg_count != 0u && !args) ||
      descriptor->transport != VITAMIPS_TRANSPORT_RPC)
    return VITAMIPS_MIPS_ERR_ARGUMENT;
  clear_request();
  for (index = 0; index < arg_count; index++)
    g_request->args[index] = args[index];
  return vitamips_kermit_request(
      descriptor->mode, descriptor->command_base + command_offset,
      descriptor->channel, g_request, response);
}
