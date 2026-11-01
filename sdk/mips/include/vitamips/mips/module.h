#ifndef VITAMIPS_MIPS_MODULE_H
#define VITAMIPS_MIPS_MODULE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VITAMIPS_MAX_LINKED_MODULES 32u

typedef int (*VitaMipsModuleStart)(void *context);
typedef void (*VitaMipsModuleStop)(void *context);

typedef struct VitaMipsModuleDescriptor {
  const char *name;
  uint32_t priority;
  VitaMipsModuleStart start;
  VitaMipsModuleStop stop;
  void *context;
} VitaMipsModuleDescriptor;

typedef struct VitaMipsModuleRegistry {
  const VitaMipsModuleDescriptor *ordered[VITAMIPS_MAX_LINKED_MODULES];
  uint32_t count;
  uint32_t started;
  /* The module whose start failed and its result; start unwinds the rest. */
  const VitaMipsModuleDescriptor *failed;
  int failed_result;
} VitaMipsModuleRegistry;

#define VITAMIPS_DEFINE_MODULE(symbol, module_name, module_priority,          \
                               start_fn, stop_fn, module_context)             \
  static const VitaMipsModuleDescriptor symbol                               \
      __attribute__((used, section(".vitamips.modules"), aligned(4))) = {    \
        module_name, module_priority, start_fn, stop_fn, module_context       \
      }

int vitamips_module_registry_init(VitaMipsModuleRegistry *registry,
                                  const VitaMipsModuleDescriptor *modules,
                                  size_t count);
int vitamips_module_registry_start(VitaMipsModuleRegistry *registry);
void vitamips_module_registry_stop(VitaMipsModuleRegistry *registry);

int vitamips_mips_start_linked_modules(void);
void vitamips_mips_stop_linked_modules(void);

#ifdef __cplusplus
}
#endif

#endif
