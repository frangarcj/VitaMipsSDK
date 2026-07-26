#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vitamips/mips/kermit_slots.h>
#include <vitamips/rpc.h>

#define GE_CHANNEL    0u
#define AUDIO_CHANNEL 1u
#define MSFS_CHANNEL  0u

#define GE_COMMAND    0x1001u
#define AUDIO_COMMAND 0x2002u
#define MSFS_COMMAND  0x3003u

static unsigned g_checks;

#define CHECK(expr) do {                                                     \
  g_checks++;                                                               \
  if (!(expr)) {                                                            \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);         \
    exit(1);                                                                \
  }                                                                         \
} while (0)

/* Host-side stand-in for the shared CDRAM request queue: a plain buffer, not
   a fixed hardware address, so the exact same portable slot state machine
   used by sdk/mips/src/runtime.c can be exercised here. */
static uint8_t g_storage[VITAMIPS_NUM_CHANNELS * VITAMIPS_REQUEST_STRIDE];
static VitaMipsKermitSlots g_slots;

/* Mirrors the production pattern in sdk/mips/src/pspcompat_ge.c: an async GE
   submit registers a channel drain hook (a plain void(void) function using
   file-scope state) that the slot publisher invokes when a same-channel
   caller finds the channel still owned. */
static int g_ge_in_flight;
static unsigned g_ge_drain_calls;

static void ge_drain_hook(void)
{
  g_ge_drain_calls++;
  if (g_ge_in_flight) {
    /* Drain observes the in-flight response and releases the channel,
       exactly like vitamips_kermit_request_finish() does in runtime.c. */
    g_ge_in_flight = 0;
    vitamips_kermit_slots_mark_idle(&g_slots, GE_CHANNEL);
  }
}

static VitaMipsKermitRequest make_request(uint32_t command, uint32_t fill)
{
  VitaMipsKermitRequest request;
  uint32_t i;
  memset(&request, 0, sizeof(request));
  request.command = command;
  request.semaphore_id = -1;
  for (i = 0; i < 14u; i++)
    request.args[i] = ((uint64_t)fill << 32) | fill;
  return request;
}

static void snapshot(const volatile VitaMipsKermitRequest *slot,
                     VitaMipsKermitRequest *out)
{
  const volatile uint32_t *in = (const volatile uint32_t *)slot;
  uint32_t *dst = (uint32_t *)out;
  uint32_t i;
  for (i = 0; i < sizeof(*out) / sizeof(*dst); i++)
    dst[i] = in[i];
}

int main(void)
{
  VitaMipsKermitRequest ge_request = make_request(GE_COMMAND, 0x9e000000u);
  VitaMipsKermitRequest audio_request =
      make_request(AUDIO_COMMAND, 0xa0d10000u);
  VitaMipsKermitRequest msfs_request = make_request(MSFS_COMMAND, 0x5f5f0000u);
  VitaMipsKermitRequest ge_snapshot_before;
  VitaMipsKermitRequest ge_snapshot_after_audio;
  volatile VitaMipsKermitRequest *ge_slot;
  volatile VitaMipsKermitRequest *audio_slot;
  volatile VitaMipsKermitRequest *msfs_slot;

  vitamips_kermit_slots_init_at(
      &g_slots, (volatile VitaMipsKermitRequest *)(void *)g_storage,
      VITAMIPS_REQUEST_STRIDE);
  vitamips_kermit_slots_set_drain_hook(&g_slots, GE_CHANNEL, ge_drain_hook);

  /* Only channel 0 (GE/MSFS/control) has a registered drain hook, matching
     production: only the GE async owner registers one. */
  CHECK(!vitamips_kermit_slots_is_owned(&g_slots, GE_CHANNEL));
  CHECK(!vitamips_kermit_slots_is_owned(&g_slots, AUDIO_CHANNEL));

  /* Start async GE on channel 0 and leave it unfinished, as run_span() does
     when wait == 0: it publishes the request and returns immediately. */
  ge_slot = vitamips_kermit_slots_publish(&g_slots, GE_CHANNEL, &ge_request);
  CHECK(ge_slot != 0);
  g_ge_in_flight = 1;
  CHECK(vitamips_kermit_slots_is_owned(&g_slots, GE_CHANNEL));
  CHECK(ge_slot->command == GE_COMMAND);
  snapshot(ge_slot, &ge_snapshot_before);

  /* Attempt an audio request on channel 1 while GE is in flight. Audio has
     its own physical slot, so this must neither touch channel 0 nor need
     GE's drain hook at all. */
  audio_slot =
      vitamips_kermit_slots_publish(&g_slots, AUDIO_CHANNEL, &audio_request);
  CHECK(audio_slot != 0);
  CHECK(audio_slot != ge_slot);
  CHECK((uintptr_t)audio_slot - (uintptr_t)ge_slot ==
        VITAMIPS_REQUEST_STRIDE);
  CHECK(audio_slot->command == AUDIO_COMMAND);
  CHECK(g_ge_drain_calls == 0u);

  /* (a) The GE snapshot must remain byte-identical: cross-channel traffic
     must never touch it. */
  snapshot(ge_slot, &ge_snapshot_after_audio);
  CHECK(memcmp(&ge_snapshot_before, &ge_snapshot_after_audio,
              sizeof(ge_snapshot_before)) == 0);
  CHECK(vitamips_kermit_slots_is_owned(&g_slots, GE_CHANNEL));

  /* The synchronous audio request finishes immediately in this model. */
  vitamips_kermit_slots_mark_idle(&g_slots, AUDIO_CHANNEL);
  CHECK(!vitamips_kermit_slots_is_owned(&g_slots, AUDIO_CHANNEL));

  /* GE's snapshot is still untouched right up until something on its own
     channel actually drains it. */
  snapshot(ge_slot, &ge_snapshot_after_audio);
  CHECK(memcmp(&ge_snapshot_before, &ge_snapshot_after_audio,
              sizeof(ge_snapshot_before)) == 0);

  /* Attempt a same-channel (0) MSFS-style request while GE is still owned.
     This must trigger the channel-0 drain hook BEFORE any byte of the GE
     slot changes, then land its own request in the now-idle slot. */
  CHECK(g_ge_drain_calls == 0u);
  msfs_slot =
      vitamips_kermit_slots_publish(&g_slots, MSFS_CHANNEL, &msfs_request);
  CHECK(msfs_slot != 0);
  CHECK(msfs_slot == ge_slot); /* channel 0 is one physical slot */
  CHECK(g_ge_drain_calls == 1u);
  CHECK(!g_ge_in_flight);
  CHECK(msfs_slot->command == MSFS_COMMAND);
  /* (d) each request's response is associated with its own command: the
     slot ARM reads for this request carries only MSFS's bytes, never a
     mix of GE's stale command with MSFS's args or vice versa. */
  CHECK(msfs_slot->args[0] == msfs_request.args[0]);
  CHECK(memcmp(&ge_snapshot_before, (const void *)msfs_slot,
              sizeof(ge_snapshot_before)) != 0);
  CHECK(vitamips_kermit_slots_is_owned(&g_slots, GE_CHANNEL));
  vitamips_kermit_slots_mark_idle(&g_slots, MSFS_CHANNEL);
  CHECK(!vitamips_kermit_slots_is_owned(&g_slots, GE_CHANNEL));

  /* True reentrancy (no drain hook on this channel) must still fail loudly
     instead of silently overwriting or deadlocking. */
  {
    VitaMipsKermitRequest first = make_request(AUDIO_COMMAND, 1u);
    VitaMipsKermitRequest second = make_request(AUDIO_COMMAND, 2u);
    volatile VitaMipsKermitRequest *first_slot =
        vitamips_kermit_slots_publish(&g_slots, AUDIO_CHANNEL, &first);
    volatile VitaMipsKermitRequest *second_slot;
    CHECK(first_slot != 0);
    second_slot =
        vitamips_kermit_slots_publish(&g_slots, AUDIO_CHANNEL, &second);
    CHECK(second_slot == 0);
    CHECK(first_slot->args[0] == first.args[0]);
    vitamips_kermit_slots_mark_idle(&g_slots, AUDIO_CHANNEL);
  }

  printf("ok: %u checks\n", g_checks);
  return 0;
}
