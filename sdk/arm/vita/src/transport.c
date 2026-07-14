#include <psp2/compat.h>
#include <psp2/kernel/threadmgr.h>

#include <string.h>

#include <vitamips/arm/vita/transport.h>

/* Exported by SceCompat but omitted from the public VitaSDK header. Reversed
   wrapper ABI: r0=channel, r1=8-byte return descriptor, r2:r3=uint64 result. */
int sceCompatReturnValueEx(int channel,
                           const VitaMipsKermitReturnParam *parameter,
                           uint64_t value);

typedef struct VitaMipsVitaThreadArg {
  VitaMipsVitaTransport *transport;
  uint32_t route_index;
} VitaMipsVitaThreadArg;

static int route_exists(const VitaMipsVitaTransport *transport, uint32_t mode,
                        uint32_t channel)
{
  uint32_t i;
  for (i = 0; i < transport->route_count; i++)
    if (transport->routes[i].mode == mode &&
        transport->routes[i].channel == channel)
      return 1;
  return 0;
}

static int transport_thread(SceSize argc, void *argument)
{
  const VitaMipsVitaThreadArg *thread_arg = argument;
  VitaMipsVitaTransport *transport = thread_arg->transport;
  VitaMipsVitaRoute *route = &transport->routes[thread_arg->route_index];
  (void)argc;
  route->ready = 1;
  while (transport->running)
  {
    uint32_t mode = route->mode;
    uint32_t channel = route->channel;
    int token = sceCompatWaitAndGetRequest(mode, channel);
    VitaMipsKermitRequest *request;
    const VitaMipsArmService *service;
    enum VitaMipsDispatchResult dispatch;
    VitaMipsKermitReturnParam return_parameter;
    uint64_t response = UINT64_MAX;
    int result;
    if (token < 0)
    {
      if (transport->platform->shared)
        transport->platform->shared->wk_getreq_fail[channel]++;
      if (transport->running)
        sceKernelDelayThread(1000);
      continue;
    }
    request = vitamips_vita_map_token(transport->platform, token);
    if (request)
      vitamips_vita_cache_invalidate(request, sizeof(*request));
    return_parameter.semaphore_id = request ? request->semaphore_id : -1;
    return_parameter.response_addr = request ? request->response_addr : 0;
    service = request ? vitamips_arm_service_find(&transport->registry, mode,
                                                  channel, request->command)
                      : 0;
    dispatch = vitamips_arm_dispatcher_accept(&transport->dispatcher, mode,
                                              channel, request, &response);
    if (dispatch == VITAMIPS_DISPATCH_NEW)
    {
      if (service && service->handle(service->context, request, &response) == 0)
      {
        if (transport->platform->shared)
          transport->platform->shared->wk_requests[channel]++;
      }
      else
      {
        response = UINT64_MAX;
        if (transport->platform->shared)
          transport->platform->shared->wk_bad[channel]++;
      }
      vitamips_arm_dispatcher_complete(&transport->dispatcher, mode, channel,
                                       response);
    }
    result = sceCompatReturnValueEx(channel, &return_parameter, response);
    if (transport->platform->shared)
    {
      if (result >= 0)
        transport->platform->shared->wk_returns[channel]++;
      else
        transport->platform->shared->wk_bad[channel]++;
    }
  }
  return 0;
}

void vitamips_vita_transport_init(VitaMipsVitaTransport *transport,
                                  VitaMipsVitaPlatform *platform)
{
  memset(transport, 0, sizeof(*transport));
  transport->platform = platform;
  vitamips_arm_service_registry_init(&transport->registry);
  vitamips_arm_dispatcher_init(&transport->dispatcher);
}

int vitamips_vita_transport_register(VitaMipsVitaTransport *transport,
                                     const VitaMipsArmService *service)
{
  int result = vitamips_arm_service_register(&transport->registry, service);
  if (result < 0)
    return result;
  if (!route_exists(transport, service->mode, service->channel))
  {
    if (transport->route_count >= VITAMIPS_ARM_MAX_SERVICES)
      return -3;
    transport->routes[transport->route_count].owner = transport;
    transport->routes[transport->route_count].mode = service->mode;
    transport->routes[transport->route_count].channel = service->channel;
    transport->routes[transport->route_count].thread = -1;
    transport->routes[transport->route_count].ready = 0;
    transport->route_count++;
  }
  return 0;
}

int vitamips_vita_transport_start(VitaMipsVitaTransport *transport)
{
  uint32_t i;
  int result;
  if (!transport || !transport->platform || !transport->route_count)
    return -1;
  transport->running = 1;
  for (i = 0; i < transport->route_count; i++)
  {
    transport->routes[i].thread =
        sceKernelCreateThread("VitaMipsTransportRoute", transport_thread,
                              0x10000100, 0x10000, 0, 0, 0);
    if (transport->routes[i].thread < 0)
    {
      result = transport->routes[i].thread;
      transport->running = 0;
      while (i > 0)
      {
        i--;
        sceKernelDeleteThread(transport->routes[i].thread);
        transport->routes[i].thread = -1;
      }
      return result;
    }
  }
  for (i = 0; i < transport->route_count; i++)
  {
    VitaMipsVitaThreadArg argument = {transport, i};
    result = sceKernelStartThread(transport->routes[i].thread,
                                  sizeof(argument), &argument);
    if (result < 0)
    {
      transport->running = 0;
      return result;
    }
  }
  for (i = 0; i < transport->route_count; i++)
    while (!transport->routes[i].ready)
      sceKernelDelayThread(100);
  return 0;
}

void vitamips_vita_transport_request_stop(VitaMipsVitaTransport *transport)
{
  if (transport)
    transport->running = 0;
}

void vitamips_vita_transport_join(VitaMipsVitaTransport *transport)
{
  uint32_t i;
  if (!transport)
    return;
  for (i = 0; i < transport->route_count; i++)
  {
    SceUInt timeout = 500000;
    if (transport->routes[i].thread < 0)
      continue;
    if (sceKernelWaitThreadEnd(transport->routes[i].thread, 0, &timeout) >= 0)
      sceKernelDeleteThread(transport->routes[i].thread);
    transport->routes[i].thread = -1;
  }
}
