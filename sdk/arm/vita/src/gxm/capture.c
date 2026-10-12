#include "gxm_internal.h"

#include <psp2/io/fcntl.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* Only the GPU drain and the front-buffer copy hold the GXM lock: the ux0
   write takes seconds, and GE requests stalled behind it exceed the Kermit
   timeout. One sceIoWrite of the whole image also replaces 544 row writes. */
int vitamips_vita_gxm_capture_ppm(VitaMipsVitaGxm *gxm, const char *path)
{
  enum { PIXELS_SIZE = VITAMIPS_GXM_WIDTH * VITAMIPS_GXM_HEIGHT * 3u };
  char header[32];
  uint8_t *image;
  uint8_t *out;
  SceUID fd;
  uint32_t x;
  uint32_t y;
  int header_size;
  int result;

  if (!gxm || !gxm->initialized || !path)
    return -1;
  header_size = snprintf(header, sizeof(header), "P6\n%u %u\n255\n",
                         VITAMIPS_GXM_WIDTH, VITAMIPS_GXM_HEIGHT);
  if (header_size <= 0 || (uint32_t)header_size >= sizeof(header))
    return -1;
  image = malloc((size_t)header_size + PIXELS_SIZE);
  if (!image)
    return -1;
  memcpy(image, header, (size_t)header_size);
  out = image + header_size;
  if (vitamips_vita_gxm_lock(gxm) < 0) {
    free(image);
    return -1;
  }
  sceGxmFinish(gxm->context);
  for (y = 0; y < VITAMIPS_GXM_HEIGHT; y++)
    for (x = 0; x < VITAMIPS_GXM_WIDTH; x++) {
      uint32_t pixel =
          gxm->framebuffers[gxm->front][y * VITAMIPS_GXM_STRIDE + x];
      *out++ = (uint8_t)pixel;
      *out++ = (uint8_t)(pixel >> 8);
      *out++ = (uint8_t)(pixel >> 16);
    }
  vitamips_vita_gxm_unlock(gxm);

  fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
  if (fd < 0) {
    free(image);
    return fd;
  }
  result = write_all(fd, image, (uint32_t)header_size + PIXELS_SIZE);
  if (sceIoClose(fd) < 0 && result >= 0)
    result = -1;
  free(image);
  return result;
}
