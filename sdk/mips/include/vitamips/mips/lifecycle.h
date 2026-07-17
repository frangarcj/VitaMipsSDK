#ifndef VITAMIPS_MIPS_LIFECYCLE_H
#define VITAMIPS_MIPS_LIFECYCLE_H

#include <stdint.h>

/* Payload-side view of the power lifecycle. The monotonic clock is already
   corrected by ARM, so timers are suspend-safe without any action here;
   these accessors let application code observe that a resume happened. */

typedef void (*VitaMipsPowerCallback)(int flags, void *argument);

/* Suspend epoch: incremented once per completed resume. */
uint32_t vitamips_mips_lifecycle_epoch(void);
/* Total microseconds the process has spent suspended. */
uint64_t vitamips_mips_lifecycle_suspended_us(void);

/* Register a cooperative power callback. This is a VitaMips-native notify,
   not the PSP cbid callback subsystem (which the payload does not
   implement): the callback fires from vitamips_mips_power_poll on the
   caller's thread. */
void vitamips_mips_power_register(VitaMipsPowerCallback callback,
                                  void *argument);

/* Poll for a resume since the last poll. Returns 1 and fires the registered
   callback with PSP_POWER_CB_RESUME_COMPLETE when the epoch advanced. */
int vitamips_mips_power_poll(void);

#endif
