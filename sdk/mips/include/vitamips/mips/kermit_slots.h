#ifndef VITAMIPS_MIPS_KERMIT_SLOTS_H
#define VITAMIPS_MIPS_KERMIT_SLOTS_H

#include <stdint.h>
#include <vitamips/rpc.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Portable channel-slot state machine shared by the MIPS runtime and its
   host tests. Each Kermit channel owns one stable request slot; a request
   is only ever copied into that slot (never built there directly by a
   caller), and the slot is immutable from the moment it is published until
   the matching response is finished. This is what stops one channel's
   caller (e.g. audio on channel 1) from aliasing another channel's in-flight
   request (e.g. GE on channel 0), and what stops a same-channel caller
   (e.g. MSFS on channel 0) from overwriting a still in-flight owner instead
   of draining it first. */

/* Invoked when a publish on an owned channel needs its in-flight async
   request drained before the new request may touch the slot. One hook per
   channel, since more than one module (GE, MSFS, control) can share a
   physical channel. */
typedef void (*VitaMipsKermitDrainHook)(void);

typedef struct VitaMipsKermitSlots {
  volatile VitaMipsKermitRequest *base;
  uint32_t stride;
  uint8_t owned[VITAMIPS_NUM_CHANNELS];
  VitaMipsKermitDrainHook drain[VITAMIPS_NUM_CHANNELS];
} VitaMipsKermitSlots;

/* Production layout: VITAMIPS_REQUEST_BASE + channel * VITAMIPS_REQUEST_STRIDE. */
void vitamips_kermit_slots_init(VitaMipsKermitSlots *slots);

/* Host-testable layout: an injected base pointer/stride, so tests can point
   the state machine at a plain buffer instead of the fixed hardware
   address. */
void vitamips_kermit_slots_init_at(VitaMipsKermitSlots *slots,
                                   volatile VitaMipsKermitRequest *base,
                                   uint32_t stride);

volatile VitaMipsKermitRequest *
vitamips_kermit_slot_for_channel(const VitaMipsKermitSlots *slots,
                                 uint32_t channel);

void vitamips_kermit_slots_set_drain_hook(VitaMipsKermitSlots *slots,
                                          uint32_t channel,
                                          VitaMipsKermitDrainHook hook);

int vitamips_kermit_slots_is_owned(const VitaMipsKermitSlots *slots,
                                   uint32_t channel);
void vitamips_kermit_slots_mark_idle(VitaMipsKermitSlots *slots,
                                     uint32_t channel);

/* Publishes `source` (the caller's private/local staging request) into the
   channel's stable slot and returns that slot, which is the address the
   runtime must wire into hardware. If the channel is currently owned (an
   earlier async request has not yet been finished), the channel's drain
   hook, if any, runs first so the in-flight response is observed and the
   channel released before a single byte of the new request is copied. If
   the channel is still owned afterwards (no hook, or the hook could not
   drain it - genuine reentrancy), no byte of the slot is touched and 0 is
   returned so the caller can report BUSY. On success the channel is marked
   owned; the caller must eventually call vitamips_kermit_slots_mark_idle
   once the matching response has been observed. */
volatile VitaMipsKermitRequest *
vitamips_kermit_slots_publish(VitaMipsKermitSlots *slots, uint32_t channel,
                              const volatile VitaMipsKermitRequest *source);

_Static_assert(sizeof(VitaMipsKermitRequest) <= VITAMIPS_REQUEST_STRIDE,
               "Kermit request must fit in one channel slot");
_Static_assert(VITAMIPS_REQUEST_BASE +
                   VITAMIPS_NUM_CHANNELS * VITAMIPS_REQUEST_STRIDE <=
               VITAMIPS_KERMIT_TRACE_ADDR,
               "channel slots must fit below the Kermit trace slot");

#ifdef __cplusplus
}
#endif

#endif
