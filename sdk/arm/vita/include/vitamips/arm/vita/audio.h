#ifndef VITAMIPS_ARM_VITA_AUDIO_H
#define VITAMIPS_ARM_VITA_AUDIO_H

#include <psp2/kernel/threadmgr.h>

#include <vitamips/arm/audio_queue.h>
#include <vitamips/arm/services/audio.h>
#include <vitamips/arm/vita/platform.h>

typedef struct VitaMipsVitaAudio {
  VitaMipsVitaPlatform *platform;
  int port;
  SceUID thread;
  SceUID queued;
  SceUID free_slots;
  SceUID mutex;
  volatile int running;
  int16_t *storage;
  VitaMipsAudioQueue queue;
  uint64_t source_phase;
  uint32_t source_frequency;
  uint32_t output_fill;
  uint64_t next_output_time;
  uint64_t pace_wait_us;
  uint32_t output_time_remainder;
  uint32_t native_blocks;
  uint32_t gaps;
  uint32_t pace_errors;
  uint32_t queued_entries;
  uint64_t queued_frames;
  uint32_t producer_errors;
  uint32_t consumer_errors;
  int16_t output[64u * 2u] __attribute__((aligned(64)));
  VitaMipsArmAudioService service;
} VitaMipsVitaAudio;

int vitamips_vita_audio_init(VitaMipsVitaAudio *audio,
                             VitaMipsVitaPlatform *platform);
void vitamips_vita_audio_finish(VitaMipsVitaAudio *audio);

#endif
