#include <pspdisplay.h>
#include <pspge.h>
#include <psploadexec.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/ge.h>

PSP_MODULE_INFO("VitaMipsGeQueue", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define LIST_A_ADDR (VITAMIPS_GE_LIST_ARENA_ADDR + 0x0000u)
#define LIST_B_ADDR (VITAMIPS_GE_LIST_ARENA_ADDR + 0x1000u)

#define SCE_ERROR_NOT_SUPPORTED ((int)0x80000004u)
#define SCE_ERROR_ALREADY       ((int)0x80000020u)
#define SCE_ERROR_BUSY          ((int)0x80000021u)
#define SCE_ERROR_INVALID_MODE  ((int)0x80000107u)
#define SCE_ERROR_INVALID_VALUE ((int)0x800001feu)

/* First failed check, so a FAIL names its line instead of a whole sequence. */
static int g_failed_line;
#define CHECK(condition) \
  do { \
    if (!(condition) && !g_failed_line) \
      g_failed_line = __LINE__; \
  } while (0)

static volatile int g_log[8];
static volatile int g_log_count;

static void record(int value)
{
  if (g_log_count < 8)
    g_log[g_log_count] = value;
  g_log_count++;
}

static void on_signal(int id, void *arg)
{
  (void)arg;
  record(0x100 | id);
}

static void on_finish(int id, void *arg)
{
  (void)arg;
  record(0x200 | id);
}

/* The GE module opens the arena with Sony protection F; the producer view
   is the uncached KU1 alias, so no cache maintenance is needed. */
static volatile uint32_t *list_words(uint32_t physical)
{
  return (volatile uint32_t *)(uintptr_t)(physical | 0x40000000u);
}

static void build_list(uint32_t physical, uint32_t signal_id,
                       uint32_t finish_id)
{
  volatile uint32_t *words = list_words(physical);
  words[0] = vitamips_ge_make_command(
      VITAMIPS_GE_CMD_SIGNAL,
      (VITAMIPS_GE_SIGNAL_CONTINUE << 16) | signal_id);
  words[1] = vitamips_ge_make_command(VITAMIPS_GE_CMD_END, 0);
  words[2] = vitamips_ge_make_command(VITAMIPS_GE_CMD_FINISH, finish_id);
  words[3] = vitamips_ge_make_command(VITAMIPS_GE_CMD_END, 0);
}

int main(void)
{
  PspGeCallbackData callback;
  void *list_a = (void *)(uintptr_t)LIST_A_ADDR;
  void *list_b = (void *)(uintptr_t)LIST_B_ADDR;
  int cbid;
  int qa;
  int qb;
  int brk;
  int sync_result;

  printf("VitaMips GE queue test\n");
  build_list(LIST_A_ADDR, 0xA1u, 0xA2u);
  build_list(LIST_B_ADDR, 0xB1u, 0xB2u);

  callback.signal_func = on_signal;
  callback.signal_arg = 0;
  callback.finish_func = on_finish;
  callback.finish_arg = 0;
  cbid = sceGeSetCallback(&callback);

  /* Enqueue A with zero granted words, then break it. */
  qa = sceGeListEnQueue(list_a, list_a, cbid, 0);
  CHECK(qa > 0);
  CHECK(sceGeBreak(2, 0) == SCE_ERROR_INVALID_MODE);
  brk = sceGeBreak(0, 0);
  CHECK(brk == qa);
  CHECK(sceGeBreak(0, 0) == SCE_ERROR_ALREADY);

  /* Granting words to a paused list must not execute anything. */
  CHECK(sceGeListUpdateStallAddr(
                     qa, (void *)(uintptr_t)(LIST_A_ADDR + 16u)) == 0);
  CHECK(g_log_count == 0);

  /* A pending address cannot be enqueued twice. */
  CHECK(sceGeListEnQueue(list_a, 0, cbid, 0) == SCE_ERROR_BUSY);

  /* Head insertion requires the paused head and starts paused itself. */
  qb = sceGeListEnQueueHead(list_b, 0, cbid, 0);
  CHECK(qb > 0 && qb != qa);
  CHECK(g_log_count == 0);

  /* Continue releases the head: B runs before A despite arriving later. */
  CHECK(sceGeContinue() == 0);
  CHECK(g_log_count == 2 &&
         g_log[0] == 0x1B1 && g_log[1] == 0x2B2);

  sync_result = sceGeDrawSync(0);
  CHECK(sync_result == PSP_GE_LIST_DONE);
  CHECK(g_log_count == 4 &&
         g_log[2] == 0x1A1 && g_log[3] == 0x2A2);

  /* With an empty queue, break reports ALREADY and continue is a no-op. */
  CHECK(sceGeBreak(0, 0) == SCE_ERROR_ALREADY);
  CHECK(sceGeContinue() == 0);

  /* A head insert on a running (unpaused) head must be rejected. The list
     is held at its stall so it cannot simply finish before the insert. */
  qa = sceGeListEnQueue(list_a, list_a, cbid, 0);
  CHECK(qa > 0);
  CHECK(sceGeListEnQueueHead(list_b, 0, cbid, 0) ==
                     SCE_ERROR_INVALID_VALUE);
  CHECK(sceGeListUpdateStallAddr(
            qa, (void *)(uintptr_t)(LIST_A_ADDR + 16u)) == 0);
  CHECK(sceGeDrawSync(0) == PSP_GE_LIST_DONE);
  CHECK(g_log_count == 6 &&
         g_log[4] == 0x1A1 && g_log[5] == 0x2A2);

  printf("GE queue order=%03x,%03x,%03x,%03x,%03x,%03x events=%d "
         "spans=%u sync=%d line=%d %s\n",
         g_log[0], g_log[1], g_log[2], g_log[3], g_log[4], g_log[5],
         g_log_count, (unsigned)vitamips_ge_span_count(), sync_result,
         g_failed_line, !g_failed_line ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
