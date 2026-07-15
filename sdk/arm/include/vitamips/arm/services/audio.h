#ifndef VITAMIPS_ARM_SERVICES_AUDIO_H
#define VITAMIPS_ARM_SERVICES_AUDIO_H

#include <stdint.h>

#include <vitamips/arm/service.h>

typedef struct VitaMipsArmAudioOps {
  int (*output)(void *context, const int16_t *pcm, uint32_t frames,
                uint32_t volume, uint32_t frequency);
} VitaMipsArmAudioOps;

typedef struct VitaMipsArmAudioService {
  void *(*map_mips)(void *context, uint32_t address, uint32_t size);
  void (*prepare_input)(void *context, void *address, uint32_t size);
  VitaMipsArmAudioOps ops;
  void *backend_context;
} VitaMipsArmAudioService;

int vitamips_arm_audio_handle(void *context,
                              const VitaMipsKermitRequest *request,
                              uint64_t *response);

#endif
