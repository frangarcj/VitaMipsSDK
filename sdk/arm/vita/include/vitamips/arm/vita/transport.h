#ifndef VITAMIPS_ARM_VITA_TRANSPORT_H
#define VITAMIPS_ARM_VITA_TRANSPORT_H

#include <psp2/kernel/threadmgr.h>

#include <vitamips/arm/dispatcher.h>
#include <vitamips/arm/service.h>
#include <vitamips/arm/vita/platform.h>

struct VitaMipsVitaTransport;

typedef struct VitaMipsVitaRoute {
  struct VitaMipsVitaTransport *owner;
  uint32_t mode;
  uint32_t channel;
  SceUID thread;
  volatile int ready;
} VitaMipsVitaRoute;

typedef struct VitaMipsVitaTransport {
  VitaMipsVitaPlatform *platform;
  VitaMipsArmServiceRegistry registry;
  VitaMipsArmDispatcher dispatcher;
  VitaMipsVitaRoute routes[VITAMIPS_ARM_MAX_SERVICES];
  uint32_t route_count;
  volatile int running;
} VitaMipsVitaTransport;

void vitamips_vita_transport_init(VitaMipsVitaTransport *transport,
                                  VitaMipsVitaPlatform *platform);
int vitamips_vita_transport_register(VitaMipsVitaTransport *transport,
                                     const VitaMipsArmService *service);
int vitamips_vita_transport_start(VitaMipsVitaTransport *transport);
void vitamips_vita_transport_request_stop(VitaMipsVitaTransport *transport);
/* Join every route thread with a bounded per-route wait. Returns 0 if every
   route joined; on a per-route timeout returns the negative
   sceKernelWaitThreadEnd status, leaves that route's thread UID intact (so
   a later retry can attempt the join again) and does not delete or
   terminate the still-live thread. */
int vitamips_vita_transport_join(VitaMipsVitaTransport *transport);
/* Print one line per route whose thread is still live (join timed out).
   Diagnostic for the teardown edge where a worker stays parked inside
   sceCompatWaitAndGetRequest past Stop+Uninit. */
void vitamips_vita_transport_log_stragglers(
    const VitaMipsVitaTransport *transport);

#endif
