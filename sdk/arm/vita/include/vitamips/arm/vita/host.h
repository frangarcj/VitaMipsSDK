#ifndef VITAMIPS_ARM_VITA_HOST_H
#define VITAMIPS_ARM_VITA_HOST_H

#include <psp2/ctrl.h>

#include <stddef.h>
#include <stdint.h>

#include <vitamips/arm/service_ops.h>
#include <vitamips/arm/services/control.h>
#include <vitamips/arm/vita/gxm.h>
#include <vitamips/arm/vita/platform.h>
#include <vitamips/arm/vita/transport.h>
#include <vitamips/display.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VITAMIPS_HOST_MAX_SERVICES 16u

typedef void (*VitaMipsHostLogSink)(void *context, const char *data,
                                    size_t size);

typedef struct VitaMipsHostConfig {
  VitaMipsVitaPlatformConfig platform;
  /* Nonzero registers the control plane: the descriptor table plus the
     mode-15 negotiate route. Sony-contract-only compositions (the MSFS
     regression runner) disable it to keep their validated route set. */
  int enable_control;
  /* Optional replacement for the default "[MIPS] " sceClibPrintf sink. */
  VitaMipsHostLogSink log_sink;
  void *log_sink_context;
  /* Optional path to an already-pcbctool-encrypted payload file. When set
     and the file exists, it replaces the embedded platform payload for this
     start; when set but absent, the embedded payload is used. A file that
     is present but invalid (empty, over the platform payload limit, or
     unreadable) fails start loudly instead of silently falling back to a
     stale embedded copy. */
  const char *payload_path;
} VitaMipsHostConfig;

/* The host owns the composition the old runner main() hand-rolled:
   lifecycle order, the transport route table, the control plane and the
   periodic loop duties (clock, input, vblank/blit, log drain). Applications
   own their main(), register service bundles and drive the tick loop. A host
   instance is single-start because SceCompat cannot reliably cancel parked
   per-route waiters; create a fresh process for another session. */
typedef struct VitaMipsHost {
  VitaMipsVitaPlatform platform;
  VitaMipsVitaPlatformConfig platform_config;
  VitaMipsVitaGxm *gxm;
  VitaMipsVitaTransport transport;
  VitaMipsArmServiceTable table;
  VitaMipsArmControlService control;
  VitaMipsArmService control_route;
  VitaMipsArmService route_pool[VITAMIPS_ARM_MAX_SERVICES];
  uint32_t route_count;
  VitaMipsServiceOps *services[VITAMIPS_HOST_MAX_SERVICES];
  uint32_t service_count;
  uint32_t services_started;
  int enable_control;
  VitaMipsHostLogSink log_sink;
  void *log_sink_context;
  const char *payload_path;
  /* Lifecycle flags consumed by the single unwind path. */
  int platform_started;
  int gxm_created;
  int transport_started;
  int started;
  /* Loop state. */
  SceCtrlData pad;
  uint64_t now;
  uint64_t next_clock;
  uint64_t next_input;
  uint64_t next_blit;
  uint32_t seen_rendered_presents;
  uint64_t blit_hold_until;
  uint32_t last_vblank;
  volatile VitaMipsDisplayState *psp_display;
  volatile VitaMipsKermitTrace *kermit_trace;
  int log_line_start;
} VitaMipsHost;

int vitamips_host_init(VitaMipsHost *host, const VitaMipsHostConfig *config);
/* Add a static descriptor to the control plane without routes, so MIPS
   negotiation sees the frozen legacy map even when the composition does not
   register the matching handler. */
int vitamips_host_advertise(VitaMipsHost *host,
                            const VitaMipsServiceDescriptor *descriptor);
/* Register a service bundle. Must run before start; `ops` and everything it
   points to must outlive the host. Dynamic descriptors get their
   mode/channel assigned here. */
int vitamips_host_add_service(VitaMipsHost *host, VitaMipsServiceOps *ops);
/* Bring the platform up once in the hardware-validated order: platform, GXM
   (+GE when compiled), service start hooks, transport, arm_ready, suspend
   ack, PS-button lock, initial input/display publication. On failure the
   partial composition is unwound internally. A second call after transport
   was attempted is rejected, including after shutdown. */
int vitamips_host_start(VitaMipsHost *host);
/* Run one loop iteration: power events, clock/input/display/log duties and
   service ticks, then a 1 ms yield. Returns 0 when the application should
   leave the loop (exit request, MIPS exception, resume failure). */
int vitamips_host_tick(VitaMipsHost *host);
/* Single ordered teardown; also safe after a failed start. It gates and
   joins Compat producers around Stop/Uninit, then stops services in reverse
   order and returns to LiveArea on a genuine user exit. If a bounded join
   still times out, referenced services/GXM are retained for process-exit
   cleanup instead of being freed below a live worker. */
void vitamips_host_shutdown(VitaMipsHost *host);

/* Shared monotonic process clock of the last tick. */
uint64_t vitamips_host_now(const VitaMipsHost *host);
/* Vita buttons from the last input poll (for harness/app policy). */
uint32_t vitamips_host_buttons(const VitaMipsHost *host);
void vitamips_host_request_exit(VitaMipsHost *host);

/* Standard backend callbacks for service wiring; context is the host. */
void *vitamips_host_map_mips(void *context, uint32_t address, uint32_t size);
void *vitamips_host_map_offset(void *context, uint32_t offset, uint32_t size);
void vitamips_host_cache_invalidate(void *context, void *address,
                                    uint32_t size);
void vitamips_host_cache_writeback(void *context, void *address,
                                   uint32_t size);

#ifdef __cplusplus
}
#endif

#endif
