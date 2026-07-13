#include <pspctrl.h>

#include <stdint.h>

#include <vitamips/input.h>
#include <vitamips/mips/runtime.h>

#define PSP_ERROR_INVALID_SIZE  ((int)0x80000104u)
#define PSP_ERROR_INVALID_MODE  ((int)0x80000107u)
#define PSP_ERROR_INVALID_VALUE ((int)0x800001feu)

static int g_sampling_mode = PSP_CTRL_MODE_DIGITAL;
static uint32_t g_last_read_sequence;

static int copy_latest(SceCtrlData *pad_data, int count, int wait_for_update)
{
  volatile VitaMipsShared *shared = vitamips_mips_shared();
  VitaMipsInputData input;
  uint32_t sequence;
  if (!pad_data)
    return PSP_ERROR_INVALID_VALUE;
  if (count <= 0 || count >= 64)
    return PSP_ERROR_INVALID_SIZE;
  do {
    sequence = vitamips_input_read(&shared->input, &input);
  } while (wait_for_update && sequence == g_last_read_sequence);
  if (wait_for_update)
    g_last_read_sequence = sequence;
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
  volatile VitaMipsShared *shared = vitamips_mips_shared();
  uint32_t previous = shared->input_sampling_cycle;
  if (cycle != 0 && (cycle < (int)VITAMIPS_INPUT_MIN_CYCLE_US ||
                     cycle > (int)VITAMIPS_INPUT_MAX_CYCLE_US))
    return PSP_ERROR_INVALID_VALUE;
  shared->input_sampling_cycle = (uint32_t)cycle;
  vitamips_input_barrier();
  return (int)previous;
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
