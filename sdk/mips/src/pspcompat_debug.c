#include <pspdebug.h>
#include <pspdisplay.h>

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/display.h>
#include <vitamips/log.h>
#include <vitamips/mips/runtime.h>

#define DEBUG_COLUMNS 68
#define DEBUG_ROWS 34

extern unsigned char msx[];

static int g_initialized;
static int g_cursor_x;
static int g_cursor_y;
static int g_mode = PSP_DISPLAY_PIXEL_FORMAT_8888;
static int g_background_enabled = 1;
static int g_clear_line_enabled = 1;
static uint32_t g_background;
static uint32_t g_foreground = 0xffffffffu;
static uint8_t *g_framebuffer = (uint8_t *)(uintptr_t)VITAMIPS_DEBUG_FB_ADDR;
static uint32_t g_offset;

static uint16_t color16(uint32_t color)
{
  uint32_t r, green, b, a;
  if (g_mode == PSP_DISPLAY_PIXEL_FORMAT_565) {
    r = (color >> 3) & 0x1f;
    green = (color >> 10) & 0x3f;
    b = (color >> 19) & 0x1f;
    return (uint16_t)(r | (green << 5) | (b << 11));
  }
  if (g_mode == PSP_DISPLAY_PIXEL_FORMAT_5551) {
    r = (color >> 3) & 0x1f;
    green = (color >> 11) & 0x1f;
    b = (color >> 19) & 0x1f;
    a = (color >> 24) ? 1u : 0u;
    return (uint16_t)(r | (green << 5) | (b << 10) | (a << 15));
  }
  r = (color >> 4) & 0xf;
  green = (color >> 12) & 0xf;
  b = (color >> 20) & 0xf;
  a = (color >> 28) & 0xf;
  return (uint16_t)(r | (green << 4) | (b << 8) | (a << 12));
}

static void clear_pixels(uint32_t color)
{
  uint32_t count = VITAMIPS_DISPLAY_STRIDE * VITAMIPS_DISPLAY_HEIGHT;
  uint32_t i;
  if (g_mode == PSP_DISPLAY_PIXEL_FORMAT_8888) {
    uint32_t *pixels = (uint32_t *)(g_framebuffer + g_offset);
    for (i = 0; i < count; i++)
      pixels[i] = color;
  } else {
    uint16_t *pixels = (uint16_t *)(g_framebuffer + g_offset);
    uint16_t converted = color16(color);
    for (i = 0; i < count; i++)
      pixels[i] = converted;
  }
}

void pspDebugScreenPutChar(int x, int y, uint32_t color, uint8_t character)
{
  const uint8_t *font = &msx[(uint32_t)character * 8u];
  int row, column;
  if (!g_initialized)
    return;
  for (row = 0; row < 8; row++) {
    for (column = 0; column < 8; column++) {
      uint32_t index = (uint32_t)(y + row) * VITAMIPS_DISPLAY_STRIDE +
                       (uint32_t)(x + column);
      int foreground = font[row] & (0x80u >> column);
      if (!foreground && !g_background_enabled)
        continue;
      if (g_mode == PSP_DISPLAY_PIXEL_FORMAT_8888)
        ((uint32_t *)(g_framebuffer + g_offset))[index] =
            foreground ? color : g_background;
      else
        ((uint16_t *)(g_framebuffer + g_offset))[index] =
            color16(foreground ? color : g_background);
    }
  }
}

static void clear_line(int y)
{
  int x;
  if (!g_clear_line_enabled || !g_background_enabled)
    return;
  for (x = 0; x < DEBUG_COLUMNS; x++)
    pspDebugScreenPutChar(x * 7, y * 8, g_background, 219);
}

static void draw_text(const char *data, int size)
{
  int i;
  for (i = 0; i < size; i++) {
    unsigned char c = (unsigned char)data[i];
    if (c == '\r') {
      g_cursor_x = 0;
    } else if (c == '\n') {
      g_cursor_x = 0;
      if (++g_cursor_y == DEBUG_ROWS)
        g_cursor_y = 0;
      clear_line(g_cursor_y);
    } else if (c == '\t') {
      int spaces;
      for (spaces = 0; spaces < 5; spaces++) {
        pspDebugScreenPutChar(g_cursor_x * 7, g_cursor_y * 8,
                              g_foreground, ' ');
        if (++g_cursor_x == DEBUG_COLUMNS) {
          g_cursor_x = 0;
          if (++g_cursor_y == DEBUG_ROWS)
            g_cursor_y = 0;
        }
      }
    } else {
      pspDebugScreenPutChar(g_cursor_x * 7, g_cursor_y * 8,
                            g_foreground, c);
      if (++g_cursor_x == DEBUG_COLUMNS) {
        g_cursor_x = 0;
        if (++g_cursor_y == DEBUG_ROWS)
          g_cursor_y = 0;
        clear_line(g_cursor_y);
      }
    }
  }
}

static void wait_for_log_space(volatile VitaMipsLogRing *log)
{
  while ((uint32_t)(log->head - log->tail) >= VITAMIPS_LOG_CAPACITY)
    __asm__ volatile("nop");
}

static int emit(const char *data, int size)
{
  volatile VitaMipsLogRing *log = &vitamips_mips_shared()->log;
  int written = 0;
  draw_text(data, size);
  while (written < size) {
    size_t chunk;
    size_t requested;
    uint32_t used;
    wait_for_log_space(log);
    used = log->head - log->tail;
    requested = (size_t)(size - written);
    if (requested > VITAMIPS_LOG_CAPACITY - used)
      requested = VITAMIPS_LOG_CAPACITY - used;
    chunk = vitamips_log_write(log, data + written, requested);
    written += (int)chunk;
  }
  return written;
}

void pspDebugScreenInitEx(void *vram_base, int mode, int setup)
{
  if (mode < PSP_DISPLAY_PIXEL_FORMAT_565 ||
      mode > PSP_DISPLAY_PIXEL_FORMAT_8888)
    mode = PSP_DISPLAY_PIXEL_FORMAT_8888;
  g_cursor_x = g_cursor_y = 0;
  g_framebuffer = vram_base ? vram_base :
      (uint8_t *)(uintptr_t)VITAMIPS_DEBUG_FB_ADDR;
  g_offset = 0;
  g_mode = mode;
  g_initialized = 1;
  clear_pixels(g_background);
  if (setup) {
    sceDisplaySetMode(PSP_DISPLAY_MODE_LCD, VITAMIPS_DISPLAY_WIDTH,
                      VITAMIPS_DISPLAY_HEIGHT);
    sceDisplaySetFrameBuf(g_framebuffer, VITAMIPS_DISPLAY_STRIDE, mode,
                          PSP_DISPLAY_SETBUF_NEXTVSYNC);
  }
}

void pspDebugScreenInit(void)
{
  pspDebugScreenInitEx(0, PSP_DISPLAY_PIXEL_FORMAT_8888, 1);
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
  if (x >= 0 && x < DEBUG_COLUMNS)
    g_cursor_x = x;
  if (y >= 0 && y < DEBUG_ROWS)
    g_cursor_y = y;
}

int pspDebugScreenGetX(void) { return g_cursor_x; }
int pspDebugScreenGetY(void) { return g_cursor_y; }

void pspDebugScreenClear(void)
{
  if (!g_initialized)
    return;
  clear_pixels(g_background);
  g_cursor_x = g_cursor_y = 0;
}

void pspDebugScreenEnableBackColor(int enable) { g_background_enabled = enable; }
void pspDebugScreenSetBackColor(uint32_t color) { g_background = color; }
void pspDebugScreenSetTextColor(uint32_t color) { g_foreground = color; }
void pspDebugScreenSetColorMode(int mode) { g_mode = mode; }
void pspDebugScreenSetOffset(int offset) { g_offset = (uint32_t)offset; }
void pspDebugScreenSetBase(uint32_t *base) { g_framebuffer = (uint8_t *)base; }
void pspDebugScreenClearLineEnable(void) { g_clear_line_enabled = 1; }
void pspDebugScreenClearLineDisable(void) { g_clear_line_enabled = 0; }
