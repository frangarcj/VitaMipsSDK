#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/arm/audio_queue.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

int main(void)
{
  VitaMipsAudioQueue queue;
  int16_t storage[VITAMIPS_AUDIO_QUEUE_CAPACITY * 64u * 2u];
  int16_t source[64u * 2u];
  const VitaMipsAudioQueueEntry *entry;
  uint32_t index;

  for (index = 0; index < 64u * 2u; index++)
    source[index] = (int16_t)(index * 3u);
  vitamips_audio_queue_init(&queue, storage, 64u);
  CHECK(vitamips_audio_queue_front(&queue) == 0);
  for (index = 0; index < VITAMIPS_AUDIO_QUEUE_CAPACITY; index++) {
    source[0] = (int16_t)index;
    CHECK(vitamips_audio_queue_push(&queue, source, 64u, index,
                                    44100u) == 0);
  }
  CHECK(vitamips_audio_queue_push(&queue, source, 64u, 0, 44100u) < 0);
  source[0] = 1234;
  for (index = 0; index < VITAMIPS_AUDIO_QUEUE_CAPACITY; index++) {
    entry = vitamips_audio_queue_front(&queue);
    CHECK(entry != 0 && entry->frames == 64u &&
          entry->volume == index && entry->frequency == 44100u);
    CHECK(entry->pcm[0] == (int16_t)index);
    CHECK(vitamips_audio_queue_pop(&queue) == 0);
  }
  CHECK(vitamips_audio_queue_front(&queue) == 0);
  CHECK(vitamips_audio_queue_pop(&queue) < 0);
  CHECK(vitamips_audio_queue_push(&queue, source, 65u, 0, 44100u) < 0);

  puts("ok: eight-entry audio queue owns PCM until consumer release");
  return 0;
}
