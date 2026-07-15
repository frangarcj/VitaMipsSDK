#ifndef VITAMIPS_MIPS_AUDIO_H
#define VITAMIPS_MIPS_AUDIO_H

#include <stdint.h>

int vitamips_audio_output(const int16_t *pcm, uint32_t frames,
                          uint32_t channels, uint32_t volume,
                          uint32_t frequency);

uint32_t vitamips_audio_mixer_error_count(void);
int vitamips_audio_mixer_last_error(void);
uint32_t vitamips_audio_mixer_last_frames(void);

#endif
