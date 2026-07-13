#ifndef VITAMIPS_INPUT_H
#define VITAMIPS_INPUT_H

#include <stdint.h>

#define VITAMIPS_INPUT_ANALOG_CENTER 128u
#define VITAMIPS_INPUT_DEFAULT_CYCLE_US 16667u
#define VITAMIPS_INPUT_MIN_CYCLE_US 5555u
#define VITAMIPS_INPUT_MAX_CYCLE_US 20000u

/* SceCompat's dedicated controller mailbox in shared SRAM.  The first word
   of the 16-byte sample is mirrored at COMMIT after the remaining fields have
   been published.  This is the protocol consumed by Sony's kermit_ctrl.prx. */
#define VITAMIPS_PSP_CTRL_SAMPLE_ADDR 0xBFC00120u
#define VITAMIPS_PSP_CTRL_COMMIT_ADDR 0xBFC00140u

typedef struct VitaMipsInputData {
  uint32_t timestamp;
  uint32_t buttons;
  uint8_t lx;
  uint8_t ly;
  uint8_t rx;
  uint8_t ry;
  uint8_t reserved[4];
} VitaMipsInputData;

_Static_assert(sizeof(VitaMipsInputData) == 0x10,
               "SceCompat controller sample must be 16 bytes");

static inline int
vitamips_input_try_read_committed(const volatile uint32_t *commit,
                                  const volatile VitaMipsInputData *mailbox,
                                  VitaMipsInputData *output)
{
  uint32_t expected = *commit;
  __asm__ volatile("" ::: "memory");
  output->timestamp = mailbox->timestamp;
  output->buttons = mailbox->buttons;
  output->lx = mailbox->lx;
  output->ly = mailbox->ly;
  output->rx = mailbox->rx;
  output->ry = mailbox->ry;
  output->reserved[0] = mailbox->reserved[0];
  output->reserved[1] = mailbox->reserved[1];
  output->reserved[2] = mailbox->reserved[2];
  output->reserved[3] = mailbox->reserved[3];
  __asm__ volatile("" ::: "memory");
  return output->timestamp == expected;
}

#endif
