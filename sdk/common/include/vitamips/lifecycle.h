#ifndef VITAMIPS_LIFECYCLE_H
#define VITAMIPS_LIFECYCLE_H

#include <stdint.h>

/* Power lifecycle shared between the ARM host and the bare-metal MIPS
   payload. SceCompat freezes the process clock together with Allegrex, so
   timing needs no gap correction; this block only publishes the transition
   state and a completed-resume epoch. */

enum VitaMipsLifecycleState {
  VITAMIPS_LIFECYCLE_RUNNING = 0,
  /* ARM asked the emulated core to stop issuing new work. */
  VITAMIPS_LIFECYCLE_QUIESCING = 1,
  /* Host quiesce completed and the suspend ACK is ready. */
  VITAMIPS_LIFECYCLE_SUSPENDED = 2,
  /* Compat resumed; ARM is republishing shared state. */
  VITAMIPS_LIFECYCLE_RESUMING = 3
};

/* Placed in its own shared CDRAM slot. ARM is the only writer; MIPS reads
   state and epoch. Keep the block at 32 bytes so its shared-memory footprint
   remains stable. epoch is the commit word and is written last. */
typedef struct VitaMipsLifecycle {
  volatile uint32_t state;
  volatile uint32_t epoch;
  volatile uint32_t suspend_count;
  volatile uint32_t reserved[5];
} VitaMipsLifecycle;

_Static_assert(sizeof(VitaMipsLifecycle) == 32,
               "lifecycle shared ABI must remain 32 bytes");

void vitamips_lifecycle_init(VitaMipsLifecycle *lifecycle);

/* RUNNING -> QUIESCING. Returns 0, or -1 if not currently running. */
int vitamips_lifecycle_begin_suspend(VitaMipsLifecycle *lifecycle);

/* QUIESCING -> SUSPENDED once the caller confirmed no request is in flight. */
int vitamips_lifecycle_confirm_suspended(VitaMipsLifecycle *lifecycle);

/* SUSPENDED (or QUIESCING, if the freeze raced the confirm) -> RESUMING. */
int vitamips_lifecycle_begin_resume(VitaMipsLifecycle *lifecycle);

/* RESUMING -> RUNNING, bumping epoch with the final shared-memory store. */
int vitamips_lifecycle_complete_resume(VitaMipsLifecycle *lifecycle);

#endif
