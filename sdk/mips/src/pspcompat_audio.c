#include <pspaudio.h>

#include <stdint.h>

#include <vitamips/audio.h>
#include <vitamips/mips/audio.h>

typedef struct VitaMipsPspAudioChannel {
  uint32_t frames;
  uint32_t channels;
  int reserved;
} VitaMipsPspAudioChannel;

static VitaMipsPspAudioChannel g_channels[PSP_AUDIO_CHANNEL_MAX];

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

int sceAudioChReserve(int channel, int samplecount, int format)
{
  uint32_t index;
  if (samplecount < PSP_AUDIO_SAMPLE_MIN ||
      samplecount > PSP_AUDIO_SAMPLE_MAX || (samplecount & 63) != 0)
    return audio_error(SCE_AUDIO_ERROR_INVALID_SIZE);
  if (format != PSP_AUDIO_FORMAT_STEREO && format != PSP_AUDIO_FORMAT_MONO)
    return audio_error(SCE_AUDIO_ERROR_INVALID_FORMAT);
  if (channel == PSP_AUDIO_NEXT_CHANNEL) {
    for (index = 0; index < PSP_AUDIO_CHANNEL_MAX; index++)
      if (!g_channels[index].reserved) {
        channel = (int)index;
        break;
      }
    if (index == PSP_AUDIO_CHANNEL_MAX)
      return audio_error(SCE_AUDIO_ERROR_OUTPUT_BUSY);
  }
  if (channel < 0 || channel >= PSP_AUDIO_CHANNEL_MAX)
    return audio_error(SCE_AUDIO_ERROR_INVALID_CH);
  if (g_channels[channel].reserved)
    return audio_error(SCE_AUDIO_ERROR_OUTPUT_BUSY);
  g_channels[channel].frames = (uint32_t)samplecount;
  g_channels[channel].channels = format == PSP_AUDIO_FORMAT_MONO ? 1u : 2u;
  g_channels[channel].reserved = 1;
  return channel;
}

int sceAudioChRelease(int channel)
{
  VitaMipsPspAudioChannel *state = reserved_channel(channel);
  if (!state)
    return audio_error(channel < 0 || channel >= PSP_AUDIO_CHANNEL_MAX
                           ? SCE_AUDIO_ERROR_INVALID_CH
                           : SCE_AUDIO_ERROR_NOT_RESERVED);
  state->reserved = 0;
  return 0;
}

int sceAudioOutputBlocking(int channel, int volume, void *buffer)
{
  VitaMipsPspAudioChannel *state = reserved_channel(channel);
  int result;
  if (!state)
    return audio_error(channel < 0 || channel >= PSP_AUDIO_CHANNEL_MAX
                           ? SCE_AUDIO_ERROR_INVALID_CH
                           : SCE_AUDIO_ERROR_NOT_RESERVED);
  if (!buffer)
    return -22;
  if (volume < 0 || volume > PSP_AUDIO_VOLUME_MAX)
    return audio_error(SCE_AUDIO_ERROR_INVALID_VOLUME);
  result = vitamips_audio_output(buffer, state->frames, state->channels,
                                 (uint32_t)volume, 44100u);
  return result < 0 ? result : (int)state->frames;
}

int sceAudioGetChannelRestLength(int channel)
{
  return reserved_channel(channel)
             ? 0 : audio_error(channel < 0 || channel >= PSP_AUDIO_CHANNEL_MAX
                                   ? SCE_AUDIO_ERROR_INVALID_CH
                                   : SCE_AUDIO_ERROR_NOT_RESERVED);
}

int sceAudioGetChannelRestLen(int channel)
{
  return sceAudioGetChannelRestLength(channel);
}
