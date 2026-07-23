/* POSIX directory iteration over MSFS.
 *
 * Defining opendir/readdir/closedir here keeps Newlib's generic POSIX dir
 * objects (and their getdents/fcntl/dd-hash-lock dependencies) out of the
 * link entirely; the DIR handle wraps an MSFS directory descriptor instead
 * of a readable file descriptor.
 */

#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <vitamips/msfs.h>
#include <vitamips/mips/msfs.h>

DIR *opendir(const char *path)
{
  DIR *dir;
  struct dirent *entry;
  int handle;

  if (path == NULL || path[0] == '\0') {
    errno = EINVAL;
    return NULL;
  }
  handle = vitamips_msfs_dopen(path);
  if (handle < 0) {
    errno = vitamips_msfs_decode_errno(handle);
    return NULL;
  }
  dir = calloc(1, sizeof(*dir));
  entry = calloc(1, sizeof(*entry));
  if (dir == NULL || entry == NULL) {
    free(dir);
    free(entry);
    vitamips_msfs_dclose(handle);
    errno = ENOMEM;
    return NULL;
  }
  dir->dd_fd = handle;
  dir->dd_buf = (char *)entry;
  return dir;
}

struct dirent *readdir(DIR *dir)
{
  VitaMipsMsfsDirent wire;
  struct dirent *entry;
  int result;

  if (dir == NULL || dir->dd_buf == NULL) {
    errno = EBADF;
    return NULL;
  }
  result = vitamips_msfs_dread(dir->dd_fd, &wire);
  if (result < 0) {
    errno = vitamips_msfs_decode_errno(result);
    return NULL;
  }
  if (result == 0)
    return NULL;

  entry = (struct dirent *)dir->dd_buf;
  memset(entry, 0, sizeof(*entry));
  entry->d_fileno = (ino_t)++dir->dd_loc;
  entry->d_reclen = sizeof(*entry);
  entry->d_type =
      (wire.stat.mode & VITAMIPS_PSP_S_IFMT) == VITAMIPS_PSP_S_IFDIR ?
          DT_DIR : DT_REG;
  strncpy(entry->d_name, wire.name, sizeof(entry->d_name) - 1);
  return entry;
}

int closedir(DIR *dir)
{
  int result;

  if (dir == NULL) {
    errno = EBADF;
    return -1;
  }
  result = vitamips_msfs_dclose(dir->dd_fd);
  free(dir->dd_buf);
  free(dir);
  if (result < 0) {
    errno = vitamips_msfs_decode_errno(result);
    return -1;
  }
  return 0;
}
