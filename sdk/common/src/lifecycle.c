#include <vitamips/lifecycle.h>

void vitamips_lifecycle_init(VitaMipsLifecycle *lifecycle)
{
  uint32_t i;
  if (!lifecycle)
    return;
  lifecycle->state = VITAMIPS_LIFECYCLE_RUNNING;
  lifecycle->epoch = 0;
  lifecycle->suspend_count = 0;
  for (i = 0; i < 5u; i++)
    lifecycle->reserved[i] = 0;
}

int vitamips_lifecycle_begin_suspend(VitaMipsLifecycle *lifecycle)
{
  if (!lifecycle || lifecycle->state != VITAMIPS_LIFECYCLE_RUNNING)
    return -1;
  lifecycle->state = VITAMIPS_LIFECYCLE_QUIESCING;
  return 0;
}

int vitamips_lifecycle_confirm_suspended(VitaMipsLifecycle *lifecycle)
{
  if (!lifecycle || lifecycle->state != VITAMIPS_LIFECYCLE_QUIESCING)
    return -1;
  lifecycle->state = VITAMIPS_LIFECYCLE_SUSPENDED;
  return 0;
}

int vitamips_lifecycle_begin_resume(VitaMipsLifecycle *lifecycle)
{
  if (!lifecycle ||
      (lifecycle->state != VITAMIPS_LIFECYCLE_SUSPENDED &&
       lifecycle->state != VITAMIPS_LIFECYCLE_QUIESCING))
    return -1;
  lifecycle->state = VITAMIPS_LIFECYCLE_RESUMING;
  return 0;
}

int vitamips_lifecycle_complete_resume(VitaMipsLifecycle *lifecycle)
{
  if (!lifecycle || lifecycle->state != VITAMIPS_LIFECYCLE_RESUMING)
    return -1;
  lifecycle->suspend_count++;
  lifecycle->state = VITAMIPS_LIFECYCLE_RUNNING;
  /* epoch is the commit word: a reader that observes it also observes every
     state update above. */
  lifecycle->epoch++;
  return 0;
}
