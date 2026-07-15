/* PSPSDK pspaudiolib topology, adapted to VitaMips ThreadMan.
 * Original implementation is BSD-licensed by Adresd and Marcus R. Brown. */
#include <pspaudio.h>
#include <pspaudiolib.h>
#include <pspthreadman.h>

#include <string.h>

static int g_audio_ready;
static short g_audio_buffers[PSP_NUM_AUDIO_CHANNELS][2]
                            [PSP_NUM_AUDIO_SAMPLES][2]
    __attribute__((aligned(64)));
static psp_audio_channelinfo g_audio_status[PSP_NUM_AUDIO_CHANNELS];
static volatile int g_audio_terminate;

void pspAudioSetVolume(int channel, int left, int right)
{
  if (channel < 0 || channel >= PSP_NUM_AUDIO_CHANNELS)
    return;
  g_audio_status[channel].volumeleft = left;
  g_audio_status[channel].volumeright = right;
}

void pspAudioGetVolume(int channel, int *left, int *right)
{
  if (channel < 0 || channel >= PSP_NUM_AUDIO_CHANNELS)
    return;
  if (left)
    *left = g_audio_status[channel].volumeleft;
  if (right)
    *right = g_audio_status[channel].volumeright;
}

void pspAudioSetChannelCallback(int channel, pspAudioCallback_t callback,
                                void *data)
{
  volatile psp_audio_channelinfo *status;
  if (channel < 0 || channel >= PSP_NUM_AUDIO_CHANNELS)
    return;
  status = &g_audio_status[channel];
  status->callback = 0;
  status->pdata = data;
  status->callback = callback;
}

void pspAudioGetChannelCallback(int channel, pspAudioCallback_t *callback,
                                void **data)
{
  volatile psp_audio_channelinfo *status;
  if (channel < 0 || channel >= PSP_NUM_AUDIO_CHANNELS)
    return;
  status = &g_audio_status[channel];
  if (data)
    *data = status->pdata;
  if (callback)
    *callback = status->callback;
}

int pspAudioOutBlocking(unsigned int channel, unsigned int left,
                        unsigned int right, void *buffer)
{
  if (!g_audio_ready || channel >= PSP_NUM_AUDIO_CHANNELS)
    return -1;
  if (left > PSP_VOLUME_MAX)
    left = PSP_VOLUME_MAX;
  if (right > PSP_VOLUME_MAX)
    right = PSP_VOLUME_MAX;
  return sceAudioOutputPannedBlocking(g_audio_status[channel].handle,
                                      (int)left, (int)right, buffer);
}

static int audio_channel_thread(SceSize argument_size, void *argument)
{
  int buffer_index = 0;
  int channel = argument_size == sizeof(channel) ? *(int *)argument : -1;
  if (channel < 0 || channel >= PSP_NUM_AUDIO_CHANNELS)
    return -1;
  while (!g_audio_terminate) {
    void *buffer = g_audio_buffers[channel][buffer_index];
    pspAudioCallback_t callback = g_audio_status[channel].callback;
    if (callback)
      callback(buffer, PSP_NUM_AUDIO_SAMPLES, g_audio_status[channel].pdata);
    else
      memset(buffer, 0, PSP_NUM_AUDIO_SAMPLES * 2u * sizeof(short));
    if (pspAudioOutBlocking((unsigned int)channel,
                            (unsigned int)g_audio_status[channel].volumeleft,
                            (unsigned int)g_audio_status[channel].volumeright,
                            buffer) < 0)
      sceKernelDelayThread(1000);
    buffer_index ^= 1;
  }
  return 0;
}

int pspAudioInit(void)
{
  int channel;
  int failed = 0;
  char name[16] = "audiot0";
  if (g_audio_ready)
    return 0;
  g_audio_terminate = 0;
  for (channel = 0; channel < PSP_NUM_AUDIO_CHANNELS; channel++) {
    g_audio_status[channel].handle = -1;
    g_audio_status[channel].threadhandle = -1;
    g_audio_status[channel].volumeright = PSP_VOLUME_MAX;
    g_audio_status[channel].volumeleft = PSP_VOLUME_MAX;
    g_audio_status[channel].callback = 0;
    g_audio_status[channel].pdata = 0;
  }
  for (channel = 0; channel < PSP_NUM_AUDIO_CHANNELS; channel++) {
    g_audio_status[channel].handle = sceAudioChReserve(
        PSP_AUDIO_NEXT_CHANNEL, PSP_NUM_AUDIO_SAMPLES,
        PSP_AUDIO_FORMAT_STEREO);
    if (g_audio_status[channel].handle < 0)
      failed = 1;
  }
  if (failed)
    goto fail;
  g_audio_ready = 1;
  for (channel = 0; channel < PSP_NUM_AUDIO_CHANNELS; channel++) {
    name[6] = (char)('0' + channel);
    g_audio_status[channel].threadhandle = sceKernelCreateThread(
        name, audio_channel_thread, 0x12, 0x10000, 0, 0);
    if (g_audio_status[channel].threadhandle < 0 ||
        sceKernelStartThread(g_audio_status[channel].threadhandle,
                             sizeof(channel), &channel) < 0) {
      failed = 1;
      break;
    }
  }
  if (!failed)
    return 0;

fail:
  pspAudioEnd();
  return -1;
}

void pspAudioEndPre(void)
{
  g_audio_ready = 0;
  g_audio_terminate = 1;
}

void pspAudioEnd(void)
{
  int channel;
  pspAudioEndPre();
  for (channel = 0; channel < PSP_NUM_AUDIO_CHANNELS; channel++) {
    if (g_audio_status[channel].threadhandle >= 0) {
      sceKernelWaitThreadEnd(g_audio_status[channel].threadhandle, 0);
      sceKernelDeleteThread(g_audio_status[channel].threadhandle);
    }
    g_audio_status[channel].threadhandle = -1;
  }
  for (channel = 0; channel < PSP_NUM_AUDIO_CHANNELS; channel++) {
    if (g_audio_status[channel].handle >= 0)
      sceAudioChRelease(g_audio_status[channel].handle);
    g_audio_status[channel].handle = -1;
  }
}
