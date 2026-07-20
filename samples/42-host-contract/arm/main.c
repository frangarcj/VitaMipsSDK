#include <stdint.h>
#include <string.h>

#include <vitamips/arm/service_ops.h>
#include <vitamips/arm/services/echo.h>
#include <vitamips/arm/vita/harness.h>
#include <vitamips/arm/vita/host.h>
#include <vitamips/audio.h>
#include <vitamips/echo.h>
#include <vitamips/ge.h>
#include <vitamips/msfs.h>
#include <vitamips/rpc_contract.h>

#include "../counter_protocol.h"

#define LICENSE_NAME "AA0000-AAAA00000_00-0000000000000000"

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));
extern uint8_t _binary_res_payload_bin_start;
extern uint8_t _binary_res_payload_bin_size;
extern uint8_t _binary_res_license_rif_start;
extern uint8_t _binary_res_license_rif_size;

/* Application-owned ARM composition root. This is the second level of the
   host architecture: no reference runner, no compile-time sample switches -
   the application links libvitamips_host, defines its own service with the
   contract struct and drives the loop itself. A PSX emulator would register
   psx.gpu/psx.spu/psx.cdrom the same way. */

static VitaMipsHost host;

typedef struct CounterService {
  uint64_t total;
  uint32_t adds;
} CounterService;

static CounterService counter;
static VitaMipsServiceDescriptor counter_descriptor;
static VitaMipsArmEchoService echo;
static VitaMipsServiceDescriptor echo_descriptor;

static int counter_handle(void *context, const VitaMipsKermitRequest *request,
                          uint64_t *response)
{
  CounterService *service = context;
  if (!service || !request || !response)
    return -1;
  *response = UINT64_MAX;
  if (request->command ==
      SAMPLE_COUNTER_COMMAND_BASE + SAMPLE_COUNTER_COMMAND_ADD) {
    service->total += request->args[0];
    service->adds++;
    *response = service->total;
  } else if (request->command ==
             SAMPLE_COUNTER_COMMAND_BASE + SAMPLE_COUNTER_COMMAND_STAT) {
    *response = ((uint64_t)service->adds << 32) |
                (service->total & 0xffffffffu);
  }
  return 0;
}

static int counter_start(void *context)
{
  CounterService *service = context;
  service->total = 0;
  service->adds = 0;
  sceClibPrintf("[HostContract] counter service ready\n");
  return 0;
}

static void counter_stop(void *context)
{
  CounterService *service = context;
  sceClibPrintf("[HostContract] counter service stopping: adds=%u\n",
                service->adds);
}

static const uint32_t counter_commands[2] = {
  SAMPLE_COUNTER_COMMAND_BASE + SAMPLE_COUNTER_COMMAND_ADD,
  SAMPLE_COUNTER_COMMAND_BASE + SAMPLE_COUNTER_COMMAND_STAT
};
static VitaMipsServiceOps counter_ops = {
  .name = "sample.counter",
  .descriptor = &counter_descriptor,
  .dynamic = 1,
  .commands = counter_commands,
  .command_count = 2u,
  .handle = counter_handle,
  .context = &counter,
  .start = counter_start,
  .stop = counter_stop,
};

static const uint32_t echo_commands[1] = {
  VITAMIPS_ECHO_COMMAND_BASE + VITAMIPS_ECHO_COMMAND_MIX
};
static VitaMipsServiceOps echo_ops = {
  .name = "vitamips.echo",
  .descriptor = &echo_descriptor,
  .dynamic = 1,
  .commands = echo_commands,
  .command_count = 1u,
  .handle = vitamips_arm_echo_handle,
  .context = &echo,
};

/* Advertise the frozen legacy map so dynamic mode assignment lands on the
   same modes as the reference runner: echo keeps its hardware-validated
   mode and the counter takes the next free one. */
static const VitaMipsServiceDescriptor legacy_descriptors[] = {
  { VITAMIPS_SERVICE_MSFS, VITAMIPS_ABI_VERSION(1, 0), 0,
    VITAMIPS_MSFS_INIT, 0, 0, VITAMIPS_TRANSPORT_RPC,
    VITAMIPS_MSFS_MODE, VITAMIPS_MSFS_CHANNEL, 0 },
  { VITAMIPS_SERVICE_AUDIO_OUT, VITAMIPS_ABI_VERSION(1, 0), 0,
    VITAMIPS_AUDIO_OUTPUT, 0, 0, VITAMIPS_TRANSPORT_RPC,
    VITAMIPS_AUDIO_OUT_MODE, VITAMIPS_AUDIO_OUT_CHANNEL, 0 },
  { VITAMIPS_SERVICE_ME, VITAMIPS_ABI_VERSION(1, 0), 0,
    VITAMIPS_RPC_ME_EXEC, 0, 0, VITAMIPS_TRANSPORT_RPC, 6, 2, 0 },
  { VITAMIPS_SERVICE_GE, VITAMIPS_ABI_VERSION(1, 0), 0,
    VITAMIPS_GE_SUBMIT, 0, 0, VITAMIPS_TRANSPORT_RPC,
    VITAMIPS_GE_MODE, VITAMIPS_GE_CHANNEL, 0 },
};

int main(void)
{
  VitaMipsHostConfig config;
  VitaMipsHarnessConfig harness_config;
  VitaMipsHarness harness;
  uint32_t index;
  int result;

  sceClibPrintf("[HostContract] application starting\n");
  memset(&config, 0, sizeof(config));
  config.platform.payload = &_binary_res_payload_bin_start;
  config.platform.payload_size = (size_t)&_binary_res_payload_bin_size;
  config.platform.license = &_binary_res_license_rif_start;
  config.platform.license_size = (size_t)&_binary_res_license_rif_size;
  config.platform.license_name = LICENSE_NAME;
  config.enable_control = 1;
  result = vitamips_host_init(&host, &config);
  for (index = 0;
       result >= 0 &&
       index < sizeof(legacy_descriptors) / sizeof(legacy_descriptors[0]);
       index++)
    result = vitamips_host_advertise(&host, &legacy_descriptors[index]);
  memset(&echo_descriptor, 0, sizeof(echo_descriptor));
  echo_descriptor.service_id = VITAMIPS_SERVICE_ECHO;
  echo_descriptor.abi_version = VITAMIPS_ECHO_ABI;
  echo_descriptor.capabilities = VITAMIPS_ECHO_CAP_MIX;
  echo_descriptor.command_base = VITAMIPS_ECHO_COMMAND_BASE;
  echo_descriptor.transport = VITAMIPS_TRANSPORT_RPC;
  if (result >= 0)
    result = vitamips_host_add_service(&host, &echo_ops);
  memset(&counter_descriptor, 0, sizeof(counter_descriptor));
  counter_descriptor.service_id = SAMPLE_COUNTER_SERVICE_ID;
  counter_descriptor.abi_version = SAMPLE_COUNTER_ABI;
  counter_descriptor.capabilities = SAMPLE_COUNTER_CAP_TOTAL;
  counter_descriptor.command_base = SAMPLE_COUNTER_COMMAND_BASE;
  counter_descriptor.transport = VITAMIPS_TRANSPORT_RPC;
  if (result >= 0)
    result = vitamips_host_add_service(&host, &counter_ops);
  if (result < 0) {
    sceClibPrintf("[HostContract] composition failed: %d\n", result);
    return result;
  }
  result = vitamips_host_start(&host);
  if (result < 0)
    return result;
  sceClibPrintf("[HostContract] counter negotiable at mode=%u channel=%u\n",
                counter_descriptor.mode, counter_descriptor.channel);
  memset(&harness_config, 0, sizeof(harness_config));
  harness_config.stop_after_us = 9000000ull;
  vitamips_harness_init(&harness, &host, &harness_config);
  while (vitamips_host_tick(&host)) {
    if (vitamips_harness_should_stop(&harness, &host))
      break;
  }
  vitamips_vita_platform_unlock_ps_button();
  vitamips_harness_report(&harness, &host);
  vitamips_host_shutdown(&host);
  return 0;
}
