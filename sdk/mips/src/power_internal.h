#ifndef VITAMIPS_MIPS_POWER_INTERNAL_H
#define VITAMIPS_MIPS_POWER_INTERNAL_H

/* Runtime hooks shared only by the MIPS core. Applications drive power
   through vitamips_mips_power_poll() from the public lifecycle API. */
int vitamips_mips_power_bootstrap_init(void);
void vitamips_mips_power_service(void);

#endif
