#include <stdint.h>

#include <vitamips/audio.h>
#include <vitamips/mips/audio.h>
#include <vitamips/mips/runtime.h>
#include <vitamips/rpc.h>

static volatile VitaMipsKermitRequest *const request =
    (volatile VitaMipsKermitRequest *)VITAMIPS_REQUEST_BASE;
static int16_t g_audio_bounce[VITAMIPS_AUDIO_MAX_FRAMES * 2u]
    __attribute__((aligned(64)));

static volatile int16_t *bounce_buffer(void)
{
  uintptr_t physical = (uintptr_t)g_audio_bounce & 0x1fffffffu;
  return (volatile int16_t *)(physical | 0xa0000000u);
}

static void clear_request(void)
{
  volatile uint32_t *word = (volatile uint32_t *)request;
  uint32_t index;
  for (index = 0; index < sizeof(*request) / sizeof(*word); index++)
    word[index] = 0;
}

int vitamips_audio_output(const int16_t *pcm, uint32_t frames,
                          uint32_t channels, uint32_t volume,
                          uint32_t frequency)
{
  volatile int16_t *bounce = bounce_buffer();
  uint64_t response;
  uint32_t index;
  int transport;

  if (!pcm || frames < VITAMIPS_AUDIO_MIN_FRAMES ||
      frames > VITAMIPS_AUDIO_MAX_FRAMES || (frames & 63u) != 0u ||
      (channels != 1u && channels != 2u) ||
      volume > VITAMIPS_AUDIO_MAX_VOLUME ||
      !vitamips_audio_frequency_valid(frequency))
    return -22;
  if (channels == 2u) {
    for (index = 0; index < frames * 2u; index++)
      bounce[index] = pcm[index];
  } else {
    for (index = 0; index < frames; index++) {
      bounce[index * 2u] = pcm[index];
      bounce[index * 2u + 1u] = pcm[index];
    }
  }
  __asm__ volatile ("sync" ::: "memory");
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)bounce;
  request->args[1] = frames;
  request->args[2] = volume;
  request->args[3] = frequency;
  transport = vitamips_kermit_request(
      VITAMIPS_AUDIO_OUT_MODE, VITAMIPS_AUDIO_OUTPUT,
      VITAMIPS_AUDIO_OUT_CHANNEL, request, &response);
  return transport == VITAMIPS_MIPS_OK ? (int)(int64_t)response : -5;
}
