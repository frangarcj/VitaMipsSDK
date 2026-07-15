#include <pspdebug.h>
#include <pspaudio.h>
#include <pspdisplay.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/mips/runtime.h>

PSP_MODULE_INFO("VitaMipsWavegen", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define SAMPLE_COUNT 512

typedef struct StereoSample {
  short left;
  short right;
} StereoSample;

static const float kPi = 3.1415926535897932f;
static const int kSampleRate = 44100;
static float g_frequency = 440.0f;
static float g_current_time;
static int g_function;

/* Kept equivalent to PSPSDK's audio/wavegen oscillator. */
static float current_function(float time)
{
  double whole;
  float phase = (float)modf(time / (2.0f * kPi), &whole);

  switch (g_function) {
  case 0:
    return sinf(time);
  case 1:
    return phase < 0.5f ? -0.2f : 0.2f;
  case 2:
    return phase < 0.5f ? phase * 2.0f - 0.5f
                        : 0.5f - (phase - 0.5f) * 2.0f;
  default:
    return 0.0f;
  }
}

static void render_audio(StereoSample *buffer, unsigned int length)
{
  const float sample_length = 1.0f / (float)kSampleRate;
  const float scale = SHRT_MAX - 1.0f;
  static float previous_frequency = 440.0f;
  unsigned int index;

  if (g_frequency != previous_frequency)
    g_current_time *= previous_frequency / g_frequency;
  for (index = 0; index < length; index++) {
    short sample = (short)(scale * current_function(
        2.0f * kPi * g_frequency * g_current_time));
    buffer[index].left = sample;
    buffer[index].right = sample;
    g_current_time += sample_length;
  }
  if (g_current_time * g_frequency > 1.0f) {
    double whole;
    g_current_time = (float)modf(g_current_time * g_frequency, &whole) /
                     g_frequency;
  }
  previous_frequency = g_frequency;
}

int main(void)
{
  static StereoSample pcm[SAMPLE_COUNT];
  char formatted[64];
  double whole;
  double fraction;
  float sine;
  short minimum = SHRT_MAX;
  short maximum = SHRT_MIN;
  unsigned int index;
  int stereo = 1;
  int format_ok;
  int channel;
  int output_result = -1;
  int release_result = -1;
  int passed;
  volatile VitaMipsShared *shared = vitamips_mips_shared();

  shared->last_error = 110;
  pspDebugScreenInit();
  shared->last_error = 111;
  pspDebugScreenPrintf("VitaMips PSPSDK wavegen bring-up\n");
  memset(pcm, 0, sizeof(pcm));
  shared->last_error = 112;
  fraction = modf(2.75, &whole);
  sine = sinf(kPi * 0.5f);
  render_audio(pcm, SAMPLE_COUNT);
  shared->last_error = 113;

  for (index = 0; index < SAMPLE_COUNT; index++) {
    if (pcm[index].left != pcm[index].right)
      stereo = 0;
    if (pcm[index].left < minimum)
      minimum = pcm[index].left;
    if (pcm[index].left > maximum)
      maximum = pcm[index].left;
  }
  snprintf(formatted, sizeof(formatted), "%.2f %.2f %.2f",
           g_frequency, sine, fraction);
  format_ok = strcmp(formatted, "440.00 1.00 0.75") == 0;
  passed = whole == 2.0 && sine > 0.999f && sine < 1.001f &&
           fraction > 0.749 && fraction < 0.751 && stereo &&
           minimum < -30000 && maximum > 30000 && format_ok;

  pspDebugScreenPrintf("math: %s min=%d max=%d\n",
                       formatted, minimum, maximum);
  shared->last_error = 114;
  channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, SAMPLE_COUNT,
                              PSP_AUDIO_FORMAT_STEREO);
  if (channel >= 0) {
    for (index = 0; index < 64u; index++) {
      render_audio(pcm, SAMPLE_COUNT);
      output_result = sceAudioOutputBlocking(channel, PSP_AUDIO_VOLUME_MAX,
                                             pcm);
      if (output_result != SAMPLE_COUNT)
        break;
    }
    release_result = sceAudioChRelease(channel);
  }
  shared->last_error = 115;
  passed = passed && channel >= 0 && output_result == SAMPLE_COUNT &&
           release_result == 0;
  pspDebugScreenPrintf("audio: channel=%d output=%d release=%d\n",
                       channel, output_result, release_result);
  pspDebugScreenPrintf("wavegen audio %s\n", passed ? "PASS" : "FAIL");
  for (index = 0; index < 3u; index++)
    sceDisplayWaitVblankStart();
  sceKernelExitGame();
  return passed ? 0 : 1;
}
