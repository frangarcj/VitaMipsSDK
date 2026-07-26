#include <psp2/compat.h>
#include <psp2/kernel/threadmgr.h>

#include <string.h>

#include <vitamips/arm/vita/transport.h>

/* Exported by SceCompat but omitted from the public VitaSDK header. Reversed
   wrapper ABI: r0=channel, r1=8-byte return descriptor, r2:r3=uint64 result. */
int sceCompatReturnValueEx(int channel,
                           const VitaMipsKermitReturnParam *parameter,
                           uint64_t value);

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));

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
    /* Teardown gate, checked before touching ANYTHING beyond this struct:
       once running is cleared the host may be anywhere in host_unwind --
       Compat stopped or uninitialized, services mid-destruction, shared
       being unmapped. A worker that wakes here (Stop/Uninit releasing the
       per-mode semaphore, or a spurious error) must exit without writing
       shared counters or dispatching. The transport struct itself is safe:
       it lives inside the static VitaMipsHost. */
    if (!transport->running)
      break;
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
    /* Stop may have been requested while the handler was running. Do not
       call back into Compat after the provider has begun teardown; the host
       is waiting for this thread, not for a response to a cancelled exit. */
    if (!transport->running)
      break;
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
  int result;
  if (!transport || !service || transport->start_attempted)
    return -1;
  result = vitamips_arm_service_register(&transport->registry, service);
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
  uint32_t started;
  int result;
  if (!transport || !transport->platform || !transport->route_count ||
      transport->start_attempted)
    return -1;
  /* Set before allocating anything: even a partial failure can leave a route
     blocked in SceCompat until process death, so retrying must not overwrite
     its UID or argument slot. */
  transport->start_attempted = 1;
  transport->running = 1;
  for (i = 0; i < transport->route_count; i++)
  {
    transport->routes[i].thread =
        sceKernelCreateThread("VitaMipsTransportRoute", transport_thread,
                              0x10000100, 0x10000, 0, 0, 0);
    if (transport->routes[i].thread < 0)
    {
      /* None of these threads ever ran; deleting them directly is safe,
         no Stop/join needed. */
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
  for (started = 0; started < transport->route_count; started++)
  {
    VitaMipsVitaThreadArg argument = {transport, started};
    result = sceKernelStartThread(transport->routes[started].thread,
                                  sizeof(argument), &argument);
    if (result < 0)
      goto fail_started;
  }
  /* Bound the readiness wait (~2s of 100us polls) instead of spinning
     forever if a route thread never reports ready; treat that the same as
     a start failure so a stuck host does not hang before host_unwind can
     run. */
  for (i = 0; i < transport->route_count; i++)
  {
    uint32_t spins;
    for (spins = 0; !transport->routes[i].ready && spins < 20000u; spins++)
      sceKernelDelayThread(100);
    if (!transport->routes[i].ready)
    {
      result = -1;
      goto fail_started;
    }
  }
  return 0;

fail_started:
  /* Routes [0, started) are running threads that may already be parked in
     sceCompatWaitAndGetRequest(). There is no poison primitive, and the
     reversed sceCompatStop() implementation signals no per-mode semaphore
     (research/pspemu_shutdown_flow.md), so Stop is called here for Compat
     state consistency, not as a wake mechanism -- a parked route may simply
     never end. The bounded waits below collect whichever workers were
     awake; stragglers keep their UID so host_unwind's later join attempts
     (including the post-Uninit one) can retry, and the running-flag gate at
     the top of transport_thread() makes any eventual wake exit inertly.
     Routes [started, route_count) were created but never ran and can be
     deleted directly. */
  transport->running = 0;
  vitamips_vita_platform_stop(transport->platform);
  for (i = 0; i < started; i++)
  {
    SceUInt timeout = 500000;
    if (transport->routes[i].thread < 0)
      continue;
    if (sceKernelWaitThreadEnd(transport->routes[i].thread, 0, &timeout) >= 0)
    {
      sceKernelDeleteThread(transport->routes[i].thread);
      transport->routes[i].thread = -1;
    }
    /* else: leave the UID live so a later vitamips_vita_transport_join()
       retry (host_unwind always calls it) can attempt cleanup again. */
    transport->routes[i].ready = 0;
  }
  for (i = started; i < transport->route_count; i++)
  {
    if (transport->routes[i].thread >= 0)
      sceKernelDeleteThread(transport->routes[i].thread);
    transport->routes[i].thread = -1;
    transport->routes[i].ready = 0;
  }
  return result;
}

void vitamips_vita_transport_request_stop(VitaMipsVitaTransport *transport)
{
  if (transport)
    transport->running = 0;
}

void vitamips_vita_transport_log_stragglers(
    const VitaMipsVitaTransport *transport)
{
  uint32_t i;
  if (!transport)
    return;
  for (i = 0; i < transport->route_count; i++)
  {
    if (transport->routes[i].thread < 0)
      continue;
    sceClibPrintf("[VitaMips] transport route mode=%u channel=%u still live "
                  "past Stop+Uninit (no wake primitive); retaining service "
                  "dependencies until it joins or the process exits\n",
                  transport->routes[i].mode, transport->routes[i].channel);
  }
}

int vitamips_vita_transport_join(VitaMipsVitaTransport *transport)
{
  uint32_t i;
  int status = 0;
  if (!transport)
    return -1;
  for (i = 0; i < transport->route_count; i++)
  {
    SceUInt timeout = 500000;
    int wait_result;
    if (transport->routes[i].thread < 0)
      continue;
    wait_result = sceKernelWaitThreadEnd(transport->routes[i].thread, 0,
                                        &timeout);
    if (wait_result < 0)
    {
      /* Still live: keep the UID so a retry can attempt the join again
         instead of silently forgetting a worker that may still touch
         service/platform state after teardown proceeds. */
      status = wait_result;
      continue;
    }
    sceKernelDeleteThread(transport->routes[i].thread);
    transport->routes[i].thread = -1;
  }
  return status;
}
