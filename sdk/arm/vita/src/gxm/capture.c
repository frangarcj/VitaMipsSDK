#include "gxm_internal.h"

#include <psp2/io/fcntl.h>

#include <stdio.h>

static int write_all(SceUID fd, const void *data, uint32_t size)
{
  const uint8_t *bytes = data;
  uint32_t written = 0;
  while (written < size) {
    SceSSize result = sceIoWrite(fd, bytes + written, size - written);
    if (result <= 0)
      return result < 0 ? (int)result : -1;
    written += (uint32_t)result;
  }
  return 0;
}

int vitamips_vita_gxm_capture_ppm(VitaMipsVitaGxm *gxm, const char *path)
{
  uint8_t row[VITAMIPS_GXM_WIDTH * 3u];
  char header[32];
  SceUID fd;
  uint32_t x;
  uint32_t y;
  int header_size;
  int result = 0;

  if (!gxm || !gxm->initialized || !path ||
      vitamips_vita_gxm_lock(gxm) < 0)
    return -1;
  sceGxmFinish(gxm->context);
  fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
  if (fd < 0) {
    vitamips_vita_gxm_unlock(gxm);
    return fd;
  }
  header_size = snprintf(header, sizeof(header), "P6\n%u %u\n255\n",
                         VITAMIPS_GXM_WIDTH, VITAMIPS_GXM_HEIGHT);
  if (header_size <= 0 || (uint32_t)header_size >= sizeof(header))
    result = -1;
  else
    result = write_all(fd, header, (uint32_t)header_size);
  for (y = 0; result >= 0 && y < VITAMIPS_GXM_HEIGHT; y++) {
    for (x = 0; x < VITAMIPS_GXM_WIDTH; x++) {
      uint32_t pixel =
          gxm->framebuffers[gxm->front][y * VITAMIPS_GXM_STRIDE + x];
      row[x * 3u] = (uint8_t)pixel;
      row[x * 3u + 1u] = (uint8_t)(pixel >> 8);
      row[x * 3u + 2u] = (uint8_t)(pixel >> 16);
    }
    result = write_all(fd, row, sizeof(row));
  }
  if (sceIoClose(fd) < 0 && result >= 0)
    result = -1;
  vitamips_vita_gxm_unlock(gxm);
  return result;
}
