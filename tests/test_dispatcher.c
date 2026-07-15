#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/arm/dispatcher.h>
#include <vitamips/audio.h>
#include <vitamips/msfs.h>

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

  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, 15, 0, &request, &response) ==
        VITAMIPS_DISPATCH_NEW);
  CHECK(response == ((uint64_t)1u << 32));
  vitamips_arm_dispatcher_complete(&dispatcher, 15, 0, 0x12345678u);
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, 15, 0, &request, &response) ==
        VITAMIPS_DISPATCH_DUPLICATE);
  CHECK(response == 0x12345678u);

  request.args[0] = (uint64_t)8u << 32;
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, 15, 0, &request, &response) ==
        VITAMIPS_DISPATCH_NEW);
  CHECK(response == ((uint64_t)2u << 32));
  for (channel = 1; channel < (int)VITAMIPS_NUM_CHANNELS; channel++) {
    CHECK(vitamips_arm_dispatcher_accept(&dispatcher, 15, channel, &request,
                                         &response) == VITAMIPS_DISPATCH_NEW);
    CHECK(response == ((uint64_t)1u << 32));
  }

  request.command = 0;
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, 15, 0, &request, &response) ==
        VITAMIPS_DISPATCH_EMPTY);
  CHECK(response == ((uint64_t)2u << 32));
  request.command = 0xdeadu;
  request.args[0] = (uint64_t)9u << 32;
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, 15, 0, &request, &response) ==
        VITAMIPS_DISPATCH_NEW);
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, 15, 3, &request, &response) ==
        VITAMIPS_DISPATCH_INVALID);
  CHECK(response == UINT64_MAX);

  request.command = VITAMIPS_RPC_EXTRA_DRAW;
  request.args[0] = (uint64_t)8u << 32;
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, 14, 0, &request,
                                       &response) == VITAMIPS_DISPATCH_NEW);
  CHECK(response == ((uint64_t)1u << 32));

  /* Sony contracts do not carry VitaMips' private sequence field. Identical
     handles/paths must never suppress a real filesystem operation. */
  request.command = VITAMIPS_MSFS_CLOSE;
  request.args[0] = 7;
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, VITAMIPS_MSFS_MODE, 0,
                                       &request, &response) ==
        VITAMIPS_DISPATCH_NEW);

  request.command = VITAMIPS_AUDIO_OUTPUT;
  request.args[3] = 44100u;
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher,
                                       VITAMIPS_AUDIO_OUT_MODE,
                                       VITAMIPS_AUDIO_OUT_CHANNEL,
                                       &request, &response) ==
        VITAMIPS_DISPATCH_NEW);
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher,
                                       VITAMIPS_AUDIO_OUT_MODE,
                                       VITAMIPS_AUDIO_OUT_CHANNEL,
                                       &request, &response) ==
        VITAMIPS_DISPATCH_NEW);
  CHECK(vitamips_arm_dispatcher_accept(&dispatcher, VITAMIPS_MSFS_MODE, 0,
                                       &request, &response) ==
        VITAMIPS_DISPATCH_NEW);

  puts("ok: ARM dispatcher state machine");
  return 0;
}
