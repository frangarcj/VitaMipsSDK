#include <vitamips/arm/services/echo.h>

int vitamips_arm_echo_handle(void *context,
                             const VitaMipsKermitRequest *request,
                             uint64_t *response)
{
  VitaMipsArmEchoService *service = context;
  if (!service || !request || !response)
    return -1;
  *response = UINT64_MAX;
  if (request->command !=
      VITAMIPS_ECHO_COMMAND_BASE + VITAMIPS_ECHO_COMMAND_MIX)
    return 0;
  *response = vitamips_echo_expected(request->args[0], request->args[1],
                                     request->args[2]);
  service->calls++;
  return 0;
}
