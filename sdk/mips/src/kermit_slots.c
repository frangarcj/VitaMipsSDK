#include <vitamips/mips/kermit_slots.h>

static void copy_request(volatile VitaMipsKermitRequest *destination,
                         const volatile VitaMipsKermitRequest *source)
{
  volatile uint32_t *out = (volatile uint32_t *)destination;
  const volatile uint32_t *in = (const volatile uint32_t *)source;
  uint32_t index;
  for (index = 0; index < sizeof(*destination) / sizeof(*out); index++)
    out[index] = in[index];
}

void vitamips_kermit_slots_init_at(VitaMipsKermitSlots *slots,
                                   volatile VitaMipsKermitRequest *base,
                                   uint32_t stride)
{
  uint32_t channel;
  slots->base = base;
  slots->stride = stride;
  for (channel = 0; channel < VITAMIPS_NUM_CHANNELS; channel++) {
    slots->owned[channel] = 0;
    slots->drain[channel] = 0;
  }
}

void vitamips_kermit_slots_init(VitaMipsKermitSlots *slots)
{
  vitamips_kermit_slots_init_at(
      slots, (volatile VitaMipsKermitRequest *)VITAMIPS_REQUEST_BASE,
      VITAMIPS_REQUEST_STRIDE);
}

volatile VitaMipsKermitRequest *
vitamips_kermit_slot_for_channel(const VitaMipsKermitSlots *slots,
                                 uint32_t channel)
{
  if (channel >= VITAMIPS_NUM_CHANNELS)
    return 0;
  return (volatile VitaMipsKermitRequest *)
      ((volatile uint8_t *)slots->base + channel * slots->stride);
}

void vitamips_kermit_slots_set_drain_hook(VitaMipsKermitSlots *slots,
                                          uint32_t channel,
                                          VitaMipsKermitDrainHook hook)
{
  if (channel < VITAMIPS_NUM_CHANNELS)
    slots->drain[channel] = hook;
}

int vitamips_kermit_slots_is_owned(const VitaMipsKermitSlots *slots,
                                   uint32_t channel)
{
  return channel < VITAMIPS_NUM_CHANNELS && slots->owned[channel] != 0;
}

void vitamips_kermit_slots_mark_idle(VitaMipsKermitSlots *slots,
                                     uint32_t channel)
{
  if (channel < VITAMIPS_NUM_CHANNELS)
    slots->owned[channel] = 0;
}

volatile VitaMipsKermitRequest *
vitamips_kermit_slots_publish(VitaMipsKermitSlots *slots, uint32_t channel,
                              const volatile VitaMipsKermitRequest *source)
{
  volatile VitaMipsKermitRequest *slot;
  if (channel >= VITAMIPS_NUM_CHANNELS || !source)
    return 0;
  slot = vitamips_kermit_slot_for_channel(slots, channel);
  if (slots->owned[channel]) {
    if (slots->drain[channel])
      slots->drain[channel]();
    if (slots->owned[channel])
      return 0;
  }
  copy_request(slot, source);
  slots->owned[channel] = 1;
  return slot;
}
