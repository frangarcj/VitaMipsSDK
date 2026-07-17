#ifndef VITAMIPS_ECHO_H
#define VITAMIPS_ECHO_H

#include <stdint.h>

#include <vitamips/service_registry.h>

/* Template service: the smallest complete client/server pair built on the
   negotiated framework. New services should copy this shape - a shared
   protocol header, an ARM handler, a MIPS client, host tests and a sample. */

#define VITAMIPS_ECHO_ABI          VITAMIPS_ABI_VERSION(1, 0)
#define VITAMIPS_ECHO_COMMAND_BASE 0xE200u
#define VITAMIPS_ECHO_CAP_MIX      0x1u

/* command_base + 0: response = (args[0] + args[1]) ^ args[2]. */
#define VITAMIPS_ECHO_COMMAND_MIX  0u

static inline uint64_t vitamips_echo_expected(uint64_t a, uint64_t b,
                                              uint64_t c)
{
  return (a + b) ^ c;
}

#endif
