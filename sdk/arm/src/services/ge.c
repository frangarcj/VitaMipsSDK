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

  if (!service->state_initialized) {
    vitamips_ge_state_init(&service->state);
    service->state_initialized = 1u;
  }
  vitamips_ge_state_begin_list(&service->state);
  service->state.list_address = VITAMIPS_CDRAM_PSP_BASE + offset;
  if (service->begin_list &&
      service->begin_list(service->backend_context) < 0) {
    result = VITAMIPS_GE_DECODE_DRAW_FAILED;
  } else {
    int end_result;
    result = vitamips_ge_decode(&service->state, words, word_count,
                                service->draw, service->backend_context);
    end_result = service->end_list ?
        service->end_list(service->backend_context) : 0;
    if (result == VITAMIPS_GE_DECODE_OK && end_result < 0)
      result = VITAMIPS_GE_DECODE_DRAW_FAILED;
  }
  service->last_result = result;
  service->last_word_count = word_count;
  service->last_words_consumed = service->state.words_consumed;
  service->last_primitive_count = service->state.primitive_count;
  *response = make_response(result, service->state.primitive_count);
  return 0;
}
