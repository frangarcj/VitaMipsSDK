#include <pspaudiolib.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <math.h>
#include <stdint.h>

#include <vitamips/mips/audio.h>

PSP_MODULE_INFO("VitaMipsAudible", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define PHASE_CALLBACKS 64u

typedef struct Tone {
  float phase;
  float step;
  volatile uint32_t callbacks;
} Tone;

static void render_tone(void *buffer, unsigned int frames, void *data)
{
  Tone *tone = data;
  int16_t *pcm = buffer;
  unsigned int frame;
  for (frame = 0; frame < frames; frame++) {
    int16_t sample = (int16_t)(sinf(tone->phase) * 12000.0f);
    pcm[frame * 2u] = sample;
    pcm[frame * 2u + 1u] = sample;
    tone->phase += tone->step;
    if (tone->phase >= 6.283185307f)
      tone->phase -= 6.283185307f;
  }
  tone->callbacks++;
}

static void wait_callbacks(const Tone *tone, uint32_t target)
{
  unsigned int watchdog;
  for (watchdog = 0; tone->callbacks < target && watchdog < 600u; watchdog++)
    sceDisplayWaitVblankStart();
}

int main(void)
{
  Tone left = {0.0f, 6.283185307f * 440.0f / 44100.0f, 0};
  Tone right = {0.0f, 6.283185307f * 660.0f / 44100.0f, 0};
  int init_result;
  int pass;

  pspDebugScreenInit();
  pspDebugScreenPrintf("VitaMips audible stereo test (~4.5 seconds)\n");
  init_result = pspAudioInit();
  if (init_result < 0) {
    pspDebugScreenPrintf("audio init failed: %d\n", init_result);
    sceKernelExitGame();
    return 1;
  }
  pspAudioSetChannelCallback(0, render_tone, &left);
  pspAudioSetChannelCallback(1, render_tone, &right);

  pspDebugScreenPrintf("1/3: 440 Hz LEFT\n");
  pspAudioSetVolume(0, PSP_VOLUME_MAX, 0);
  pspAudioSetVolume(1, 0, 0);
  wait_callbacks(&left, left.callbacks + PHASE_CALLBACKS);

  pspDebugScreenPrintf("2/3: 660 Hz RIGHT\n");
  pspAudioSetVolume(0, 0, 0);
  pspAudioSetVolume(1, 0, PSP_VOLUME_MAX);
  wait_callbacks(&left, left.callbacks + PHASE_CALLBACKS);

  pspDebugScreenPrintf("3/3: BOTH channels\n");
  pspAudioSetVolume(0, PSP_VOLUME_MAX, 0);
  pspAudioSetVolume(1, 0, PSP_VOLUME_MAX);
  wait_callbacks(&left, left.callbacks + PHASE_CALLBACKS);

  pspAudioEnd();
  pass = left.callbacks >= PHASE_CALLBACKS * 3u &&
         right.callbacks >= PHASE_CALLBACKS * 3u &&
         vitamips_audio_mixer_error_count() == 0u;
  pspDebugScreenPrintf("callbacks=%lu/%lu errors=%lu/%d/%lu "
                       "audible audio %s\n",
                       (unsigned long)left.callbacks,
                       (unsigned long)right.callbacks,
                       (unsigned long)vitamips_audio_mixer_error_count(),
                       vitamips_audio_mixer_last_error(),
                       (unsigned long)vitamips_audio_mixer_last_frames(),
                       pass ? "PASS" : "FAIL");
  sceKernelExitGame();
  return pass ? 0 : 1;
}
