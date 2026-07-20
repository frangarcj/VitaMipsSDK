#ifndef VITAMIPS_ARM_SERVICE_OPS_H
#define VITAMIPS_ARM_SERVICE_OPS_H

#include <stdint.h>

#include <vitamips/arm/service.h>
#include <vitamips/arm/services/control.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Service contract v1. One bundle owns its descriptor, its command set on a
   single (mode, channel) route and its lifecycle. The host expands the
   bundle into transport routes; per-command VitaMipsArmService arrays are no
   longer the application-facing surface. Applications register their own
   services with the same struct, using an id from the reserved app range. */
typedef struct VitaMipsServiceOps {
  const char *name;
  /* NULL for fixed legacy routes that are not negotiable (ping). When set,
     the descriptor is added to the control-plane table; with dynamic
     nonzero the table assigns mode/channel at registration time. */
  VitaMipsServiceDescriptor *descriptor;
  int dynamic;
  /* Route selector when descriptor is NULL; otherwise the (possibly
     assigned) descriptor mode/channel is authoritative. */
  uint32_t mode;
  uint32_t channel;
  /* Every RPC command the handler accepts on that route. */
  const uint32_t *commands;
  uint32_t command_count;
  VitaMipsArmServiceHandler handle;
  void *context;
  /* Optional lifecycle, all callbacks may be NULL. start runs once the
     platform and GXM exist but before transport workers accept requests;
     tick runs on the host loop with the shared monotonic clock; resume runs
     after a completed sleep/wake cycle; stop runs after the transport
     worker joined, in reverse registration order. suspend is reserved: the
     SceCompat prepare ack runs on its own thread and only the GXM drain is
     hooked there today. */
  int (*start)(void *context);
  void (*tick)(void *context, uint64_t now_us);
  void (*suspend)(void *context);
  void (*resume)(void *context);
  void (*stop)(void *context);
} VitaMipsServiceOps;

/* Register the bundle's descriptor in the control-plane table (when both
   are present) and expand its commands into consecutive `pool` entries.
   Returns the number of entries written or a negative error. Pure and
   host-testable; it does not touch the transport. */
int vitamips_arm_service_ops_expand(VitaMipsServiceOps *ops,
                                    VitaMipsArmServiceTable *table,
                                    VitaMipsArmService *pool,
                                    uint32_t pool_capacity);

#ifdef __cplusplus
}
#endif

#endif
