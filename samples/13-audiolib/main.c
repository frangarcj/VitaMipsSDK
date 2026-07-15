#include <pspaudiolib.h>
#include <pspaudio.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <math.h>
#include <stdint.h>

PSP_MODULE_INFO("VitaMipsAudioLib", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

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
    if (tone->phase > 6.283185307f)
      tone->phase -= 6.283185307f;
  }
  tone->callbacks++;
}

int main(void)
{
  static int16_t source_pcm[257u * 2u];
  Tone left = {0.0f, 6.283185307f * 440.0f / 44100.0f, 0};
  Tone right = {0.0f, 6.283185307f * 660.0f / 44100.0f, 0};
  unsigned int vblanks;
  int init_result;
  int src_reserve = -1;
  int src_output = -1;
  int src_release = -1;
  int output2_reserve = -1;
  int output2_change = -1;
  int output2_output = -1;
  int output2_release = -1;
  int pass;

  pspDebugScreenInit();
  pspDebugScreenPrintf("VitaMips PSPSDK pspaudiolib callbacks\n");
  init_result = pspAudioInit();
  if (init_result == 0) {
    pspAudioSetVolume(0, PSP_VOLUME_MAX, 0);
    pspAudioSetVolume(1, 0, PSP_VOLUME_MAX);
    pspAudioSetChannelCallback(0, render_tone, &left);
    pspAudioSetChannelCallback(1, render_tone, &right);
  }
  for (vblanks = 0; init_result == 0 && vblanks < 120u; vblanks++) {
    if (left.callbacks >= 4u && right.callbacks >= 4u)
      break;
    sceDisplayWaitVblankStart();
  }
  pass = init_result == 0 && left.callbacks >= 4u && right.callbacks >= 4u;
  pspDebugScreenPrintf("callbacks=%lu/%lu vblanks=%u %s\n",
                       (unsigned long)left.callbacks,
                       (unsigned long)right.callbacks, vblanks,
                       pass ? "OK" : "FAIL");
  if (init_result == 0)
    pspAudioEnd();
  src_reserve = sceAudioSRCChReserve(257, 22050, 2);
  if (src_reserve == 0) {
    src_output = sceAudioSRCOutputBlocking(PSP_AUDIO_VOLUME_MAX, source_pcm);
    src_release = sceAudioSRCChRelease();
  }
  output2_reserve = sceAudioOutput2Reserve(257);
  if (output2_reserve == 0) {
    output2_change = sceAudioOutput2ChangeLength(128);
    if (output2_change == 0)
      output2_output = sceAudioOutput2OutputBlocking(PSP_AUDIO_VOLUME_MAX,
                                                     source_pcm);
    output2_release = sceAudioOutput2Release();
  }
  pass = pass && src_reserve == 0 && src_output == 257 &&
         src_release == 0 && output2_reserve == 0 &&
         output2_change == 0 && output2_output == 128 &&
         output2_release == 0;
  pspDebugScreenPrintf("src=%d/%d/%d output2=%d/%d/%d/%d %s\n",
                       src_reserve, src_output, src_release,
                       output2_reserve, output2_change, output2_output,
                       output2_release, pass ? "PASS" : "FAIL");
  sceKernelExitGame();
  return pass ? 0 : 1;
}
