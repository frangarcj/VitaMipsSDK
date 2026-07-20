#ifndef SAMPLE_COUNTER_PROTOCOL_H
#define SAMPLE_COUNTER_PROTOCOL_H

#include <vitamips/service_registry.h>

/* Application-defined service protocol. This header is owned by the sample,
   not by the SDK: it demonstrates how a project (say, a PSX emulator's
   psx.gpu) versions its own wire contract on top of the negotiated service
   framework, using an id from the reserved application range. */

#define SAMPLE_COUNTER_SERVICE_ID   (VITAMIPS_SERVICE_APP_BASE + 0u)
#define SAMPLE_COUNTER_ABI          VITAMIPS_ABI_VERSION(1, 0)
#define SAMPLE_COUNTER_CAP_TOTAL    0x1u
#define SAMPLE_COUNTER_COMMAND_BASE 0xE300u

/* command_base + 0: response = running total after adding args[0]. */
#define SAMPLE_COUNTER_COMMAND_ADD  0u
/* command_base + 1: response = (adds << 32) | (total & 0xffffffff). */
#define SAMPLE_COUNTER_COMMAND_STAT 1u

#endif
