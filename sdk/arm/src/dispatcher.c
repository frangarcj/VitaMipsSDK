#include <vitamips/arm/dispatcher.h>
#include <vitamips/rpc_contract.h>

void vitamips_arm_dispatcher_init(VitaMipsArmDispatcher *dispatcher)
{
  uint32_t channel;
  for (channel = 0; channel < VITAMIPS_NUM_CHANNELS; channel++) {
    dispatcher->channel[channel].completed = 0;
    dispatcher->channel[channel].last_sequence = 0xffffffffu;
    dispatcher->channel[channel].last_response = 0;
  }
}

enum VitaMipsDispatchResult vitamips_arm_dispatcher_accept(
    VitaMipsArmDispatcher *dispatcher, uint32_t channel,
    const VitaMipsKermitRequest *request, uint64_t *response)
{
  VitaMipsDispatchChannel *state;
  uint32_t sequence;

  if (!dispatcher || !response || channel >= VITAMIPS_NUM_CHANNELS) {
    if (response)
      *response = UINT64_MAX;
    return VITAMIPS_DISPATCH_INVALID;
  }
  state = &dispatcher->channel[channel];
  if (request && request->command == 0u) {
    *response = state->last_response;
    return VITAMIPS_DISPATCH_EMPTY;
  }
  if (!request || !vitamips_command_supported(request->command)) {
    *response = UINT64_MAX;
    return VITAMIPS_DISPATCH_INVALID;
  }
  sequence = vitamips_request_sequence(request);
  if (sequence == state->last_sequence) {
    *response = state->last_response;
    return VITAMIPS_DISPATCH_DUPLICATE;
  }
  state->completed++;
  state->last_sequence = sequence;
  state->last_response = (uint64_t)state->completed << 32;
  *response = state->last_response;
  return VITAMIPS_DISPATCH_NEW;
}
