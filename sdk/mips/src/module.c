#include <vitamips/mips/module.h>

#ifndef VITAMIPS_MODULE_REGISTRY_ONLY
#include <stdio.h>

extern const VitaMipsModuleDescriptor __vitamips_modules_start[];
extern const VitaMipsModuleDescriptor __vitamips_modules_end[];
static VitaMipsModuleRegistry g_linked_modules;
#endif

int vitamips_module_registry_init(VitaMipsModuleRegistry *registry,
                                  const VitaMipsModuleDescriptor *modules,
                                  size_t count)
{
  size_t i;
  if (!registry || (!modules && count) ||
      count > VITAMIPS_MAX_LINKED_MODULES)
    return -1;
  registry->count = 0;
  registry->started = 0;
  registry->failed = 0;
  registry->failed_result = 0;
  for (i = 0; i < count; i++) {
    uint32_t position = registry->count;
    if (!modules[i].name || !modules[i].start)
      return -1;
    while (position > 0 &&
           registry->ordered[position - 1]->priority > modules[i].priority) {
      registry->ordered[position] = registry->ordered[position - 1];
      position--;
    }
    registry->ordered[position] = &modules[i];
    registry->count++;
  }
  return 0;
}

int vitamips_module_registry_start(VitaMipsModuleRegistry *registry)
{
  if (!registry || registry->started)
    return -1;
  while (registry->started < registry->count) {
    const VitaMipsModuleDescriptor *module =
        registry->ordered[registry->started];
    int result = module->start(module->context);
    if (result < 0) {
      registry->failed = module;
      registry->failed_result = result;
      vitamips_module_registry_stop(registry);
      return result;
    }
    registry->started++;
  }
  return 0;
}

void vitamips_module_registry_stop(VitaMipsModuleRegistry *registry)
{
  if (!registry)
    return;
  while (registry->started) {
    const VitaMipsModuleDescriptor *module =
        registry->ordered[--registry->started];
    if (module->stop)
      module->stop(module->context);
  }
}

#ifndef VITAMIPS_MODULE_REGISTRY_ONLY
int vitamips_mips_start_linked_modules(void)
{
  size_t count = (size_t)(__vitamips_modules_end - __vitamips_modules_start);
  int result = vitamips_module_registry_init(
      &g_linked_modules, __vitamips_modules_start, count);
  if (result < 0)
    return result;
  result = vitamips_module_registry_start(&g_linked_modules);
  /* CRT exit(127) follows; without this line the failure is invisible. */
  if (result < 0 && g_linked_modules.failed)
    printf("[module] start failed: %s result=%d\n",
           g_linked_modules.failed->name, result);
  return result;
}

void vitamips_mips_stop_linked_modules(void)
{
  vitamips_module_registry_stop(&g_linked_modules);
}
#endif
