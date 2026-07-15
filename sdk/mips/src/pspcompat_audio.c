#include <pspaudio.h>
#include <pspkerror.h>
#include <pspthreadman.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <vitamips/audio.h>
#include <vitamips/mips/audio.h>
#include <vitamips/mips/module.h>

#define VITAMIPS_MIX_MAX_FRAMES 1024u

typedef struct VitaMipsPspAudioChannel {
  int16_t *buffer;
  uint32_t frames;
  uint32_t offset;
  uint32_t channels;
  int left_volume;
  int right_volume;
  SceUID waiter;
  int result;
  int reserved;
  int pending;
} VitaMipsPspAudioChannel;

typedef struct VitaMipsPspSrcChannel {
  uint32_t frames;
  uint32_t frequency;
  int reserved;
} VitaMipsPspSrcChannel;

static VitaMipsPspAudioChannel g_channels[PSP_AUDIO_CHANNEL_MAX];
static VitaMipsPspSrcChannel g_src;
static SceUID g_mixer_thread = -1;
static volatile int g_mixer_terminate;
static uint32_t g_mixer_errors;
static int g_mixer_last_error;
static uint32_t g_mixer_last_frames;

uint32_t vitamips_audio_mixer_error_count(void) { return g_mixer_errors; }
int vitamips_audio_mixer_last_error(void) { return g_mixer_last_error; }
uint32_t vitamips_audio_mixer_last_frames(void) { return g_mixer_last_frames; }

static int audio_error(uint32_t error)
{
  return (int)error;
}

static VitaMipsPspAudioChannel *reserved_channel(int channel)
{
  if (channel < 0 || channel >= PSP_AUDIO_CHANNEL_MAX)
    return 0;
  return g_channels[channel].reserved ? &g_channels[channel] : 0;
}

static int valid_volume(int volume)
{
  return volume >= 0 && volume <= PSP_AUDIO_VOLUME_MAX;
}

static int16_t clamp_sample(int32_t sample)
{
  if (sample > 32767)
    return 32767;
  if (sample < -32768)
    return -32768;
  return (int16_t)sample;
}

static int mixer_thread(SceSize argument_size, void *argument)
{
  static int16_t output[VITAMIPS_MIX_MAX_FRAMES * 2u]
      __attribute__((aligned(64)));
  (void)argument_size;
  (void)argument;
  while (!g_mixer_terminate) {
    uint32_t frame;
    uint32_t mix_frames = VITAMIPS_MIX_MAX_FRAMES;
    int active = 0;
    int result;
    int channel;
    for (channel = 0; channel < PSP_AUDIO_CHANNEL_MAX; channel++) {
      VitaMipsPspAudioChannel *state = &g_channels[channel];
      if (state->pending) {
        uint32_t remaining = state->frames - state->offset;
        active = 1;
        if (remaining < mix_frames)
          mix_frames = remaining;
      }
    }
    if (!active) {
      sceKernelSleepThread();
      continue;
    }
    for (frame = 0; frame < mix_frames; frame++) {
      int32_t left = 0;
      int32_t right = 0;
      for (channel = 0; channel < PSP_AUDIO_CHANNEL_MAX; channel++) {
        VitaMipsPspAudioChannel *state = &g_channels[channel];
        if (state->pending) {
          uint32_t source = (state->offset + frame) * 2u;
          left += (int32_t)state->buffer[source] * state->left_volume /
                  PSP_AUDIO_VOLUME_MAX;
          right += (int32_t)state->buffer[source + 1u] *
                   state->right_volume / PSP_AUDIO_VOLUME_MAX;
        }
      }
      output[frame * 2u] = clamp_sample(left);
      output[frame * 2u + 1u] = clamp_sample(right);
    }
    result = vitamips_audio_output(output, mix_frames, 2u,
                                   PSP_AUDIO_VOLUME_MAX, 44100u);
    if (result < 0) {
      g_mixer_errors++;
      g_mixer_last_error = result;
      g_mixer_last_frames = mix_frames;
    }
    for (channel = 0; channel < PSP_AUDIO_CHANNEL_MAX; channel++) {
      VitaMipsPspAudioChannel *state = &g_channels[channel];
      if (!state->pending)
        continue;
      state->offset += mix_frames;
      if (result < 0 || state->offset >= state->frames) {
        SceUID waiter = state->waiter;
        state->result = result;
        state->pending = 0;
        state->waiter = 0;
        if (waiter > 0)
          sceKernelWakeupThread(waiter);
      }
    }
    /* ARM owns physical pacing. This short wait is only a cooperative window
       for lower-priority application threads between logical blocks. */
    if (!g_mixer_terminate)
      sceKernelDelayThread(1000);
  }
  return 0;
}

static int audio_module_start(void *context)
{
  (void)context;
  memset(g_channels, 0, sizeof(g_channels));
  memset(&g_src, 0, sizeof(g_src));
  g_mixer_terminate = 0;
  g_mixer_errors = 0;
  g_mixer_last_error = 0;
  g_mixer_last_frames = 0;
  g_mixer_thread = sceKernelCreateThread("VitaMipsAudioMixer", mixer_thread,
                                         0x14, 0x4000,
                                         PSP_THREAD_ATTR_USER, 0);
  if (g_mixer_thread < 0)
    return g_mixer_thread;
  if (sceKernelStartThread(g_mixer_thread, 0, 0) < 0) {
    sceKernelDeleteThread(g_mixer_thread);
    g_mixer_thread = -1;
    return -1;
  }
  return 0;
}

static void audio_module_stop(void *context)
{
  int channel;
  (void)context;
  g_mixer_terminate = 1;
  if (g_mixer_thread >= 0) {
    sceKernelWakeupThread(g_mixer_thread);
    sceKernelWaitThreadEnd(g_mixer_thread, 0);
    sceKernelDeleteThread(g_mixer_thread);
  }
  g_mixer_thread = -1;
  for (channel = 0; channel < PSP_AUDIO_CHANNEL_MAX; channel++) {
    free(g_channels[channel].buffer);
    memset(&g_channels[channel], 0, sizeof(g_channels[channel]));
  }
  memset(&g_src, 0, sizeof(g_src));
}

VITAMIPS_DEFINE_MODULE(g_audio_module, "audio", 20,
                       audio_module_start, audio_module_stop, 0);

int sceAudioChReserve(int channel, int samplecount, int format)
{
  VitaMipsPspAudioChannel *state;
  int16_t *buffer;
  int index;
  if (samplecount < PSP_AUDIO_SAMPLE_MIN ||
      samplecount > PSP_AUDIO_SAMPLE_MAX || (samplecount & 63) != 0)
    return audio_error(SCE_AUDIO_ERROR_INVALID_SIZE);
  if (format != PSP_AUDIO_FORMAT_STEREO && format != PSP_AUDIO_FORMAT_MONO)
    return audio_error(SCE_AUDIO_ERROR_INVALID_FORMAT);
  if (channel == PSP_AUDIO_NEXT_CHANNEL) {
    for (index = 0; index < PSP_AUDIO_CHANNEL_MAX; index++)
      if (!g_channels[index].reserved) {
        channel = index;
        break;
      }
    if (index == PSP_AUDIO_CHANNEL_MAX)
      return audio_error(SCE_AUDIO_ERROR_OUTPUT_BUSY);
  }
  if (channel < 0 || channel >= PSP_AUDIO_CHANNEL_MAX)
    return audio_error(SCE_AUDIO_ERROR_INVALID_CH);
  state = &g_channels[channel];
  if (state->reserved)
    return audio_error(SCE_AUDIO_ERROR_OUTPUT_BUSY);
  buffer = malloc((size_t)samplecount * VITAMIPS_AUDIO_FRAME_BYTES);
  if (!buffer)
    return SCE_KERNEL_ERROR_NO_MEMORY;
  memset(state, 0, sizeof(*state));
  state->buffer = buffer;
  state->frames = (uint32_t)samplecount;
  state->channels = format == PSP_AUDIO_FORMAT_MONO ? 1u : 2u;
  state->left_volume = PSP_AUDIO_VOLUME_MAX;
  state->right_volume = PSP_AUDIO_VOLUME_MAX;
  state->reserved = 1;
  return channel;
}

int sceAudioChRelease(int channel)
{
  VitaMipsPspAudioChannel *state = reserved_channel(channel);
  if (!state)
    return audio_error(channel < 0 || channel >= PSP_AUDIO_CHANNEL_MAX
                           ? SCE_AUDIO_ERROR_INVALID_CH
                           : SCE_AUDIO_ERROR_NOT_RESERVED);
  if (state->pending)
    return audio_error(SCE_AUDIO_ERROR_OUTPUT_BUSY);
  free(state->buffer);
  memset(state, 0, sizeof(*state));
  return 0;
}

static int submit(int channel, int left_volume, int right_volume,
                  const void *buffer, int blocking)
{
  VitaMipsPspAudioChannel *state = reserved_channel(channel);
  uint32_t frame;
  if (!state)
    return audio_error(channel < 0 || channel >= PSP_AUDIO_CHANNEL_MAX
                           ? SCE_AUDIO_ERROR_INVALID_CH
                           : SCE_AUDIO_ERROR_NOT_RESERVED);
  if (!buffer)
    return -22;
  if (!valid_volume(left_volume) || !valid_volume(right_volume))
    return audio_error(SCE_AUDIO_ERROR_INVALID_VOLUME);
  if (state->pending)
    return audio_error(SCE_AUDIO_ERROR_OUTPUT_BUSY);
  if (state->channels == 2u) {
    memcpy(state->buffer, buffer,
           state->frames * VITAMIPS_AUDIO_FRAME_BYTES);
  } else {
    const int16_t *mono = buffer;
    for (frame = 0; frame < state->frames; frame++) {
      state->buffer[frame * 2u] = mono[frame];
      state->buffer[frame * 2u + 1u] = mono[frame];
    }
  }
  state->offset = 0;
  state->left_volume = left_volume;
  state->right_volume = right_volume;
  state->result = 0;
  state->waiter = blocking ? sceKernelGetThreadId() : 0;
  state->pending = 1;
  sceKernelWakeupThread(g_mixer_thread);
  if (!blocking)
    return 0;
  sceKernelSleepThread();
  return state->result < 0 ? state->result : (int)state->frames;
}

int sceAudioOutput(int channel, int volume, void *buffer)
{
  return submit(channel, volume, volume, buffer, 0);
}

int sceAudioOutputBlocking(int channel, int volume, void *buffer)
{
  return submit(channel, volume, volume, buffer, 1);
}

int sceAudioOutputPanned(int channel, int left_volume, int right_volume,
                         void *buffer)
{
  return submit(channel, left_volume, right_volume, buffer, 0);
}

int sceAudioOutputPannedBlocking(int channel, int left_volume,
                                 int right_volume, void *buffer)
{
  return submit(channel, left_volume, right_volume, buffer, 1);
}

int sceAudioGetChannelRestLength(int channel)
{
  VitaMipsPspAudioChannel *state = reserved_channel(channel);
  if (!state)
    return audio_error(channel < 0 || channel >= PSP_AUDIO_CHANNEL_MAX
                           ? SCE_AUDIO_ERROR_INVALID_CH
                           : SCE_AUDIO_ERROR_NOT_RESERVED);
  return state->pending ? (int)(state->frames - state->offset) : 0;
}

int sceAudioGetChannelRestLen(int channel)
{
  return sceAudioGetChannelRestLength(channel);
}

int sceAudioSetChannelDataLen(int channel, int samplecount)
{
  VitaMipsPspAudioChannel *state = reserved_channel(channel);
  int16_t *buffer;
  if (!state)
    return audio_error(SCE_AUDIO_ERROR_NOT_RESERVED);
  if (samplecount < PSP_AUDIO_SAMPLE_MIN ||
      samplecount > PSP_AUDIO_SAMPLE_MAX || (samplecount & 63) != 0)
    return audio_error(SCE_AUDIO_ERROR_INVALID_SIZE);
  if (state->pending)
    return audio_error(SCE_AUDIO_ERROR_OUTPUT_BUSY);
  buffer = realloc(state->buffer,
                   (size_t)samplecount * VITAMIPS_AUDIO_FRAME_BYTES);
  if (!buffer)
    return SCE_KERNEL_ERROR_NO_MEMORY;
  state->buffer = buffer;
  state->frames = (uint32_t)samplecount;
  return 0;
}

int sceAudioChangeChannelConfig(int channel, int format)
{
  VitaMipsPspAudioChannel *state = reserved_channel(channel);
  if (!state)
    return audio_error(SCE_AUDIO_ERROR_NOT_RESERVED);
  if (format != PSP_AUDIO_FORMAT_STEREO && format != PSP_AUDIO_FORMAT_MONO)
    return audio_error(SCE_AUDIO_ERROR_INVALID_FORMAT);
  if (state->pending)
    return audio_error(SCE_AUDIO_ERROR_OUTPUT_BUSY);
  state->channels = format == PSP_AUDIO_FORMAT_MONO ? 1u : 2u;
  return 0;
}

int sceAudioChangeChannelVolume(int channel, int left_volume,
                                int right_volume)
{
  VitaMipsPspAudioChannel *state = reserved_channel(channel);
  if (!state)
    return audio_error(SCE_AUDIO_ERROR_NOT_RESERVED);
  if (!valid_volume(left_volume) || !valid_volume(right_volume))
    return audio_error(SCE_AUDIO_ERROR_INVALID_VOLUME);
  state->left_volume = left_volume;
  state->right_volume = right_volume;
  return 0;
}

int sceAudioSRCChReserve(int samplecount, int frequency, int channels)
{
  if (g_src.reserved)
    return audio_error(SCE_AUDIO_ERROR_OUTPUT_BUSY);
  if (samplecount < 1 || samplecount > (int)VITAMIPS_AUDIO_MAX_FRAMES)
    return audio_error(SCE_AUDIO_ERROR_INVALID_SIZE);
  if (!vitamips_audio_frequency_valid((uint32_t)frequency))
    return audio_error(SCE_AUDIO_ERROR_INVALID_FREQUENCY);
  if (channels != 2)
    return audio_error(SCE_AUDIO_ERROR_INVALID_FORMAT);
  g_src.frames = (uint32_t)samplecount;
  g_src.frequency = (uint32_t)frequency;
  g_src.reserved = 1;
  return 0;
}

int sceAudioSRCChRelease(void)
{
  if (!g_src.reserved)
    return audio_error(SCE_AUDIO_ERROR_NOT_RESERVED);
  memset(&g_src, 0, sizeof(g_src));
  return 0;
}

int sceAudioSRCOutputBlocking(int volume, void *buffer)
{
  int result;
  if (!g_src.reserved)
    return audio_error(SCE_AUDIO_ERROR_NOT_RESERVED);
  if (!valid_volume(volume))
    return audio_error(SCE_AUDIO_ERROR_INVALID_VOLUME);
  result = vitamips_audio_output(buffer, g_src.frames, 2u, (uint32_t)volume,
                                 g_src.frequency);
  if (result >= 0)
    sceKernelDelayThread((SceUInt)(((uint64_t)g_src.frames * 1000000u +
                                    g_src.frequency - 1u) /
                                   g_src.frequency));
  return result < 0 ? result : (int)g_src.frames;
}

int sceAudioOutput2Reserve(int samplecount)
{
  if (samplecount < 17 || samplecount > 4111)
    return audio_error(SCE_AUDIO_ERROR_INVALID_SIZE);
  return sceAudioSRCChReserve(samplecount, 44100, 2);
}

int sceAudioOutput2Release(void) { return sceAudioSRCChRelease(); }

int sceAudioOutput2ChangeLength(int samplecount)
{
  if (!g_src.reserved)
    return audio_error(SCE_AUDIO_ERROR_NOT_RESERVED);
  if (samplecount < 17 || samplecount > 4111)
    return audio_error(SCE_AUDIO_ERROR_INVALID_SIZE);
  g_src.frames = (uint32_t)samplecount;
  return 0;
}

int sceAudioOutput2OutputBlocking(int volume, void *buffer)
{
  return sceAudioSRCOutputBlocking(volume, buffer);
}

int sceAudioOutput2GetRestSample(void) { return 0; }
