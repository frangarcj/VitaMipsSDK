#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/arm/services/me.h>
#include <vitamips/me.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

typedef struct FakeMe {
  uint32_t calls;
  uint32_t count;
  uint32_t args[9];
} FakeMe;

static void boot(void *context)
{
  FakeMe *fake = context;
  fake->calls++;
}

static int exec_short(void *context, const uint32_t args[4])
{
  FakeMe *fake = context;
  fake->calls++;
  fake->count = 4;
  memcpy(fake->args, args, 4u * sizeof(*args));
  return 11;
}

static int exec_long(void *context, const uint32_t args[9])
{
  FakeMe *fake = context;
  fake->calls++;
  fake->count = 9;
  memcpy(fake->args, args, 9u * sizeof(*args));
  return 13;
}

int main(void)
{
  VitaMipsArmMeService service;
  VitaMipsKermitRequest request;
  FakeMe fake;
  uint64_t response;
  uint32_t index;

  memset(&service, 0, sizeof(service));
  memset(&request, 0, sizeof(request));
  memset(&fake, 0, sizeof(fake));
  service.ops.boot = boot;
  service.ops.exec_short = exec_short;
  service.ops.exec_long = exec_long;
  service.backend_context = &fake;

  request.command = VITAMIPS_ME_BOOT;
  CHECK(vitamips_arm_me_handle(&service, &request, &response) == 0 &&
        response == 0u && fake.calls == 1u);

  request.command = VITAMIPS_ME_EXEC_SHORT;
  for (index = 0; index < 4u; index++)
    request.args[index] = 0xdead000000000000ull | (0x100u + index);
  CHECK(vitamips_arm_me_handle(&service, &request, &response) == 0 &&
        response == 11u && fake.count == 4u);
  for (index = 0; index < 4u; index++)
    CHECK(fake.args[index] == 0x100u + index);

  request.command = VITAMIPS_ME_EXEC_LONG;
  for (index = 0; index < 9u; index++)
    request.args[index] = index;
  request.args[0] = VITAMIPS_ME_MAX_SUBCOMMAND;
  CHECK(vitamips_arm_me_handle(&service, &request, &response) == 0 &&
        response == 13u && fake.count == 9u &&
        fake.args[0] == VITAMIPS_ME_MAX_SUBCOMMAND && fake.args[8] == 8u);

  request.args[0] = VITAMIPS_ME_MAX_SUBCOMMAND + 1u;
  CHECK(vitamips_arm_me_handle(&service, &request, &response) == 0 &&
        (int64_t)response == VITAMIPS_ME_ERROR_INVALID_SUBCOMMAND &&
        fake.calls == 3u);
  request.command = 0xC61u;
  CHECK(vitamips_arm_me_handle(&service, &request, &response) == 0 &&
        (int64_t)response == -38);
  service.ops.exec_long = 0;
  request.command = VITAMIPS_ME_EXEC_LONG;
  request.args[0] = 0;
  CHECK(vitamips_arm_me_handle(&service, &request, &response) == 0 &&
        (int64_t)response == -38);

  puts("ok: Sony mode-6 ME envelopes and low-word ABI");
  return 0;
}
