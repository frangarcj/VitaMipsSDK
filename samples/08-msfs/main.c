#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <pspiofilemgr.h>

#include <vitamips/msfs.h>

#define TEST_SIZE (VITAMIPS_MSFS_MAX_TRANSFER + 257u)
#ifdef VITAMIPS_MSFS_TRUSTED
#define TEST_PATH "ux0:data/VitaMips/trusted-msfs.bin"
#else
#define TEST_PATH "ms0:/vitamips.txt"
#endif

int main(void)
{
  static unsigned char source[TEST_SIZE];
  static unsigned char buffer[TEST_SIZE];
  uint32_t index;
  int fd;
  SceUID psp_fd;
  int written;
  int read_count;
  int close_result;
  int psp_close_result;
  SceOff position;

  for (index = 0; index < TEST_SIZE; index++)
    source[index] = (unsigned char)(index * 37u + 11u);

  fd = open(TEST_PATH, O_CREAT | O_TRUNC | O_RDWR, 0666);
  if (fd < 0) {
    printf("MSFS open failed: %d\n", fd);
    for (;;) { }
  }
  written = write(fd, source, sizeof(source));
  close_result = close(fd);

  psp_fd = sceIoOpen(TEST_PATH, PSP_O_RDONLY, 0);
  position = psp_fd >= 0 ? sceIoLseek(psp_fd, 0, PSP_SEEK_SET) : -1;
  read_count = position == 0
                   ? sceIoRead(psp_fd, buffer, sizeof(buffer))
                   : -1;
  psp_close_result = psp_fd >= 0 ? sceIoClose(psp_fd) : -1;

  if (written == (int)sizeof(source) &&
      read_count == (int)sizeof(source) &&
      memcmp(buffer, source, sizeof(source)) == 0 &&
      close_result == 0 && psp_close_result == 0) {
    printf("MSFS round trip PASS: %u bytes across 0x4000 chunks\n",
           (unsigned)sizeof(source));
  } else {
    printf("MSFS I/O failed: write=%d read=%d close=%d pspfd=%d pos=%lld "
           "pspclose=%d\n",
           written, read_count, close_result, (int)psp_fd,
           (long long)position, psp_close_result);
  }
  for (;;) { }
  return 0;
}
