#include <stdint.h>

#include <vitamips/draw_rpc.h>
#include <vitamips/rpc_contract.h>
#include <vitamips/mips/runtime.h>

static void clear_request(volatile VitaMipsKermitRequest *request)
{
  volatile uint32_t *words = (volatile uint32_t *)request;
  uint32_t i;
  for (i = 0; i < sizeof(*request) / sizeof(*words); i++)
    words[i] = 0;
}

static uint32_t frame_color(uint32_t sequence)
{
  return 0xff000000u |
         ((sequence * 5u) & 0xffu) |
         (((sequence * 3u) & 0xffu) << 8) |
         (((sequence * 7u) & 0xffu) << 16);
}

int main(void)
{
  static const uint32_t modes[VITAMIPS_NUM_CHANNELS] =
      VITAMIPS_CHANNEL_MODES;
  volatile VitaMipsKermitRequest *requests[VITAMIPS_NUM_CHANNELS];
  volatile VitaMipsShared *shared;
  uint32_t sequence[VITAMIPS_NUM_CHANNELS];
  uint64_t response;
  uint32_t channel;

  for (channel = 0; channel < VITAMIPS_NUM_CHANNELS; channel++) {
    sequence[channel] = 0;
    requests[channel] = (volatile VitaMipsKermitRequest *)(
        VITAMIPS_REQUEST_BASE + channel * VITAMIPS_REQUEST_STRIDE);
  }
  if (vitamips_mips_init(0) != VITAMIPS_MIPS_OK)
    for (;;) { }
  shared = vitamips_mips_shared();

  for (;;) {
    for (channel = 0; channel < VITAMIPS_NUM_CHANNELS; channel++) {
      volatile VitaMipsKermitRequest *request;
      uint32_t color;
      uint32_t command;
      int result;

      if (!((VITAMIPS_CH_MASK >> channel) & 1u))
        continue;
      request = requests[channel];
      color = frame_color(sequence[channel]);
      clear_request(request);

      if (channel == 0) {
        volatile VitaMipsExtraDraw *draw = (volatile VitaMipsExtraDraw *)(
            VITAMIPS_CDRAM_UNCACHED_BASE + VITAMIPS_OFF_ARENA);
        uint32_t word;
        draw->magic = VITAMIPS_EXTRA_MAGIC;
        draw->version = VITAMIPS_EXTRA_VERSION;
        draw->size = sizeof(*draw);
        draw->sequence = sequence[channel];
        draw->color = color;
        draw->coords[0] = 0;
        draw->coords[1] = 614;
        draw->coords[2] = -563;
        draw->coords[3] = -512;
        draw->coords[4] = 563;
        draw->coords[5] = -512;
        for (word = 0; word < 6; word++)
          draw->reserved[word] = 0;
        request->args[0] = ((uint64_t)sequence[channel]++ << 32) | color;
        request->args[1] = vitamips_extra_metadata(
            VITAMIPS_OFF_ARENA, sizeof(*draw));
        command = VITAMIPS_RPC_EXTRA_DRAW;
      } else if (channel == 2 && VITAMIPS_DRAW_GEOMETRY) {
        volatile int32_t *coords = (volatile int32_t *)(
            VITAMIPS_CDRAM_UNCACHED_BASE + VITAMIPS_OFF_ARENA);
        coords[0] = 0;
        coords[1] = 614;
        coords[2] = -563;
        coords[3] = -512;
        coords[4] = 563;
        coords[5] = -512;
        coords[6] = (int32_t)color;
        request->args[0] = 2;
        request->args[2] = VITAMIPS_CDRAM_PHYS_BASE + VITAMIPS_OFF_ARENA;
        request->args[3] = 6u * sizeof(int32_t);
        request->args[4] = 3;
        request->args[5] = color;
        request->args[6] = sequence[channel]++;
        __asm__ volatile ("sync" ::: "memory");
        command = VITAMIPS_RPC_ME_EXEC;
      } else {
        request->args[0] = ((uint64_t)sequence[channel]++ << 32) | color;
        command = VITAMIPS_RPC_DRAW_GXM;
      }

      shared->mips_request[channel]++;
      shared->last_error = 5;
      result = vitamips_kermit_request(modes[channel], command, channel,
                                       request, &response);
      if (result == VITAMIPS_MIPS_OK)
        shared->mips_heartbeat[channel]++;
      shared->last_error = 6;
    }
    {
      volatile uint32_t delay;
      for (delay = 0; delay < 500000u; delay++)
        __asm__ volatile ("nop");
    }
  }
}
