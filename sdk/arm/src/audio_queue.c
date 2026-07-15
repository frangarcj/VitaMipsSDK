#include <string.h>

#include <vitamips/arm/audio_queue.h>

void vitamips_audio_queue_init(VitaMipsAudioQueue *queue, int16_t *storage,
                               uint32_t slot_frames)
{
  uint32_t index;
  memset(queue, 0, sizeof(*queue));
  queue->storage = storage;
  queue->slot_frames = slot_frames;
  for (index = 0; index < VITAMIPS_AUDIO_QUEUE_CAPACITY; index++)
    queue->entries[index].pcm = storage + index * slot_frames * 2u;
}

int vitamips_audio_queue_push(VitaMipsAudioQueue *queue, const int16_t *pcm,
                              uint32_t frames, uint32_t volume,
                              uint32_t frequency)
{
  VitaMipsAudioQueueEntry *entry;
  if (!queue || !queue->storage || !pcm || frames > queue->slot_frames ||
      queue->count >= VITAMIPS_AUDIO_QUEUE_CAPACITY)
    return -1;
  entry = &queue->entries[queue->write_index];
  memcpy(entry->pcm, pcm, frames * 2u * sizeof(*pcm));
  entry->frames = frames;
  entry->volume = volume;
  entry->frequency = frequency;
  queue->write_index =
      (queue->write_index + 1u) % VITAMIPS_AUDIO_QUEUE_CAPACITY;
  queue->count++;
  return 0;
}

const VitaMipsAudioQueueEntry *vitamips_audio_queue_front(
    const VitaMipsAudioQueue *queue)
{
  return queue && queue->count ? &queue->entries[queue->read_index] : 0;
}

int vitamips_audio_queue_pop(VitaMipsAudioQueue *queue)
{
  if (!queue || !queue->count)
    return -1;
  queue->read_index =
      (queue->read_index + 1u) % VITAMIPS_AUDIO_QUEUE_CAPACITY;
  queue->count--;
  return 0;
}
