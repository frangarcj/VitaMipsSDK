#include <pspctrl.h>

#include <stdint.h>

#include <vitamips/input.h>

#define PSP_ERROR_INVALID_SIZE  ((int)0x80000104u)
#define PSP_ERROR_INVALID_MODE  ((int)0x80000107u)
#define PSP_ERROR_INVALID_VALUE ((int)0x800001feu)

static int g_sampling_mode = PSP_CTRL_MODE_DIGITAL;
static int g_sampling_cycle;
static uint32_t g_last_read_timestamp;

static uint32_t read_scecompat_sample(VitaMipsInputData *input)
{
  const volatile VitaMipsInputData *mailbox =
      (const volatile VitaMipsInputData *)VITAMIPS_PSP_CTRL_SAMPLE_ADDR;
  const volatile uint32_t *commit =
      (const volatile uint32_t *)VITAMIPS_PSP_CTRL_COMMIT_ADDR;
  uint32_t expected;

  /* This is the same ordering used by kermit_ctrl.prx: snapshot the commit
     word, copy the 16-byte mailbox, then accept only a matching timestamp. */
  do {
    expected = *commit;
    __asm__ volatile("" ::: "memory");
    input->timestamp = mailbox->timestamp;
    input->buttons = mailbox->buttons;
    input->lx = mailbox->lx;
    input->ly = mailbox->ly;
    input->rx = mailbox->rx;
    input->ry = mailbox->ry;
    __asm__ volatile("" ::: "memory");
  } while (input->timestamp != expected);
  return expected;
}

static int copy_latest(SceCtrlData *pad_data, int count, int wait_for_update)
{
  VitaMipsInputData input;
  uint32_t timestamp;
  if (!pad_data)
    return PSP_ERROR_INVALID_VALUE;
  if (count <= 0 || count > 64)
    return PSP_ERROR_INVALID_SIZE;
  do {
    timestamp = read_scecompat_sample(&input);
  } while (wait_for_update && timestamp == g_last_read_timestamp);
  if (wait_for_update)
    g_last_read_timestamp = timestamp;
  pad_data->TimeStamp = input.timestamp;
  pad_data->Buttons = input.buttons;
  if (g_sampling_mode == PSP_CTRL_MODE_ANALOG) {
    pad_data->Lx = input.lx;
    pad_data->Ly = input.ly;
    pad_data->Rx = input.rx;
    pad_data->Ry = input.ry;
  } else {
    pad_data->Lx = VITAMIPS_INPUT_ANALOG_CENTER;
    pad_data->Ly = VITAMIPS_INPUT_ANALOG_CENTER;
    pad_data->Rx = VITAMIPS_INPUT_ANALOG_CENTER;
    pad_data->Ry = VITAMIPS_INPUT_ANALOG_CENTER;
  }
  pad_data->Reserved[0] = 0;
  pad_data->Reserved[1] = 0;
  pad_data->Reserved[2] = 0;
  pad_data->Reserved[3] = 0;
  return 1;
}

int sceCtrlSetSamplingCycle(int cycle)
{
  int previous = g_sampling_cycle;
  if (cycle != 0 && (cycle < (int)VITAMIPS_INPUT_MIN_CYCLE_US ||
                     cycle > (int)VITAMIPS_INPUT_MAX_CYCLE_US))
    return PSP_ERROR_INVALID_VALUE;
  g_sampling_cycle = cycle;
  return previous;
}

int sceCtrlSetSamplingMode(int mode)
{
  int previous = g_sampling_mode;
  if (mode != PSP_CTRL_MODE_DIGITAL && mode != PSP_CTRL_MODE_ANALOG)
    return PSP_ERROR_INVALID_MODE;
  g_sampling_mode = mode;
  return previous;
}

int sceCtrlPeekBufferPositive(SceCtrlData *pad_data, int count)
{
  return copy_latest(pad_data, count, 0);
}

int sceCtrlReadBufferPositive(SceCtrlData *pad_data, int count)
{
  return copy_latest(pad_data, count, 1);
}
