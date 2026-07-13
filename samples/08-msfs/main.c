#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(void)
{
  static const char message[] = "VitaMips mode-3 MSFS\n";
  char buffer[sizeof(message)];
  int fd;
  int written;
  int read_count;

  fd = open("ms0:/vitamips.txt", O_CREAT | O_TRUNC | O_RDWR, 0666);
  if (fd < 0) {
    printf("MSFS open failed: %d\n", fd);
    for (;;) { }
  }
  written = write(fd, message, sizeof(message) - 1u);
  if (written >= 0 && lseek(fd, 0, SEEK_SET) >= 0)
    read_count = read(fd, buffer, sizeof(buffer) - 1u);
  else
    read_count = -1;
  if (read_count >= 0) {
    buffer[read_count] = 0;
    printf("MSFS round trip: %s", buffer);
  } else {
    printf("MSFS I/O failed: write=%d read=%d\n", written, read_count);
  }
  close(fd);
  for (;;) { }
  return 0;
}
