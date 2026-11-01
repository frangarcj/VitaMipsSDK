#include <assert.h>
#include <stdio.h>

#include <vitamips/mips/module.h>

typedef struct MockModule {
  int id;
  int fail;
  int *events;
  int *event_count;
} MockModule;

static int start(void *context)
{
  MockModule *module = context;
  module->events[(*module->event_count)++] = module->id;
  return module->fail ? -module->id : 0;
}

static void stop(void *context)
{
  MockModule *module = context;
  module->events[(*module->event_count)++] = -module->id;
}

int main(void)
{
  int events[12] = {0};
  int count = 0;
  MockModule contexts[] = {
    {1, 0, events, &count}, {2, 0, events, &count}, {3, 0, events, &count}
  };
  VitaMipsModuleDescriptor modules[] = {
    {"late", 30, start, stop, &contexts[2]},
    {"early", 10, start, stop, &contexts[0]},
    {"middle", 20, start, stop, &contexts[1]}
  };
  VitaMipsModuleRegistry registry;

  assert(vitamips_module_registry_init(&registry, modules, 3) == 0);
  assert(vitamips_module_registry_start(&registry) == 0);
  vitamips_module_registry_stop(&registry);
  assert(count == 6);
  assert(events[0] == 1 && events[1] == 2 && events[2] == 3);
  assert(events[3] == -3 && events[4] == -2 && events[5] == -1);

  count = 0;
  contexts[1].fail = 1;
  assert(vitamips_module_registry_init(&registry, modules, 3) == 0);
  assert(vitamips_module_registry_start(&registry) == -2);
  assert(registry.failed && registry.failed_result == -2);
  assert(count == 3);
  assert(events[0] == 1 && events[1] == 2 && events[2] == -1);
  assert(registry.started == 0);
  puts("ok: Sony-style linked module lifecycle and rollback");
  return 0;
}
