#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/arm/dispatcher.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

int main(void)
{
  VitaMipsArmDispatcher dispatcher;
  VitaMipsKermitRequest request;
  uint64_t response = 0;
  int channel;

  vitamips_arm_dispatcher_init(&dispatcher);
  memset(&request, 0, sizeof(request));
  request.command = VITAMIPS_RPC_EXTRA_DRAW;
  request.args[0] = (uint64_t)7u << 32;

  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, 0, &request, &response) ==
        VITAMIPS_DISPATCH_NEW);
  CHECK(response == ((uint64_t)1u << 32));
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, 0, &request, &response) ==
        VITAMIPS_DISPATCH_DUPLICATE);
  CHECK(response == ((uint64_t)1u << 32));

  request.args[0] = (uint64_t)8u << 32;
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, 0, &request, &response) ==
        VITAMIPS_DISPATCH_NEW);
  CHECK(response == ((uint64_t)2u << 32));
  for (channel = 1; channel < (int)VITAMIPS_NUM_CHANNELS; channel++) {
    CHECK(vitamips_arm_dispatcher_accept(&dispatcher, channel, &request,
                                         &response) == VITAMIPS_DISPATCH_NEW);
    CHECK(response == ((uint64_t)1u << 32));
  }

  request.command = 0;
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, 0, &request, &response) ==
        VITAMIPS_DISPATCH_EMPTY);
  CHECK(response == ((uint64_t)2u << 32));
  request.command = 0xdeadu;
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, 0, &request, &response) ==
        VITAMIPS_DISPATCH_INVALID);
  CHECK(response == UINT64_MAX);
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, 3, &request, &response) ==
        VITAMIPS_DISPATCH_INVALID);
  CHECK(response == UINT64_MAX);

  puts("ok: ARM dispatcher state machine");
  return 0;
}
