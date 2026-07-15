#ifndef VITAMIPS_ARM_VITA_AUDIO_H
#define VITAMIPS_ARM_VITA_AUDIO_H

#include <vitamips/arm/services/audio.h>
#include <vitamips/arm/vita/platform.h>

typedef struct VitaMipsVitaAudio {
  VitaMipsVitaPlatform *platform;
  int port;
  uint32_t frames;
  uint32_t frequency;
  VitaMipsArmAudioService service;
} VitaMipsVitaAudio;

int vitamips_vita_audio_init(VitaMipsVitaAudio *audio,
                             VitaMipsVitaPlatform *platform);
void vitamips_vita_audio_finish(VitaMipsVitaAudio *audio);

#endif
