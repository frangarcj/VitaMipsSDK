#ifndef VITAMIPS_MIPS_KERMIT_HW_H
#define VITAMIPS_MIPS_KERMIT_HW_H

#include <stdint.h>

/* Values reproduced from interruptman sub_1030/sub_10A8 and Kermit's call to
   sceKernelEnableIntr(31).  sub_10A8 merges the already-enabled interrupt
   table, so only this required mask is invariant; the full register value is
   deliberately not a constant. */
#define VITAMIPS_INTC_ENABLE0_ADDR 0xbc300008u
#define VITAMIPS_INTC_ROUTE_ADDR 0xbc300018u
#define VITAMIPS_INTC_PRIORITY_ADDR 0xbc300028u
#define VITAMIPS_INTC_SYSTEM_ENABLE0 0x2000000fu
#define VITAMIPS_INTC_KERMIT_INTERRUPT 31u
#define VITAMIPS_INTC_KERMIT_REQUIRED \
  (VITAMIPS_INTC_SYSTEM_ENABLE0 | (1u << VITAMIPS_INTC_KERMIT_INTERRUPT))

#define VITAMIPS_KERMIT_RAISE_ADDR 0xbc300050u
#define VITAMIPS_KERMIT_PENDING_ADDR 0xbc300030u

static inline uint32_t vitamips_kermit_request_bit(uint32_t channel)
{
  return channel < 3u ? 1u << (channel + 4u) : 0u;
}

static inline uint32_t vitamips_kermit_response_bit(uint32_t channel)
{
  return channel < 3u ? 1u << (channel + 7u) : 0u;
}

/* Bare-metal equivalent of Sony's max-count-one response semaphore. The
   first response signal claims the armed request; an echoed response IRQ must
   not be acknowledged again until the producer rearms the next request. */
static inline int
vitamips_kermit_claim_response(volatile uint32_t *armed)
{
  if (!armed || *armed == 0u)
    return 0;
  *armed = 0u;
  return 1;
}

#endif
