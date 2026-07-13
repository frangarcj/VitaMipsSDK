#ifndef VITAMIPS_ARM_VITA_CONTROLLER_H
#define VITAMIPS_ARM_VITA_CONTROLLER_H

#include <vitamips/input.h>

/* Publish one PSP-format sample through SceCompat's dedicated controller
   contract.  Keeping this adapter in arm/vita prevents portable services and
   the runner from depending on VitaSDK's SceCompat types. */
int vitamips_vita_controller_publish(const VitaMipsInputData *input);

#endif
