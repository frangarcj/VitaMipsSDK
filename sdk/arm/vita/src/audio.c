#include <psp2/audioout.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include <stdlib.h>
#include <string.h>

#include <vitamips/audio.h>
#include <vitamips/arm/vita/audio.h>

#define VITAMIPS_VITA_AUDIO_FRAMES 64u
#define VITAMIPS_VITA_AUDIO_FREQUENCY 44100u
#define VITAMIPS_VITA_AUDIO_GAP_US 3000u /* Two output blocks of 64 frames. */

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

static int lock_queue(VitaMipsVitaAudio *audio)
{
  return sceKernelLockMutex(audio->mutex, 1, 0);
}

static void unlock_queue(VitaMipsVitaAudio *audio)
{
  sceKernelUnlockMutex(audio->mutex, 1);
}

static int audio_output(void *context, const int16_t *pcm, uint32_t frames,
                        uint32_t volume, uint32_t frequency)
{
  VitaMipsVitaAudio *audio = backend(context);
  int result = sceKernelWaitSema(audio->free_slots, 1, 0);
  if (result < 0) {
    audio->producer_errors++;
    return result;
  }
  result = lock_queue(audio);
  if (result >= 0) {
    result = vitamips_audio_queue_push(&audio->queue, pcm, frames, volume,
                                       frequency);
    unlock_queue(audio);
  }
  if (result < 0) {
    audio->producer_errors++;
    sceKernelSignalSema(audio->free_slots, 1);
    return result;
  }
  audio->queued_entries++;
  audio->queued_frames += frames;
  /* This is the result returned by Sony's 0x3E4 receiver. */
  result = sceKernelSignalSema(audio->queued, 1);
  if (result < 0)
    audio->producer_errors++;
  return result;
}

static int16_t scale_sample(int64_t sample, uint32_t volume)
{
  int64_t scaled = sample * volume / VITAMIPS_AUDIO_MAX_VOLUME;
  if (scaled > 32767)
    scaled = 32767;
  else if (scaled < -32768)
    scaled = -32768;
  return (int16_t)scaled;
}

static int output_native_block(VitaMipsVitaAudio *audio)
{
  uint64_t now = (uint64_t)sceKernelGetSystemTimeWide();
  if (!audio->next_output_time ||
      now > audio->next_output_time + 100000u) {
    audio->next_output_time = now;
    audio->output_time_remainder = 0;
  }
  if (now < audio->next_output_time) {
    SceUInt wait = (SceUInt)(audio->next_output_time - now);
    audio->pace_wait_us += wait;
    if (sceKernelDelayThread(wait) < 0)
      audio->pace_errors++;
  }
  audio->output_time_remainder +=
      VITAMIPS_VITA_AUDIO_FRAMES * 1000000u;
  audio->next_output_time +=
      audio->output_time_remainder / VITAMIPS_VITA_AUDIO_FREQUENCY;
  audio->output_time_remainder %= VITAMIPS_VITA_AUDIO_FREQUENCY;
  audio->native_blocks++;
  return sceAudioOutOutput(audio->port, audio->output);
}

static int emit_frame(VitaMipsVitaAudio *audio, int64_t left, int64_t right,
                      uint32_t volume)
{
  uint32_t offset = audio->output_fill * 2u;
  audio->output[offset] = scale_sample(left, volume);
  audio->output[offset + 1u] = scale_sample(right, volume);
  audio->output_fill++;
  if (audio->output_fill < VITAMIPS_VITA_AUDIO_FRAMES)
    return 0;
  audio->output_fill = 0;
  return output_native_block(audio);
}

static int flush_output(VitaMipsVitaAudio *audio)
{
  if (!audio->output_fill)
    return 0;
  memset(&audio->output[audio->output_fill * 2u], 0,
         (VITAMIPS_VITA_AUDIO_FRAMES - audio->output_fill) *
             VITAMIPS_AUDIO_FRAME_BYTES);
  audio->output_fill = 0;
  return output_native_block(audio);
}

static int process_entry(VitaMipsVitaAudio *audio,
                         const VitaMipsAudioQueueEntry *entry)
{
  uint64_t limit = (uint64_t)entry->frames << 32;
  uint64_t step = ((uint64_t)entry->frequency << 32) /
                  VITAMIPS_VITA_AUDIO_FREQUENCY;
  int result = 0;
  if (audio->source_frequency != entry->frequency) {
    result = flush_output(audio);
    audio->source_phase = 0;
    audio->source_frequency = entry->frequency;
  }
  while (result >= 0 && audio->source_phase < limit) {
    uint32_t source = (uint32_t)(audio->source_phase >> 32);
    uint32_t next = source + 1u < entry->frames ? source + 1u : source;
    uint32_t fraction = (uint32_t)audio->source_phase;
    int64_t left = entry->pcm[source * 2u];
    int64_t right = entry->pcm[source * 2u + 1u];
    left += ((int64_t)entry->pcm[next * 2u] - left) * fraction /
            0x100000000ll;
    right += ((int64_t)entry->pcm[next * 2u + 1u] - right) * fraction /
             0x100000000ll;
    result = emit_frame(audio, left, right, entry->volume);
    audio->source_phase += step;
  }
  audio->source_phase = audio->source_phase >= limit
                            ? audio->source_phase - limit : 0;
  return result;
}

static int audio_thread(SceSize argument_size, void *argument)
{
  VitaMipsVitaAudio *audio;
  (void)argument_size;
  memcpy(&audio, argument, sizeof(audio));
  for (;;) {
    const VitaMipsAudioQueueEntry *entry;
    int result = sceKernelPollSema(audio->queued, 1);
    if (result < 0) {
      /* Nothing to play: the port holds little, so a long wait is a gap the
         listener hears. Counted only once the stream has started. */
      SceUInt64 start = sceKernelGetProcessTimeWide();
      result = sceKernelWaitSema(audio->queued, 1, 0);
      if (audio->queued_entries > 0u &&
          sceKernelGetProcessTimeWide() - start > VITAMIPS_VITA_AUDIO_GAP_US)
        audio->gaps++;
    }
    if (result < 0) {
      audio->consumer_errors++;
      break;
    }
    if (lock_queue(audio) < 0)
      break;
    entry = vitamips_audio_queue_front(&audio->queue);
    if (!entry) {
      int running = audio->running;
      unlock_queue(audio);
      if (!running)
        break;
      continue;
    }
    unlock_queue(audio);
    result = process_entry(audio, entry);
    if (result < 0)
      audio->consumer_errors++;
    if (lock_queue(audio) < 0)
      break;
    vitamips_audio_queue_pop(&audio->queue);
    unlock_queue(audio);
    sceKernelSignalSema(audio->free_slots, 1);
  }
  flush_output(audio);
  return 0;
}

static void delete_objects(VitaMipsVitaAudio *audio)
{
  if (audio->thread >= 0)
    sceKernelDeleteThread(audio->thread);
  if (audio->mutex >= 0)
    sceKernelDeleteMutex(audio->mutex);
  if (audio->queued >= 0)
    sceKernelDeleteSema(audio->queued);
  if (audio->free_slots >= 0)
    sceKernelDeleteSema(audio->free_slots);
  audio->thread = audio->mutex = audio->queued = audio->free_slots = -1;
}

int vitamips_vita_audio_init(VitaMipsVitaAudio *audio,
                             VitaMipsVitaPlatform *platform)
{
  VitaMipsVitaAudio *argument;
  int volumes[2] = {VITAMIPS_AUDIO_MAX_VOLUME, VITAMIPS_AUDIO_MAX_VOLUME};
  int result;
  if (!audio || !platform)
    return -1;
  memset(audio, 0, sizeof(*audio));
  audio->platform = platform;
  audio->port = audio->thread = audio->queued = audio->free_slots = -1;
  audio->mutex = -1;
  audio->storage = malloc(VITAMIPS_AUDIO_QUEUE_CAPACITY *
                          VITAMIPS_AUDIO_MAX_FRAMES *
                          VITAMIPS_AUDIO_FRAME_BYTES);
  if (!audio->storage)
    return -1;
  vitamips_audio_queue_init(&audio->queue, audio->storage,
                            VITAMIPS_AUDIO_MAX_FRAMES);
  audio->port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM,
                                    VITAMIPS_VITA_AUDIO_FRAMES,
                                    VITAMIPS_VITA_AUDIO_FREQUENCY,
                                    SCE_AUDIO_OUT_MODE_STEREO);
  if (audio->port < 0) {
    result = audio->port;
    goto fail;
  }
  result = sceAudioOutSetVolume(
      audio->port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH,
      volumes);
  if (result < 0)
    goto fail;
  audio->queued = sceKernelCreateSema("VitaMipsAudioQueued", 0, 0,
                                     VITAMIPS_AUDIO_QUEUE_CAPACITY + 1u, 0);
  if (audio->queued < 0) {
    result = audio->queued;
    goto fail;
  }
  audio->free_slots = sceKernelCreateSema(
      "VitaMipsAudioFree", 0, VITAMIPS_AUDIO_QUEUE_CAPACITY,
      VITAMIPS_AUDIO_QUEUE_CAPACITY, 0);
  if (audio->free_slots < 0) {
    result = audio->free_slots;
    goto fail;
  }
  audio->mutex = sceKernelCreateMutex("VitaMipsAudioQueue", 0, 0, 0);
  if (audio->mutex < 0) {
    result = audio->mutex;
    goto fail;
  }
  audio->thread = sceKernelCreateThread("VitaMipsAudio", audio_thread,
                                        0x10000100, 0x10000, 0, 0, 0);
  if (audio->thread < 0) {
    result = audio->thread;
    goto fail;
  }
  audio->running = 1;
  argument = audio;
  result = sceKernelStartThread(audio->thread, sizeof(argument), &argument);
  if (result < 0)
    goto fail;
  audio->service.map_mips = map_mips;
  audio->service.prepare_input = prepare_input;
  audio->service.ops.output = audio_output;
  audio->service.backend_context = audio;
  return 0;

fail:
  audio->running = 0;
  delete_objects(audio);
  if (audio->port >= 0)
    sceAudioOutReleasePort(audio->port);
  audio->port = -1;
  free(audio->storage);
  audio->storage = 0;
  return result;
}

void vitamips_vita_audio_finish(VitaMipsVitaAudio *audio)
{
  if (!audio)
    return;
  audio->running = 0;
  if (audio->queued >= 0)
    sceKernelSignalSema(audio->queued, 1);
  if (audio->thread >= 0)
    sceKernelWaitThreadEnd(audio->thread, 0, 0);
  sceClibPrintf("[VitaMips] audio native: queued=%u/%llu blocks=%u gaps=%u "
                "wait_us=%llu errors=%u/%u/%u\n",
                audio->queued_entries,
                (unsigned long long)audio->queued_frames,
                audio->native_blocks, audio->gaps,
                (unsigned long long)audio->pace_wait_us,
                audio->pace_errors, audio->producer_errors,
                audio->consumer_errors);
  delete_objects(audio);
  if (audio->port >= 0) {
    sceAudioOutOutput(audio->port, 0);
    sceAudioOutReleasePort(audio->port);
  }
  audio->port = -1;
  free(audio->storage);
  audio->storage = 0;
}
