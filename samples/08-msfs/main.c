#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <pspiofilemgr.h>
#include <pspiofilemgr_devctl.h>
#include <psploadexec.h>

#include <vitamips/msfs.h>

#define TEST_SIZE (VITAMIPS_MSFS_MAX_TRANSFER + 257u)
#ifdef VITAMIPS_MSFS_TRUSTED
#define TEST_DIR "ux0:data/VitaMips/trusted-msfs-test"
#define TEST_PARENT "ux0:data/VitaMips"
#define TEST_PATH TEST_DIR "/original.bin"
#define TEST_RENAMED_PATH TEST_DIR "/renamed.bin"
#else
#define TEST_DIR "ms0:/vitamips-test"
#define TEST_PARENT "ms0:/"
#define TEST_PATH TEST_DIR "/original.bin"
#define TEST_RENAMED_PATH TEST_DIR "/renamed.bin"
#endif
#define REL_PATH "original.bin"
#define REL_RENAMED_PATH "renamed.bin"

int main(void)
{
  static unsigned char source[TEST_SIZE];
  static unsigned char buffer[TEST_SIZE];
  uint32_t index;
  FILE *stream;
  SceUID psp_fd;
  SceUID dir_fd;
  SceIoStat psp_stat;
  SceIoDirent dirent;
  struct stat libc_stat;
  struct stat fd_stat;
  SceDevInf dev_info;
  SceDevctlCmd capacity_command;
  SceInt64 async_result;
  size_t written;
  size_t stdio_read_count;
  int read_count;
  int close_result;
  int read_close_result;
  int stdio_match;
  int psp_close_result;
  int fstat_result;
  int async_submit_result;
  int async_wait_result;
  int devctl_result;
  int ioctl_reject_result;
  int missing_stat_result;
  int missing_errno;
  int mkdir_result;
  int chdir_result;
  int rename_result;
  int getstat_result;
  int chstat_result;
  int stat_result;
  int dread_result;
  int dclose_result;
  int found_entry;
  int dirent_private_ok;
  int dir_reads;
  int remove_result;
  int parent_chdir_result;
  int rmdir_result;
  SceOff position;

  for (index = 0; index < TEST_SIZE; index++)
    source[index] = (unsigned char)(index * 37u + 11u);

  (void)sceIoRemove(TEST_PATH);
  (void)sceIoRemove(TEST_RENAMED_PATH);
  (void)sceIoRmdir(TEST_DIR);
  mkdir_result = sceIoMkdir(TEST_DIR, 0777);
  chdir_result = sceIoChdir(TEST_DIR);
  errno = 0;
  missing_stat_result = stat("definitely-missing.bin", &libc_stat);
  missing_errno = errno;

  stream = fopen(REL_PATH, "wb");
  if (!stream) {
    printf("MSFS fopen write failed\n");
    for (;;) { }
  }
  written = fwrite(source, 1, sizeof(source), stream);
  close_result = fclose(stream);

  rename_result = sceIoRename(REL_PATH, REL_RENAMED_PATH);
  memset(&psp_stat, 0, sizeof(psp_stat));
  memset(&libc_stat, 0, sizeof(libc_stat));
  getstat_result = sceIoGetstat(REL_RENAMED_PATH, &psp_stat);
  chstat_result = getstat_result == 0
                      ? sceIoChstat(REL_RENAMED_PATH, &psp_stat, 1)
                      : -1;
  stat_result = stat(REL_RENAMED_PATH, &libc_stat);

  dir_fd = sceIoDopen(TEST_DIR);
  dread_result = dir_fd >= 0 ? 1 : -1;
  found_entry = 0;
  dirent_private_ok = 0;
  dir_reads = 0;
  while (dread_result > 0 && dir_reads < 32) {
    memset(&dirent, 0, sizeof(dirent));
    dread_result = sceIoDread(dir_fd, &dirent);
    dir_reads++;
    if (dread_result > 0 && strcmp(dirent.d_name, "renamed.bin") == 0) {
      found_entry = 1;
      dirent_private_ok = dirent.d_private == 0;
    }
  }
  dclose_result = dir_fd >= 0 ? sceIoDclose(dir_fd) : -1;

  stream = fopen(REL_RENAMED_PATH, "rb");
  if (!stream) {
    printf("MSFS fopen read failed\n");
    for (;;) { }
  }
  stdio_read_count = fread(buffer, 1, sizeof(buffer), stream);
  read_close_result = fclose(stream);
  stdio_match = stdio_read_count == sizeof(source) &&
                memcmp(buffer, source, sizeof(source)) == 0;
  memset(buffer, 0, sizeof(buffer));

  psp_fd = sceIoOpen(REL_RENAMED_PATH, PSP_O_RDONLY, 0);
  position = psp_fd >= 0 ? sceIoLseek(psp_fd, 0, PSP_SEEK_SET) : -1;
  read_count = position == 0
                   ? sceIoRead(psp_fd, buffer, sizeof(buffer))
                   : -1;
  memset(&fd_stat, 0, sizeof(fd_stat));
  fstat_result = psp_fd >= 0 ? fstat((int)psp_fd, &fd_stat) : -1;
  async_result = -1;
  async_submit_result = psp_fd >= 0
                            ? sceIoLseekAsync(psp_fd, 0, PSP_SEEK_SET) : -1;
  async_wait_result = async_submit_result == 0
                          ? sceIoWaitAsync(psp_fd, &async_result) : -1;
  memset(&dev_info, 0, sizeof(dev_info));
  capacity_command.dev_inf = &dev_info;
  devctl_result = sceIoDevctl("fatms0:", VITAMIPS_PSP_DEVCTL_GET_CAPACITY,
                             &capacity_command, sizeof(capacity_command),
                             0, 0);
  ioctl_reject_result = psp_fd >= 0
                            ? sceIoIoctl(psp_fd, 0, 0, 0, 0, 0) : 0;
  psp_close_result = psp_fd >= 0 ? sceIoClose(psp_fd) : -1;
  remove_result = sceIoRemove(REL_RENAMED_PATH);
  parent_chdir_result = sceIoChdir(TEST_PARENT);
  rmdir_result = sceIoRmdir(TEST_DIR);

  if (mkdir_result == 0 && chdir_result == 0 &&
      missing_stat_result == -1 && missing_errno == ENOENT &&
      written == sizeof(source) &&
      close_result == 0 && rename_result == 0 &&
      getstat_result == 0 && chstat_result == 0 &&
      psp_stat.st_size == (SceOff)sizeof(source) &&
      FIO_S_ISREG(psp_stat.st_mode) && stat_result == 0 &&
      libc_stat.st_size == (off_t)sizeof(source) &&
      S_ISREG(libc_stat.st_mode) &&
      found_entry && dirent_private_ok && dread_result == 0 &&
      dclose_result == 0 &&
      stdio_match && read_close_result == 0 &&
      read_count == (int)sizeof(source) &&
      memcmp(buffer, source, sizeof(source)) == 0 &&
      fstat_result == 0 && fd_stat.st_size == (off_t)sizeof(source) &&
      S_ISREG(fd_stat.st_mode) &&
      async_submit_result == 0 && async_wait_result == 0 &&
      async_result == 0 && devctl_result == 0 &&
      dev_info.maxClusters > 0 && dev_info.freeClusters <= dev_info.maxClusters &&
      dev_info.sectorSize > 0 && dev_info.sectorCount > 0 &&
      ioctl_reject_result < 0 &&
      psp_close_result == 0 && remove_result == 0 &&
      parent_chdir_result == 0 && rmdir_result == 0) {
    printf("MSFS round trip PASS: %u bytes, stdio/sceIo/path ops\n",
           (unsigned)sizeof(source));
  } else {
    printf("MSFS I/O failed: mkdir/chdir=%d/%d missing=%d/%d "
           "write=%u close=%d rename=%d "
           "getstat/chstat=%d/%d/%lld stat=%d/%lld dir=%d/%d/%d fread=%u "
           "fclose=%d read=%d fstat=%d/%lld async=%d/%d/%lld "
           "devctl=%d/%u/%u ioctl=%d "
           "pspclose=%d remove=%d parent/rmdir=%d/%d\n",
           mkdir_result, chdir_result, missing_stat_result, missing_errno,
           (unsigned)written, close_result,
           rename_result, getstat_result, chstat_result,
           (long long)psp_stat.st_size,
           stat_result, (long long)libc_stat.st_size,
           (int)dir_fd, found_entry, dclose_result,
           (unsigned)stdio_read_count, read_close_result, read_count,
           fstat_result, (long long)fd_stat.st_size,
           async_submit_result, async_wait_result, (long long)async_result,
           devctl_result, (unsigned)dev_info.maxClusters,
           (unsigned)dev_info.freeClusters,
           ioctl_reject_result,
           psp_close_result, remove_result, parent_chdir_result, rmdir_result);
  }
  sceKernelExitGame();
  return 0;
}
