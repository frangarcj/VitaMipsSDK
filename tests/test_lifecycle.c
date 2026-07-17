#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/lifecycle.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

int main(void)
{
  VitaMipsLifecycle lc;

  vitamips_lifecycle_init(&lc);
  CHECK(lc.state == VITAMIPS_LIFECYCLE_RUNNING);
  CHECK(lc.epoch == 0u && lc.suspend_count == 0u);
  CHECK(vitamips_lifecycle_accumulator(&lc) == 0u);

  /* Before any suspend the monotonic clock equals the raw clock. */
  CHECK(vitamips_lifecycle_monotonic(&lc, 1000u) == 1000u);

  /* Full cycle: suspend at 1_000_000us, frozen while suspended, resume at
     5_000_000us credits a 4s gap. */
  CHECK(vitamips_lifecycle_begin_suspend(&lc, 1000000u) == 0);
  CHECK(lc.state == VITAMIPS_LIFECYCLE_QUIESCING);
  /* Monotonic is frozen at the suspend instant even as raw advances. */
  CHECK(vitamips_lifecycle_monotonic(&lc, 3000000u) == 1000000u);
  CHECK(vitamips_lifecycle_confirm_suspended(&lc) == 0);
  CHECK(lc.state == VITAMIPS_LIFECYCLE_SUSPENDED);
  CHECK(vitamips_lifecycle_monotonic(&lc, 4999999u) == 1000000u);
  CHECK(vitamips_lifecycle_begin_resume(&lc, 5000000u) == 0);
  CHECK(lc.state == VITAMIPS_LIFECYCLE_RESUMING);
  CHECK(vitamips_lifecycle_accumulator(&lc) == 4000000u);
  /* Still frozen until the resume completes. */
  CHECK(vitamips_lifecycle_monotonic(&lc, 5000000u) == 1000000u);
  CHECK(vitamips_lifecycle_complete_resume(&lc) == 0);
  CHECK(lc.state == VITAMIPS_LIFECYCLE_RUNNING);
  CHECK(lc.epoch == 1u && lc.suspend_count == 1u);
  /* After resume, monotonic continues from where it froze: raw 5_000_100
     minus the 4s gap equals 1_000_100 - exactly 100us of real progress. */
  CHECK(vitamips_lifecycle_monotonic(&lc, 5000100u) == 1000100u);

  /* A second suspend accumulates on top of the first. */
  CHECK(vitamips_lifecycle_begin_suspend(&lc, 6000000u) == 0);
  CHECK(vitamips_lifecycle_confirm_suspended(&lc) == 0);
  CHECK(vitamips_lifecycle_begin_resume(&lc, 6500000u) == 0);
  CHECK(vitamips_lifecycle_complete_resume(&lc) == 0);
  CHECK(lc.epoch == 2u);
  CHECK(vitamips_lifecycle_accumulator(&lc) == 4500000u);
  CHECK(vitamips_lifecycle_monotonic(&lc, 6500000u) == 2000000u);

  /* Illegal transitions are rejected without changing state. */
  CHECK(vitamips_lifecycle_confirm_suspended(&lc) == -1);
  CHECK(vitamips_lifecycle_begin_resume(&lc, 7000000u) == -1);
  CHECK(vitamips_lifecycle_complete_resume(&lc) == -1);
  CHECK(lc.state == VITAMIPS_LIFECYCLE_RUNNING && lc.epoch == 2u);

  /* A resume racing the confirm (freeze caught us in QUIESCING) still
     credits the gap and completes. */
  vitamips_lifecycle_init(&lc);
  CHECK(vitamips_lifecycle_begin_suspend(&lc, 100u) == 0);
  CHECK(vitamips_lifecycle_begin_resume(&lc, 200u) == 0);
  CHECK(vitamips_lifecycle_accumulator(&lc) == 100u);
  CHECK(vitamips_lifecycle_complete_resume(&lc) == 0);

  /* A non-advancing or backward raw clock across the gap credits nothing. */
  vitamips_lifecycle_init(&lc);
  CHECK(vitamips_lifecycle_begin_suspend(&lc, 5000u) == 0);
  CHECK(vitamips_lifecycle_confirm_suspended(&lc) == 0);
  CHECK(vitamips_lifecycle_begin_resume(&lc, 4000u) == 0);
  CHECK(vitamips_lifecycle_accumulator(&lc) == 0u);
  CHECK(vitamips_lifecycle_complete_resume(&lc) == 0);
  CHECK(vitamips_lifecycle_monotonic(&lc, 9000u) == 9000u);

  /* NULL is tolerated. */
  CHECK(vitamips_lifecycle_begin_suspend(0, 0u) == -1);
  CHECK(vitamips_lifecycle_monotonic(0, 1234u) == 1234u);

  puts("ok: power suspend/resume lifecycle state machine");
  return 0;
}
