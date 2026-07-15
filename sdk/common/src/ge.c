#include <vitamips/ge.h>

#include <string.h>

static int resolve_address(const VitaMipsGeState *state, uint32_t argument,
                           uint32_t *address)
{
  uint32_t value = ((state->base & 0x00ff0000u) << 8) |
                   (argument & 0x00ffffffu);
  if (value > UINT32_MAX - state->offset)
    return VITAMIPS_GE_DECODE_ADDRESS_OVERFLOW;
  *address = value + state->offset;
  return VITAMIPS_GE_DECODE_OK;
}

void vitamips_ge_state_init(VitaMipsGeState *state)
{
  if (state)
    memset(state, 0, sizeof(*state));
}

int vitamips_ge_decode(VitaMipsGeState *state, const uint32_t *words,
                       uint32_t word_count, VitaMipsGeDrawCallback draw,
                       void *draw_context)
{
  uint32_t cursor = 0;
  uint32_t steps;
  if (!state || !words || word_count == 0u ||
      word_count > VITAMIPS_GE_MAX_LIST_WORDS)
    return VITAMIPS_GE_DECODE_INVALID;

  for (steps = 0; steps < word_count * 2u && cursor < word_count; steps++) {
    VitaMipsGePrimitive primitive;
    uint32_t word = words[cursor];
    uint32_t command = word >> 24;
    uint32_t argument = word & 0x00ffffffu;
    int result;

    state->command[command] = word;
    state->words_consumed = steps + 1u;
    switch (command) {
    case VITAMIPS_GE_CMD_BASE:
      state->base = argument;
      break;
    case VITAMIPS_GE_CMD_OFFSET:
      state->offset = argument << 8;
      break;
    case VITAMIPS_GE_CMD_VADDR:
      result = resolve_address(state, argument, &state->vertex_address);
      if (result != VITAMIPS_GE_DECODE_OK)
        return result;
      break;
    case VITAMIPS_GE_CMD_IADDR:
      result = resolve_address(state, argument, &state->index_address);
      if (result != VITAMIPS_GE_DECODE_OK)
        return result;
      break;
    case VITAMIPS_GE_CMD_VTYPE:
      state->vertex_type = argument;
      break;
    case VITAMIPS_GE_CMD_PRIM:
      primitive.type = (argument >> 16) & 7u;
      primitive.count = argument & 0xffffu;
      primitive.vertex_address = state->vertex_address;
      primitive.index_address = state->index_address;
      primitive.vertex_type = state->vertex_type;
      if (primitive.count != 0u && draw &&
          draw(draw_context, state, &primitive) < 0)
        return VITAMIPS_GE_DECODE_DRAW_FAILED;
      state->primitive_count++;
      break;
    case VITAMIPS_GE_CMD_FINISH:
      state->finish_id = argument;
      state->saw_finish = 1;
      break;
    case VITAMIPS_GE_CMD_END:
      state->saw_end = 1;
      return VITAMIPS_GE_DECODE_OK;
    case VITAMIPS_GE_CMD_JUMP:
      {
        uint32_t target;
        uint32_t end;
        result = resolve_address(state, argument, &target);
        if (result != VITAMIPS_GE_DECODE_OK)
          return result;
        if (word_count > (UINT32_MAX - state->list_address) / 4u)
          return VITAMIPS_GE_DECODE_BAD_FLOW_TARGET;
        end = state->list_address + word_count * 4u;
        if (!state->list_address || target < state->list_address ||
            target >= end || ((target - state->list_address) & 3u) != 0u)
          return VITAMIPS_GE_DECODE_BAD_FLOW_TARGET;
        cursor = (target - state->list_address) / 4u;
        continue;
      }
    case VITAMIPS_GE_CMD_BJUMP:
    case VITAMIPS_GE_CMD_CALL:
    case VITAMIPS_GE_CMD_RET:
      return VITAMIPS_GE_DECODE_UNSUPPORTED_FLOW;
    default:
      break;
    }
    cursor++;
  }
  return VITAMIPS_GE_DECODE_STALLED;
}
