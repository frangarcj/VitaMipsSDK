#include <vitamips/arm/services/input.h>

/* Vita and PSP share most public button values. The shoulder buttons are the
   important exception for a PSP application: physical Vita L1/R1 become the
   PSP L/R triggers. Keep this mapping explicit instead of depending on ABI
   coincidence. */
#define VITA_SELECT   0x000001u
#define VITA_L3       0x000002u
#define VITA_R3       0x000004u
#define VITA_START    0x000008u
#define VITA_UP       0x000010u
#define VITA_RIGHT    0x000020u
#define VITA_DOWN     0x000040u
#define VITA_LEFT     0x000080u
#define VITA_LTRIGGER 0x000100u
#define VITA_RTRIGGER 0x000200u
#define VITA_L1       0x000400u
#define VITA_R1       0x000800u
#define VITA_TRIANGLE 0x001000u
#define VITA_CIRCLE   0x002000u
#define VITA_CROSS    0x004000u
#define VITA_SQUARE   0x008000u

#define PSP_SELECT    0x000001u
#define PSP_L3        0x000002u
#define PSP_R3        0x000004u
#define PSP_START     0x000008u
#define PSP_UP        0x000010u
#define PSP_RIGHT     0x000020u
#define PSP_DOWN      0x000040u
#define PSP_LEFT      0x000080u
#define PSP_L         0x000100u
#define PSP_R         0x000200u
#define PSP_TRIANGLE  0x001000u
#define PSP_CIRCLE    0x002000u
#define PSP_CROSS     0x004000u
#define PSP_SQUARE    0x008000u

uint32_t vitamips_arm_input_map_buttons(uint32_t vita_buttons)
{
  uint32_t psp_buttons = 0;
#define MAP(vita, psp) do { if (vita_buttons & (vita)) psp_buttons |= (psp); } while (0)
  MAP(VITA_SELECT, PSP_SELECT);
  MAP(VITA_L3, PSP_L3);
  MAP(VITA_R3, PSP_R3);
  MAP(VITA_START, PSP_START);
  MAP(VITA_UP, PSP_UP);
  MAP(VITA_RIGHT, PSP_RIGHT);
  MAP(VITA_DOWN, PSP_DOWN);
  MAP(VITA_LEFT, PSP_LEFT);
  /* Physical Vita handhelds report the shoulders as LTRIGGER/RTRIGGER;
     DS4 pads on PSTV report L1/R1. Both become the PSP triggers. */
  MAP(VITA_LTRIGGER, PSP_L);
  MAP(VITA_RTRIGGER, PSP_R);
  MAP(VITA_L1, PSP_L);
  MAP(VITA_R1, PSP_R);
  MAP(VITA_TRIANGLE, PSP_TRIANGLE);
  MAP(VITA_CIRCLE, PSP_CIRCLE);
  MAP(VITA_CROSS, PSP_CROSS);
  MAP(VITA_SQUARE, PSP_SQUARE);
#undef MAP
  return psp_buttons;
}

void vitamips_arm_input_translate(VitaMipsInputData *output,
                                  uint64_t timestamp, uint32_t vita_buttons,
                                  uint8_t lx, uint8_t ly,
                                  uint8_t rx, uint8_t ry)
{
  output->timestamp = (uint32_t)timestamp;
  output->buttons = vitamips_arm_input_map_buttons(vita_buttons);
  output->lx = lx;
  output->ly = ly;
  output->rx = rx;
  output->ry = ry;
  output->reserved[0] = 0;
  output->reserved[1] = 0;
  output->reserved[2] = 0;
  output->reserved[3] = 0;
}
