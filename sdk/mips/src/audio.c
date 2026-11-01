#include <pspthreadman.h>
#include <stdio.h>
#include <stdint.h>

#include <vitamips/audio.h>
#include <vitamips/mips/audio.h>
#include <vitamips/mips/runtime.h>
#include <vitamips/mips/threadman.h>
#include <vitamips/mips/time.h>
#include <vitamips/rpc.h>

/* Private staging storage: the runtime copies this into channel 1's own
   stable slot before publishing, so it can never alias another channel's
   in-flight request. */
static VitaMipsKermitRequest g_request_storage;
static volatile VitaMipsKermitRequest *const request =
    (volatile VitaMipsKermitRequest *)&g_request_storage;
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
      frames > VITAMIPS_AUDIO_MAX_FRAMES ||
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
  {
    /* Bring-up: mean round-trip of the audio output request; a synchronous
       multi-ms cost here steals frame budget from a 60Hz application. */
    static uint64_t rtt_total_us;
    static uint32_t rtt_count;
    uint64_t rtt_start = vitamips_time_monotonic_us();
    /* The ARM side blocks in sceAudioOut until the channel has room - that
       wait IS the audio pacing (~12ms per block). Sony's blocking output puts
       the thread in a wait state, so lower-priority threads run meanwhile. A
       yield would keep it ready: pspaudiolib's channels outrank the main
       thread and would starve it. */
    transport = vitamips_kermit_request_begin(
        VITAMIPS_AUDIO_OUT_MODE, VITAMIPS_AUDIO_OUTPUT,
        VITAMIPS_AUDIO_OUT_CHANNEL, request, &response);
    if (transport == VITAMIPS_MIPS_OK) {
      while (!vitamips_kermit_request_poll(VITAMIPS_AUDIO_OUT_CHANNEL))
        sceKernelDelayThread(500);
      transport = vitamips_kermit_request_finish(VITAMIPS_AUDIO_OUT_CHANNEL);
    }
    rtt_total_us += vitamips_time_monotonic_us() - rtt_start;
    if (++rtt_count == 128u) {
      printf("[audio] output rtt avg=%uus over 128\n",
             (unsigned)(rtt_total_us / 128u));
      rtt_total_us = 0;
      rtt_count = 0;
    }
  }
  return transport == VITAMIPS_MIPS_OK ? (int)(int64_t)response : -5;
}
