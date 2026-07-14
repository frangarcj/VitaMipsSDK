#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include <vitamips/arm/service.h>
#include <vitamips/arm/services/display.h>
#include <vitamips/draw_rpc.h>
#include <vitamips/rpc_contract.h>

typedef struct DisplayMock {
  VitaMipsExtraDraw packet;
  int invalidated;
  int drawn;
} DisplayMock;

static int handle(void *context, const VitaMipsKermitRequest *request,
                  uint64_t *response)
{
  (void)request;
  *response = *(const uint32_t *)context;
  return 0;
}

static void *map_offset(void *context, uint32_t offset, uint32_t size)
{
  DisplayMock *mock = context;
  return offset == VITAMIPS_OFF_ARENA && size == sizeof(mock->packet) ?
         &mock->packet : 0;
}

static void invalidate(void *context, void *address, uint32_t size)
{
  DisplayMock *mock = context;
  assert(address == &mock->packet);
  assert(size == sizeof(mock->packet));
  mock->invalidated++;
}

static int draw(void *context, const int32_t *coords, uint32_t vertex_count,
                uint32_t color)
{
  DisplayMock *mock = context;
  assert(coords == mock->packet.coords);
  assert(vertex_count == 3);
  assert(color == 0xff102030u);
  mock->drawn++;
  return 0;
}

int main(void)
{
  uint32_t marker = 0x1234u;
  VitaMipsArmServiceRegistry registry;
  VitaMipsArmService first = {
    "first", 15, 0, 0xe100u, handle, &marker
  };
  VitaMipsArmService duplicate = {
    "duplicate", 15, 0, 0xe100u, handle, &marker
  };
  VitaMipsArmService same_route = {
    "same-route", 15, 0, 0xe101u, handle, &marker
  };
  VitaMipsArmService other_channel = {
    "other", 15, 1, 0xe100u, handle, &marker
  };
  VitaMipsKermitRequest request = {0};
  VitaMipsArmDisplayService display = {0};
  DisplayMock mock = {0};
  uint64_t response = 0;

  vitamips_arm_service_registry_init(&registry);
  assert(registry.count == 0);
  assert(vitamips_arm_service_register(&registry, &first) == 0);
  assert(vitamips_arm_service_register(&registry, &duplicate) == -2);
  assert(vitamips_arm_service_register(&registry, &same_route) == 0);
  assert(vitamips_arm_service_register(&registry, &other_channel) == 0);
  assert(vitamips_arm_service_find(&registry, 15, 0, 0xe100u) == &first);
  assert(vitamips_arm_service_find(&registry, 15, 0, 0xe101u) ==
         &same_route);
  assert(vitamips_arm_service_find(&registry, 15, 1, 0xe100u) ==
         &other_channel);
  assert(vitamips_arm_service_find(&registry, 14, 0, 0xe100u) == 0);
  assert(vitamips_arm_service_find(&registry, 15, 0, 0) == 0);

  mock.packet.magic = VITAMIPS_EXTRA_MAGIC;
  mock.packet.version = VITAMIPS_EXTRA_VERSION;
  mock.packet.size = sizeof(mock.packet);
  mock.packet.sequence = 7;
  mock.packet.color = 0xff102030u;
  request.command = VITAMIPS_RPC_EXTRA_DRAW;
  request.args[0] = (uint64_t)7u << 32;
  request.args[1] = vitamips_extra_metadata(VITAMIPS_OFF_ARENA,
                                            sizeof(mock.packet));
  display.map_offset = map_offset;
  display.invalidate = invalidate;
  display.draw = draw;
  display.backend_context = &mock;
  assert(vitamips_arm_display_handle_extra(&display, &request, &response) == 0);
  assert(mock.invalidated == 1 && mock.drawn == 1);
  mock.packet.magic = 0;
  assert(vitamips_arm_display_handle_extra(&display, &request, &response) < 0);
  assert(mock.invalidated == 2 && mock.drawn == 1);
  puts("ok: extensible ARM service registry");
  return 0;
}
