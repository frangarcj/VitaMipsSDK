#include <stdint.h>

#include <vitamips/mips/runtime.h>

extern uint8_t __bss_start[];
extern uint8_t __bss_end[];

void _vitamips_crt_start(void)
{
  uint8_t *cursor;
  for (cursor = __bss_start; cursor < __bss_end; cursor++)
    *cursor = 0;

  if (vitamips_mips_init(0) != VITAMIPS_MIPS_OK)
    for (;;) { }
  vitamips_mips_shared()->last_error = 40;

  {
    extern int main(int argc, char **argv);
    int status = main(0, (char **)0);
    extern void _exit(int status) __attribute__((noreturn));
    _exit(status);
  }
}
