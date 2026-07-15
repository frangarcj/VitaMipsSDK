#include <psp2/audioout.h>

#include <string.h>

#include <vitamips/arm/vita/audio.h>

static VitaMipsVitaAudio *backend(void *context)
{
  return context;
}

static void *map_mips(void *context, uint32_t address, uint32_t size)
{
  VitaMipsVitaAudio *audio = backend(context);
  return vitamips_vita_map_mips(audio->platform, address, size);
}

static void prepare_input(void *context, void *address, uint32_t size)
{
  (void)context;
  vitamips_vita_cache_invalidate(address, size);
}

static int audio_output(void *context, const int16_t *pcm, uint32_t frames,
                        uint32_t volume, uint32_t frequency)
{
  VitaMipsVitaAudio *audio = backend(context);
  int volumes[2];
  int result;
  if (audio->port < 0) {
    audio->port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM,
                                      (int)frames, (int)frequency,
                                      SCE_AUDIO_OUT_MODE_STEREO);
    if (audio->port < 0)
      return audio->port;
    audio->frames = frames;
    audio->frequency = frequency;
  } else if (audio->frames != frames || audio->frequency != frequency) {
    result = sceAudioOutSetConfig(audio->port, frames, (int)frequency,
                                  SCE_AUDIO_OUT_MODE_STEREO);
    if (result < 0)
      return result;
    audio->frames = frames;
    audio->frequency = frequency;
  }
  volumes[0] = volumes[1] = (int)volume;
  result = sceAudioOutSetVolume(
      audio->port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH,
      volumes);
  result = result < 0 ? result : sceAudioOutOutput(audio->port, pcm);
  /* Sony returns the queue signal result for 0x3E4, not a frame count. */
  return result < 0 ? result : 0;
}

int vitamips_vita_audio_init(VitaMipsVitaAudio *audio,
                             VitaMipsVitaPlatform *platform)
{
  if (!audio || !platform)
    return -1;
  memset(audio, 0, sizeof(*audio));
  audio->platform = platform;
  audio->port = -1;
  audio->service.map_mips = map_mips;
  audio->service.prepare_input = prepare_input;
  audio->service.ops.output = audio_output;
  audio->service.backend_context = audio;
  return 0;
}

void vitamips_vita_audio_finish(VitaMipsVitaAudio *audio)
{
  if (!audio)
    return;
  if (audio->port >= 0) {
    sceAudioOutOutput(audio->port, 0);
    sceAudioOutReleasePort(audio->port);
  }
  audio->port = -1;
}
