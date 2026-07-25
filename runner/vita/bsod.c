#include "bsod.h"

#include <psp2/ctrl.h>
#include <psp2/kernel/threadmgr.h>

#include <stdint.h>
#include <string.h>

#include <vitamips/arm/vita/gxm.h>
#include <vitamips/rpc.h>

extern int sceClibPrintf(const char *format, ...)
    __attribute__((format(printf, 1, 2)));
extern int sceClibSnprintf(char *buffer, size_t size, const char *format,
                           ...) __attribute__((format(printf, 3, 4)));
extern const unsigned char vitamips_debug_font[];

#define BSOD_WIDTH 480u
#define BSOD_HEIGHT 272u
/* RGB565 with red in the low bits (PSP layout). */
#define BSOD_BACKGROUND 0xa800u
#define BSOD_TEXT 0xffffu
#define BSOD_DIM 0xb5b6u

static uint16_t bsod_pixels[BSOD_WIDTH * BSOD_HEIGHT];

static void bsod_text(uint32_t column, uint32_t row, uint16_t color,
                      const char *text)
{
  uint32_t x = column * 8u;
  uint32_t y = row * 8u;
  for (; *text && x + 8u <= BSOD_WIDTH; text++, x += 8u) {
    const unsigned char *glyph =
        vitamips_debug_font + (unsigned char)*text * 8u;
    uint32_t gy;
    for (gy = 0; gy < 8u; gy++) {
      uint16_t *line = bsod_pixels + (y + gy) * BSOD_WIDTH + x;
      uint32_t gx;
      for (gx = 0; gx < 8u; gx++)
        if (glyph[gy] & (0x80u >> gx))
          line[gx] = color;
    }
  }
}

static const char *bsod_code_name(uint32_t code)
{
  switch (code) {
    case 4u: return "Address error (load)";
    case 5u: return "Address error (store)";
    case 6u: return "Instruction bus error";
    case 7u: return "Data bus error";
    case 8u: return "Syscall";
    case 9u: return "Breakpoint";
    case 10u: return "Reserved instruction";
    case 11u: return "Coprocessor unusable";
    case 12u: return "Arithmetic overflow";
    default: return "Unknown";
  }
}

#include <psp2/io/fcntl.h>

static void bsod_write_report(volatile VitaMipsShared *shared,
                              volatile VitaMipsCrashRecord *record,
                              const char *const reg_names[17])
{
  char report[1400];
  uint32_t used = 0;
  uint32_t i;
  SceUID fd;
  uint32_t cause = shared->exception_cause;
  used += (uint32_t)sceClibSnprintf(report + used, sizeof(report) - used,
      "VitaMips MIPS exception\n"
      "code=%u (%s)\ncause=%08x epc=%08x badvaddr=%08x status=%08x "
      "count=%u\n",
      (unsigned)vitamips_exception_code(cause),
      bsod_code_name(vitamips_exception_code(cause)), (unsigned)cause,
      (unsigned)shared->exception_epc,
      (unsigned)shared->exception_bad_vaddr,
      (unsigned)shared->exception_status,
      (unsigned)shared->exception_count);
  if (record->valid) {
    used += (uint32_t)sceClibSnprintf(report + used, sizeof(report) - used,
        "ra=%08x sp=%08x\n", (unsigned)record->ra, (unsigned)record->sp);
    for (i = 0; i < 17u; i++)
      used += (uint32_t)sceClibSnprintf(report + used,
          sizeof(report) - used, "%s=%08x%s", reg_names[i],
          (unsigned)record->regs[i], (i % 6u == 5u || i == 16u) ?
              "\n" : " ");
    used += (uint32_t)sceClibSnprintf(report + used, sizeof(report) - used,
                                      "stack@%08x:\n",
                                      (unsigned)record->sp);
    for (i = 0; i < VITAMIPS_CRASH_STACK_WORDS; i += 4u)
      used += (uint32_t)sceClibSnprintf(report + used,
          sizeof(report) - used, "+%02x %08x %08x %08x %08x\n",
          (unsigned)(i * 4u), (unsigned)record->stack[i],
          (unsigned)record->stack[i + 1u], (unsigned)record->stack[i + 2u],
          (unsigned)record->stack[i + 3u]);
  }
  fd = sceIoOpen("ux0:data/VitaMips/crash.txt",
                 SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
  if (fd >= 0) {
    sceIoWrite(fd, report, used);
    sceIoClose(fd);
  }
  sceClibPrintf("[VitaMips] crash report: fd=%d bytes=%u\n", (int)fd,
                (unsigned)used);
}

void vitamips_bsod_run(VitaMipsVitaGxm *gxm,
                       volatile VitaMipsShared *shared)
{
  static const char *const reg_names[17] = {
    "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3",
    "t4", "t5", "t6", "t7", "t8", "t9"
  };
  volatile VitaMipsCrashRecord *record =
      (volatile VitaMipsCrashRecord *)((volatile uint8_t *)shared +
                                       VITAMIPS_CRASH_OFFSET);
  char line[64];
  uint32_t cause = shared->exception_cause;
  uint32_t code = vitamips_exception_code(cause);
  uint32_t row = 2u;
  uint32_t i;
  int have_record = record->valid != 0u;

  for (i = 0; i < BSOD_WIDTH * BSOD_HEIGHT; i++)
    bsod_pixels[i] = BSOD_BACKGROUND;

  bsod_text(14, row, BSOD_TEXT, "*** VITAMIPS - MIPS EXCEPTION ***");
  row += 2u;
  sceClibSnprintf(line, sizeof(line), "code %u: %s", (unsigned)code,
                  bsod_code_name(code));
  bsod_text(2, row++, BSOD_TEXT, line);
  sceClibSnprintf(line, sizeof(line),
                  "cause=%08x epc=%08x badvaddr=%08x",
                  (unsigned)cause, (unsigned)shared->exception_epc,
                  (unsigned)shared->exception_bad_vaddr);
  bsod_text(2, row++, BSOD_TEXT, line);
  sceClibSnprintf(line, sizeof(line), "status=%08x count=%u",
                  (unsigned)shared->exception_status,
                  (unsigned)shared->exception_count);
  bsod_text(2, row++, BSOD_TEXT, line);
  row++;
  if (have_record) {
    sceClibSnprintf(line, sizeof(line), "ra=%08x sp=%08x",
                    (unsigned)record->ra, (unsigned)record->sp);
    bsod_text(2, row++, BSOD_TEXT, line);
    for (i = 0; i < 17u; i += 4u) {
      uint32_t j;
      uint32_t used = 0;
      line[0] = '\0';
      for (j = i; j < 17u && j < i + 4u; j++)
        used += (uint32_t)sceClibSnprintf(line + used,
                                          sizeof(line) - used,
                                          "%s=%08x ", reg_names[j],
                                          (unsigned)record->regs[j]);
      bsod_text(2, row++, BSOD_DIM, line);
    }
    row++;
    sceClibSnprintf(line, sizeof(line), "stack at %08x:",
                    (unsigned)record->sp);
    bsod_text(2, row++, BSOD_TEXT, line);
    for (i = 0; i < VITAMIPS_CRASH_STACK_WORDS; i += 4u) {
      sceClibSnprintf(line, sizeof(line),
                      "+%02x  %08x %08x %08x %08x", (unsigned)(i * 4u),
                      (unsigned)record->stack[i],
                      (unsigned)record->stack[i + 1u],
                      (unsigned)record->stack[i + 2u],
                      (unsigned)record->stack[i + 3u]);
      bsod_text(2, row++, BSOD_DIM, line);
    }
  } else {
    bsod_text(2, row++, BSOD_TEXT, "(no crash record)");
  }
  bsod_text(2, 31, BSOD_TEXT, "L+R+SELECT+START: exit");

  {
    int captured = 0;
    for (;;) {
      SceCtrlData pad;
      const uint32_t chord = SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER |
                             SCE_CTRL_SELECT | SCE_CTRL_START;
      vitamips_vita_gxm_blit(gxm, bsod_pixels, BSOD_WIDTH, BSOD_HEIGHT,
                             BSOD_WIDTH, 0u);
      if (!captured) {
        /* Crash evidence: the record as text, next to the payload. */
        captured = 1;
        bsod_write_report(shared, record, reg_names);
      }
      memset(&pad, 0, sizeof(pad));
      if (sceCtrlPeekBufferPositive(0, &pad, 1) >= 0 &&
          (pad.buttons & chord) == chord)
        return;
      sceKernelDelayThread(250000);
    }
  }
}
