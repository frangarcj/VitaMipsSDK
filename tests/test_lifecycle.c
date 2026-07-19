#include <stdio.h>

#include <vitamips/lifecycle.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

int main(void)
{
  VitaMipsLifecycle lc;

  vitamips_lifecycle_init(&lc);
  CHECK(lc.state == VITAMIPS_LIFECYCLE_RUNNING);
  CHECK(lc.epoch == 0u && lc.suspend_count == 0u);
  CHECK(sizeof(lc) == 32u);

  /* Full cycle. Process time freezes in SceCompat, so lifecycle tracks only
     transition state and the completed-resume epoch. */
  CHECK(vitamips_lifecycle_begin_suspend(&lc) == 0);
  CHECK(lc.state == VITAMIPS_LIFECYCLE_QUIESCING);
  CHECK(vitamips_lifecycle_confirm_suspended(&lc) == 0);
  CHECK(lc.state == VITAMIPS_LIFECYCLE_SUSPENDED);
  CHECK(vitamips_lifecycle_begin_resume(&lc) == 0);
  CHECK(lc.state == VITAMIPS_LIFECYCLE_RESUMING);
  CHECK(vitamips_lifecycle_complete_resume(&lc) == 0);
  CHECK(lc.state == VITAMIPS_LIFECYCLE_RUNNING);
  CHECK(lc.epoch == 1u && lc.suspend_count == 1u);

  /* A second cycle increments both counters once. */
  CHECK(vitamips_lifecycle_begin_suspend(&lc) == 0);
  CHECK(vitamips_lifecycle_confirm_suspended(&lc) == 0);
  CHECK(vitamips_lifecycle_begin_resume(&lc) == 0);
  CHECK(vitamips_lifecycle_complete_resume(&lc) == 0);
  CHECK(lc.epoch == 2u && lc.suspend_count == 2u);

  /* Illegal transitions are rejected without changing state. */
  CHECK(vitamips_lifecycle_confirm_suspended(&lc) == -1);
  CHECK(vitamips_lifecycle_begin_resume(&lc) == -1);
  CHECK(vitamips_lifecycle_complete_resume(&lc) == -1);
  CHECK(lc.state == VITAMIPS_LIFECYCLE_RUNNING && lc.epoch == 2u);

  /* A resume racing the confirm (freeze caught us in QUIESCING) completes. */
  vitamips_lifecycle_init(&lc);
  CHECK(vitamips_lifecycle_begin_suspend(&lc) == 0);
  CHECK(vitamips_lifecycle_begin_resume(&lc) == 0);
  CHECK(vitamips_lifecycle_complete_resume(&lc) == 0);

  /* NULL is rejected. */
  CHECK(vitamips_lifecycle_begin_suspend(0) == -1);
  CHECK(vitamips_lifecycle_begin_resume(0) == -1);

  puts("ok: power suspend/resume lifecycle state machine");
  return 0;
}
