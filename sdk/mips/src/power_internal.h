#ifndef VITAMIPS_MIPS_POWER_INTERNAL_H
#define VITAMIPS_MIPS_POWER_INTERNAL_H

/* Runtime hooks shared only by the MIPS core.  The dedicated power worker
   services suspend at the next scheduler boundary; power_poll() remains the
   public resume-notification path and a compatible service fallback. */
int vitamips_mips_power_bootstrap_init(void);
void vitamips_mips_power_service(void);
int vitamips_mips_power_is_pending(void);

/* Runtime-side equivalent of kermit_power's PowerLock drain.  Once VIRQ 10
   has latched a suspend, no new request may be published and every request
   already visible to ARM must complete before the cold context is saved. */
int vitamips_kermit_quiesce_for_suspend(void);

#endif
