#include <psp2/compat.h>

#include <vitamips/arm/vita/controller.h>

int vitamips_vita_controller_publish(const VitaMipsInputData *input)
{
  SceCtrlDataPsp pad;
  if (!input)
    return -1;
  pad.TimeStamp = input->timestamp;
  pad.Buttons = input->buttons;
  pad.Lx = input->lx;
  pad.Ly = input->ly;
  pad.Rx = input->rx;
  pad.Ry = input->ry;
  pad.Rsrv[0] = input->reserved[0];
  pad.Rsrv[1] = input->reserved[1];
  pad.Rsrv[2] = input->reserved[2];
  pad.Rsrv[3] = input->reserved[3];
  return sceCompatWriteSharedCtrl(&pad);
}
