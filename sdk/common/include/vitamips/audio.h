#ifndef VITAMIPS_AUDIO_H
#define VITAMIPS_AUDIO_H

#include <stdint.h>

#define VITAMIPS_AUDIO_OUT_MODE       5u
#define VITAMIPS_AUDIO_OUT_CHANNEL    1u

#define VITAMIPS_AUDIO_REGISTER       0x3DFu
#define VITAMIPS_AUDIO_GET_STATE      0x3E0u
#define VITAMIPS_AUDIO_STOP           0x3E1u
#define VITAMIPS_AUDIO_START          0x3E2u
#define VITAMIPS_AUDIO_GET_REST       0x3E3u
#define VITAMIPS_AUDIO_OUTPUT         0x3E4u

#define VITAMIPS_AUDIO_FRAME_BYTES    4u
#define VITAMIPS_AUDIO_MIN_FRAMES     64u
#define VITAMIPS_AUDIO_MAX_FRAMES     65472u
#define VITAMIPS_AUDIO_MAX_VOLUME     0x8000u
#define VITAMIPS_AUDIO_CONTROL_BYTES  0x100u

static inline int vitamips_audio_frequency_valid(uint32_t frequency)
{
  switch (frequency) {
  case 8000u:
  case 11025u:
  case 12000u:
  case 16000u:
  case 22050u:
  case 24000u:
  case 32000u:
  case 44100u:
  case 48000u:
    return 1;
  default:
    return 0;
  }
}

#endif
