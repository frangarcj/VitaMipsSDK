#include <vitamips/arm/dispatcher.h>
#include <vitamips/rpc_contract.h>

void vitamips_arm_dispatcher_init(VitaMipsArmDispatcher *dispatcher)
{
  uint32_t channel;
  uint32_t mode;
  for (mode = 0; mode < VITAMIPS_NUM_MODES; mode++)
    for (channel = 0; channel < VITAMIPS_NUM_CHANNELS; channel++) {
      dispatcher->route[mode][channel].completed = 0;
      dispatcher->route[mode][channel].last_sequence = 0xffffffffu;
      dispatcher->route[mode][channel].last_response = 0;
    }
}

enum VitaMipsDispatchResult vitamips_arm_dispatcher_accept(
    VitaMipsArmDispatcher *dispatcher, uint32_t mode, uint32_t channel,
    const VitaMipsKermitRequest *request, uint64_t *response)
{
  VitaMipsDispatchChannel *state;
  uint32_t sequence;

  if (!dispatcher || !response || mode >= VITAMIPS_NUM_MODES ||
      channel >= VITAMIPS_NUM_CHANNELS) {
    if (response)
      *response = UINT64_MAX;
    return VITAMIPS_DISPATCH_INVALID;
  }
  state = &dispatcher->route[mode][channel];
  if (request && request->command == 0u) {
    *response = state->last_response;
    return VITAMIPS_DISPATCH_EMPTY;
  }
  if (!request || request->command == 0u) {
    *response = UINT64_MAX;
    return VITAMIPS_DISPATCH_INVALID;
  }
  if (vitamips_request_is_sequenced(request->command)) {
    sequence = vitamips_request_sequence(request);
    if (sequence == state->last_sequence) {
      *response = state->last_response;
      return VITAMIPS_DISPATCH_DUPLICATE;
    }
    state->last_sequence = sequence;
  }
  state->completed++;
  state->last_response = (uint64_t)state->completed << 32;
  *response = state->last_response;
  return VITAMIPS_DISPATCH_NEW;
}

void vitamips_arm_dispatcher_complete(VitaMipsArmDispatcher *dispatcher,
                                      uint32_t mode, uint32_t channel,
                                      uint64_t response)
{
  if (!dispatcher || mode >= VITAMIPS_NUM_MODES ||
      channel >= VITAMIPS_NUM_CHANNELS)
    return;
  dispatcher->route[mode][channel].last_response = response;
}
