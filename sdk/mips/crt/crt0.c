#include <stdint.h>

#include <vitamips/mips/runtime.h>
#include <vitamips/mips/module.h>
#include <vitamips/mips/cdram.h>

extern uint8_t __bss_start[];
extern uint8_t __bss_end[];
extern uint8_t __bss2_start[];
extern uint8_t __bss2_end[];
extern uint8_t __vitamips_ge_bss_start[];
extern uint8_t __vitamips_ge_bss_end[];
typedef void (*InitFunction)(void);
extern InitFunction __preinit_array_start[];
extern InitFunction __preinit_array_end[];
extern InitFunction __init_array_start[];
extern InitFunction __init_array_end[];
extern InitFunction __fini_array_start[];
extern InitFunction __fini_array_end[];

static int g_exiting;

static void run_forward(InitFunction *begin, InitFunction *end)
{
  while (begin < end)
    (*begin++)();
}

static void run_reverse(InitFunction *begin, InitFunction *end)
{
  while (end > begin)
    (*--end)();
}

void vitamips_mips_exit(int status)
{
  extern void _exit(int status) __attribute__((noreturn));
  if (!g_exiting) {
    g_exiting = 1;
    run_reverse(__fini_array_start, __fini_array_end);
    vitamips_mips_stop_linked_modules();
    vitamips_cdram_user_region_release_all();
  }
  _exit(status);
}

void _vitamips_crt_start(void)
{
  uint8_t *cursor;
  for (cursor = __bss_start; cursor < __bss_end; cursor++)
    *cursor = 0;
  /* Second range used by linker-bigmem.x for application .bss in user RAM;
     empty under the default script. Word stores: this range can span tens
     of megabytes. */
  {
    uint32_t *word = (uint32_t *)__bss2_start;
    while ((uint8_t *)word < __bss2_end)
      *word++ = 0;
  }
  /* GE-visible statics are linked at their KU0 alias, which is gated by
     the memory-protection registers until the GE module opens it. Zero
     them through the uncached kernel alias instead: no protection needed,
     and no dirty lines left to overwrite later uncached GE list writes. */
  {
    volatile uint32_t *word = (volatile uint32_t *)
        (((uintptr_t)__vitamips_ge_bss_start & 0x1fffffffu) | 0xa0000000u);
    volatile uint32_t *end = (volatile uint32_t *)
        (((uintptr_t)__vitamips_ge_bss_end & 0x1fffffffu) | 0xa0000000u);
    while (word < end)
      *word++ = 0;
  }

  if (vitamips_mips_init(0) != VITAMIPS_MIPS_OK)
    for (;;) { }
  if (vitamips_mips_start_linked_modules() < 0)
    vitamips_mips_exit(127);
  run_forward(__preinit_array_start, __preinit_array_end);
  run_forward(__init_array_start, __init_array_end);
  vitamips_mips_shared()->last_error = 40;

  {
    extern int main(int argc, char **argv);
    int status = main(0, (char **)0);
    vitamips_mips_exit(status);
  }
}
