#ifndef VITAMIPS_ARM_AUDIO_QUEUE_H
#define VITAMIPS_ARM_AUDIO_QUEUE_H

#include <stdint.h>

#define VITAMIPS_AUDIO_QUEUE_CAPACITY 8u

typedef struct VitaMipsAudioQueueEntry {
  int16_t *pcm;
  uint32_t frames;
  uint32_t volume;
  uint32_t frequency;
} VitaMipsAudioQueueEntry;

typedef struct VitaMipsAudioQueue {
  VitaMipsAudioQueueEntry entries[VITAMIPS_AUDIO_QUEUE_CAPACITY];
  int16_t *storage;
  uint32_t slot_frames;
  uint32_t read_index;
  uint32_t write_index;
  uint32_t count;
} VitaMipsAudioQueue;

void vitamips_audio_queue_init(VitaMipsAudioQueue *queue, int16_t *storage,
                               uint32_t slot_frames);
int vitamips_audio_queue_push(VitaMipsAudioQueue *queue, const int16_t *pcm,
                              uint32_t frames, uint32_t volume,
                              uint32_t frequency);
const VitaMipsAudioQueueEntry *vitamips_audio_queue_front(
    const VitaMipsAudioQueue *queue);
int vitamips_audio_queue_pop(VitaMipsAudioQueue *queue);

#endif
