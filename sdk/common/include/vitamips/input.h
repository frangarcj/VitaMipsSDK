#ifndef VITAMIPS_INPUT_H
#define VITAMIPS_INPUT_H

#include <stdint.h>

#define VITAMIPS_INPUT_ANALOG_CENTER 128u
#define VITAMIPS_INPUT_DEFAULT_CYCLE_US 16667u
#define VITAMIPS_INPUT_MIN_CYCLE_US 5555u
#define VITAMIPS_INPUT_MAX_CYCLE_US 20000u

typedef struct VitaMipsInputData {
  uint32_t timestamp;
  uint32_t buttons;
  uint8_t lx;
  uint8_t ly;
  uint8_t rx;
  uint8_t ry;
} VitaMipsInputData;

typedef struct VitaMipsInputSnapshot {
  volatile uint32_t sequence;
  volatile VitaMipsInputData data;
} VitaMipsInputSnapshot;

static inline void vitamips_input_barrier(void)
{
#if defined(__GNUC__) || defined(__clang__)
  __sync_synchronize();
#endif
}

static inline void
vitamips_input_publish(volatile VitaMipsInputSnapshot *snapshot,
                       const VitaMipsInputData *data)
{
  uint32_t sequence = snapshot->sequence;
  snapshot->sequence = sequence + 1u;
  vitamips_input_barrier();
  snapshot->data.timestamp = data->timestamp;
  snapshot->data.buttons = data->buttons;
  snapshot->data.lx = data->lx;
  snapshot->data.ly = data->ly;
  snapshot->data.rx = data->rx;
  snapshot->data.ry = data->ry;
  vitamips_input_barrier();
  snapshot->sequence = sequence + 2u;
}

static inline uint32_t
vitamips_input_read(const volatile VitaMipsInputSnapshot *snapshot,
                    VitaMipsInputData *data)
{
  uint32_t before;
  uint32_t after;
  do {
    before = snapshot->sequence;
    if (before & 1u)
      continue;
    vitamips_input_barrier();
    data->timestamp = snapshot->data.timestamp;
    data->buttons = snapshot->data.buttons;
    data->lx = snapshot->data.lx;
    data->ly = snapshot->data.ly;
    data->rx = snapshot->data.rx;
    data->ry = snapshot->data.ry;
    vitamips_input_barrier();
    after = snapshot->sequence;
  } while (before != after || (after & 1u));
  return after;
}

#endif
