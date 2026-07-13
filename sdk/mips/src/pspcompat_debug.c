#include <pspdebug.h>

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/log.h>
#include <vitamips/mips/runtime.h>

#define DEBUG_COLUMNS 68

static int g_initialized;
static int g_cursor_x;
static int g_cursor_y;

static void wait_for_log_space(volatile VitaMipsLogRing *log)
{
  while ((uint32_t)(log->head - log->tail) >= VITAMIPS_LOG_CAPACITY)
    __asm__ volatile ("nop");
}

static int emit(const char *data, int size)
{
  volatile VitaMipsLogRing *log = &vitamips_mips_shared()->log;
  int written = 0;
  while (written < size) {
    size_t chunk;
    size_t requested;
    uint32_t used;
    int i;
    wait_for_log_space(log);
    used = log->head - log->tail;
    requested = (size_t)(size - written);
    if (requested > VITAMIPS_LOG_CAPACITY - used)
      requested = VITAMIPS_LOG_CAPACITY - used;
    chunk = vitamips_log_write(log, data + written, requested);
    if (!chunk)
      continue;
    for (i = 0; i < (int)chunk; i++) {
      if (data[written + i] == '\n') {
        g_cursor_x = 0;
        g_cursor_y++;
      } else if (++g_cursor_x >= DEBUG_COLUMNS) {
        g_cursor_x = 0;
        g_cursor_y++;
      }
    }
    written += (int)chunk;
  }
  return written;
}

void pspDebugScreenInit(void)
{
  g_initialized = 1;
  g_cursor_x = 0;
  g_cursor_y = 0;
}

void pspDebugScreenInitEx(void *vram_base, int mode, int setup)
{
  (void)vram_base;
  (void)mode;
  (void)setup;
  pspDebugScreenInit();
}

void pspDebugScreenPrintf(const char *format, ...)
{
  char buffer[512];
  va_list args;
  int size;
  if (!g_initialized)
    pspDebugScreenInit();
  va_start(args, format);
  size = vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  if (size <= 0)
    return;
  if (size >= (int)sizeof(buffer))
    size = sizeof(buffer) - 1;
  emit(buffer, size);
}

int pspDebugScreenPrintData(const char *buffer, int size)
{
  if (!buffer || size < 0)
    return -1;
  if (!g_initialized)
    pspDebugScreenInit();
  return emit(buffer, size);
}

int pspDebugScreenPuts(const char *string)
{
  if (!string)
    return -1;
  return pspDebugScreenPrintData(string, (int)strlen(string));
}

void pspDebugScreenSetXY(int x, int y)
{
  g_cursor_x = x;
  g_cursor_y = y;
}

int pspDebugScreenGetX(void)
{
  return g_cursor_x;
}

int pspDebugScreenGetY(void)
{
  return g_cursor_y;
}

void pspDebugScreenClear(void)
{
  g_cursor_x = 0;
  g_cursor_y = 0;
}
