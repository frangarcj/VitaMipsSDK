#ifndef VITAMIPS_RUNNER_BSOD_H
#define VITAMIPS_RUNNER_BSOD_H

#include <vitamips/arm/vita/gxm.h>
#include <vitamips/rpc.h>

/* Render the MIPS crash record as a full-screen diagnostic and block until
   the exit chord is pressed. */
void vitamips_bsod_run(VitaMipsVitaGxm *gxm,
                       volatile VitaMipsShared *shared);

#endif
