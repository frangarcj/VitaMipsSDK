#include <pspdebug.h>
#include <pspdisplay.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>

#include <vitamips/echo.h>
#include <vitamips/mips/service.h>
#include <vitamips/service_registry.h>

PSP_MODULE_INFO("VitaMipsServiceEcho", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

int main(void)
{
  VitaMipsServiceDescriptor echo;
  VitaMipsServiceDescriptor unknown;
  int negotiate_result;
  int reject_result;
  int calls_ok = 0;
  int index;
  int pass;

  /* stdout is intentionally log-only in VitaMips.  Initialise the debug
     framebuffer explicitly so this display sample never scans out stale
     eDRAM contents that can look like a bad stride. */
  pspDebugScreenInit();
  pspDebugScreenPrintf("VitaMips negotiated service test\n");
  pspDebugScreenPrintf("display: 480x272, stride=512, format=8888\n");
  pspDebugScreenPrintf("| left edge                              right edge |\n");
  negotiate_result = vitamips_service_negotiate(
      VITAMIPS_SERVICE_ECHO, VITAMIPS_ECHO_ABI, VITAMIPS_ECHO_CAP_MIX,
      &echo);
  /* Discovery of a nonexistent service must fail with a status, not
     hang or invent a descriptor. */
  reject_result = vitamips_service_negotiate(
      VITAMIPS_SERVICE_ID_LIMIT + 3u, VITAMIPS_ECHO_ABI, 0, &unknown);

  if (negotiate_result == 0) {
    for (index = 0; index < 8; index++) {
      uint64_t args[3];
      uint64_t response = 0;
      args[0] = 0x1111111111111111ull * (uint64_t)(index + 1);
      args[1] = 0x0101010101010101ull ^ ((uint64_t)index << 32);
      args[2] = 0xfedcba9876543210ull + (uint64_t)index;
      if (vitamips_service_rpc(&echo, VITAMIPS_ECHO_COMMAND_MIX, args, 3u,
                               &response) == 0 &&
          response == vitamips_echo_expected(args[0], args[1], args[2]))
        calls_ok++;
    }
  }

  pass = negotiate_result == 0 &&
         echo.service_id == VITAMIPS_SERVICE_ECHO &&
         echo.command_base == VITAMIPS_ECHO_COMMAND_BASE &&
         echo.capabilities == VITAMIPS_ECHO_CAP_MIX &&
         echo.transport == VITAMIPS_TRANSPORT_RPC &&
         echo.dynamic == 1 &&
         reject_result == (int)VITAMIPS_NEGOTIATE_UNKNOWN_SERVICE &&
         calls_ok == 8;
  pspDebugScreenPrintf("service echo mode=%u channel=%u base=%x abi=%x "
                       "calls=%d/8 reject=%d %s\n",
                       (unsigned)echo.mode, (unsigned)echo.channel,
                       (unsigned)echo.command_base,
                       (unsigned)echo.abi_version, calls_ok, reject_result,
                       pass ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
