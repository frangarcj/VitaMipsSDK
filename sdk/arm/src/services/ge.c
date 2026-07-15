#include <vitamips/arm/services/ge.h>
#include <vitamips/rpc_contract.h>

static uint64_t make_response(int result, uint32_t primitives)
{
  return ((uint64_t)primitives << 32) | (uint32_t)result;
}

int vitamips_arm_ge_handle(void *context,
                           const VitaMipsKermitRequest *request,
                           uint64_t *response)
{
  VitaMipsArmGeService *service = context;
  VitaMipsGeState state;
  uint32_t offset;
  uint32_t word_count;
  uint32_t size;
  uint32_t *words;
  int result;

  if (!service || !request || !response || !service->map_offset)
    return -1;
  *response = make_response(VITAMIPS_GE_DECODE_INVALID, 0);
  if (request->command != VITAMIPS_GE_SUBMIT)
    return 0;
  offset = (uint32_t)request->args[0];
  word_count = (uint32_t)request->args[1];
  if ((offset & 3u) != 0u || word_count == 0u ||
      word_count > VITAMIPS_GE_MAX_LIST_WORDS)
    return 0;
  size = word_count * (uint32_t)sizeof(*words);
  if (!vitamips_cdram_range_valid(offset, size))
    return 0;
  words = service->map_offset(service->backend_context, offset, size);
  if (!words)
    return 0;
  if (service->invalidate)
    service->invalidate(service->backend_context, words, size);

  vitamips_ge_state_init(&state);
  state.list_address = VITAMIPS_CDRAM_PSP_BASE + offset;
  result = vitamips_ge_decode(&state, words, word_count, service->draw,
                              service->backend_context);
  service->last_result = result;
  service->last_word_count = word_count;
  service->last_words_consumed = state.words_consumed;
  service->last_primitive_count = state.primitive_count;
  *response = make_response(result, state.primitive_count);
  return 0;
}
