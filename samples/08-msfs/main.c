#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <pspiofilemgr.h>

#include <vitamips/msfs.h>

#define TEST_SIZE (VITAMIPS_MSFS_MAX_TRANSFER + 257u)
#ifdef VITAMIPS_MSFS_TRUSTED
#define TEST_DIR "ux0:data/VitaMips/trusted-msfs-test"
#define TEST_PATH TEST_DIR "/original.bin"
#define TEST_RENAMED_PATH TEST_DIR "/renamed.bin"
#else
#define TEST_DIR "ms0:/vitamips-test"
#define TEST_PATH TEST_DIR "/original.bin"
#define TEST_RENAMED_PATH TEST_DIR "/renamed.bin"
#endif

int main(void)
{
  static unsigned char source[TEST_SIZE];
  static unsigned char buffer[TEST_SIZE];
  uint32_t index;
  FILE *stream;
  SceUID psp_fd;
  SceIoStat psp_stat;
  struct stat libc_stat;
  size_t written;
  size_t stdio_read_count;
  int read_count;
  int close_result;
  int read_close_result;
  int stdio_match;
  int psp_close_result;
  int mkdir_result;
  int rename_result;
  int getstat_result;
  int stat_result;
  int remove_result;
  int rmdir_result;
  SceOff position;

  for (index = 0; index < TEST_SIZE; index++)
    source[index] = (unsigned char)(index * 37u + 11u);

  (void)sceIoRemove(TEST_PATH);
  (void)sceIoRemove(TEST_RENAMED_PATH);
  (void)sceIoRmdir(TEST_DIR);
  mkdir_result = sceIoMkdir(TEST_DIR, 0777);

  stream = fopen(TEST_PATH, "wb");
  if (!stream) {
    printf("MSFS fopen write failed\n");
    for (;;) { }
  }
  written = fwrite(source, 1, sizeof(source), stream);
  close_result = fclose(stream);

  rename_result = sceIoRename(TEST_PATH, TEST_RENAMED_PATH);
  memset(&psp_stat, 0, sizeof(psp_stat));
  memset(&libc_stat, 0, sizeof(libc_stat));
  getstat_result = sceIoGetstat(TEST_RENAMED_PATH, &psp_stat);
  stat_result = stat(TEST_RENAMED_PATH, &libc_stat);

  stream = fopen(TEST_RENAMED_PATH, "rb");
  if (!stream) {
    printf("MSFS fopen read failed\n");
    for (;;) { }
  }
  stdio_read_count = fread(buffer, 1, sizeof(buffer), stream);
  read_close_result = fclose(stream);
  stdio_match = stdio_read_count == sizeof(source) &&
                memcmp(buffer, source, sizeof(source)) == 0;
  memset(buffer, 0, sizeof(buffer));

  psp_fd = sceIoOpen(TEST_RENAMED_PATH, PSP_O_RDONLY, 0);
  position = psp_fd >= 0 ? sceIoLseek(psp_fd, 0, PSP_SEEK_SET) : -1;
  read_count = position == 0
                   ? sceIoRead(psp_fd, buffer, sizeof(buffer))
                   : -1;
  psp_close_result = psp_fd >= 0 ? sceIoClose(psp_fd) : -1;
  remove_result = sceIoRemove(TEST_RENAMED_PATH);
  rmdir_result = sceIoRmdir(TEST_DIR);

  if (mkdir_result == 0 && written == sizeof(source) &&
      close_result == 0 && rename_result == 0 &&
      getstat_result == 0 && psp_stat.st_size == (SceOff)sizeof(source) &&
      FIO_S_ISREG(psp_stat.st_mode) && stat_result == 0 &&
      libc_stat.st_size == (off_t)sizeof(source) &&
      S_ISREG(libc_stat.st_mode) &&
      stdio_match && read_close_result == 0 &&
      read_count == (int)sizeof(source) &&
      memcmp(buffer, source, sizeof(source)) == 0 &&
      psp_close_result == 0 && remove_result == 0 && rmdir_result == 0) {
    printf("MSFS round trip PASS: %u bytes, stdio/sceIo/path ops\n",
           (unsigned)sizeof(source));
  } else {
    printf("MSFS I/O failed: mkdir=%d write=%u close=%d rename=%d "
           "getstat=%d/%lld stat=%d/%lld fread=%u fclose=%d read=%d "
           "pspclose=%d remove=%d rmdir=%d\n",
           mkdir_result, (unsigned)written, close_result, rename_result,
           getstat_result, (long long)psp_stat.st_size,
           stat_result, (long long)libc_stat.st_size,
           (unsigned)stdio_read_count, read_close_result, read_count,
           psp_close_result, remove_result, rmdir_result);
  }
  for (;;) { }
  return 0;
}
