#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <pspiofilemgr.h>

int main(void)
{
  static const char message[] = "VitaMips mode-3 MSFS\n";
  char buffer[sizeof(message)];
  int fd;
  SceUID psp_fd;
  int written;
  int read_count;
  int close_result;
  int psp_close_result;
  SceOff position;

  fd = open("ms0:/vitamips.txt", O_CREAT | O_TRUNC | O_RDWR, 0666);
  if (fd < 0) {
    printf("MSFS open failed: %d\n", fd);
    for (;;) { }
  }
  written = write(fd, message, sizeof(message) - 1u);
  close_result = close(fd);

  psp_fd = sceIoOpen("ms0:/vitamips.txt", PSP_O_RDONLY, 0);
  position = psp_fd >= 0 ? sceIoLseek(psp_fd, 0, PSP_SEEK_SET) : -1;
  read_count = position == 0
                   ? sceIoRead(psp_fd, buffer, sizeof(buffer) - 1u)
                   : -1;
  psp_close_result = psp_fd >= 0 ? sceIoClose(psp_fd) : -1;

  if (written == (int)sizeof(message) - 1 &&
      read_count == (int)sizeof(message) - 1 &&
      memcmp(buffer, message, sizeof(message) - 1u) == 0 &&
      close_result == 0 && psp_close_result == 0) {
    buffer[read_count] = 0;
    printf("MSFS round trip PASS: %s", buffer);
  } else {
    printf("MSFS I/O failed: write=%d read=%d close=%d pspfd=%d pos=%lld "
           "pspclose=%d\n",
           written, read_count, close_result, (int)psp_fd,
           (long long)position, psp_close_result);
  }
  for (;;) { }
  return 0;
}
