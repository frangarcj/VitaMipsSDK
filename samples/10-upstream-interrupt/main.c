#include <stdint.h>

#include <vitamips/log.h>
#include <vitamips/mips/runtime.h>

static volatile uint32_t interrupt_seen;

static void upstream_interrupt(void)
{
  interrupt_seen++;
}

int main(void)
{
  volatile VitaMipsShared *shared;
  uint32_t spin;

  vitamips_mips_init(0);
  shared = vitamips_mips_shared();
  if (vitamips_register_virtual_interrupt(1, upstream_interrupt) !=
      VITAMIPS_MIPS_OK)
    vitamips_mips_exit(1);

  /* The ARM runner only raises the edge after this handler is installed. */
  while (!shared->arm_ready) { }
  for (spin = 0; !interrupt_seen && spin < 10000000u; spin++)
    __asm__ volatile ("nop");

  if (interrupt_seen) {
    static const char pass[] = "upstream interrupt PASS\n";
    vitamips_log_write(&shared->log, pass, sizeof(pass) - 1u);
    shared->last_error = 0x101;
  } else {
    static const char fail[] = "upstream interrupt FAIL\n";
    vitamips_log_write(&shared->log, fail, sizeof(fail) - 1u);
    shared->last_error = 0x1ff;
  }

  for (;;) { }
}
