#include <vitamips/mips/lifecycle.h>

#include <vitamips/lifecycle.h>
#include <vitamips/mips/runtime.h>
#include <vitamips/rpc.h>

/* Mirrors PSP_POWER_CB_RESUME_COMPLETE without pulling in psppower.h. */
#define VITAMIPS_POWER_RESUME_COMPLETE 0x00040000

static VitaMipsPowerCallback g_power_callback;
static void *g_power_argument;
static uint32_t g_last_epoch;
static int g_epoch_primed;

/* Internal cold-suspend worker. VIRQ 10 merely wakes it so the saved context
   belongs to the application rather than the exception dispatcher. */
extern void vitamips_mips_power_service(void);

static const volatile VitaMipsLifecycle *lifecycle(void)
{
  return (const volatile VitaMipsLifecycle *)(uintptr_t)
      VITAMIPS_LIFECYCLE_ADDR;
}

uint32_t vitamips_mips_lifecycle_epoch(void)
{
  return lifecycle()->epoch;
}

uint64_t vitamips_mips_lifecycle_suspended_us(void)
{
  const volatile VitaMipsLifecycle *lc = lifecycle();
  return ((uint64_t)lc->accumulator_hi << 32) | lc->accumulator_lo;
}

void vitamips_mips_power_register(VitaMipsPowerCallback callback,
                                  void *argument)
{
  g_power_callback = callback;
  g_power_argument = argument;
  g_last_epoch = vitamips_mips_lifecycle_epoch();
  g_epoch_primed = 1;
}

int vitamips_mips_power_poll(void)
{
  uint32_t epoch;

  vitamips_mips_power_service();
  epoch = vitamips_mips_lifecycle_epoch();
  if (!g_epoch_primed) {
    g_last_epoch = epoch;
    g_epoch_primed = 1;
    return 0;
  }
  if (epoch == g_last_epoch)
    return 0;
  g_last_epoch = epoch;
  if (g_power_callback)
    g_power_callback(VITAMIPS_POWER_RESUME_COMPLETE, g_power_argument);
  return 1;
}
