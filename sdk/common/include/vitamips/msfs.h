#ifndef VITAMIPS_MSFS_H
#define VITAMIPS_MSFS_H

#include <stdint.h>

#define VITAMIPS_MSFS_MODE             3u
#define VITAMIPS_MSFS_CHANNEL          0u
#define VITAMIPS_MSFS_MAX_TRANSFER     0x4000u
#define VITAMIPS_MSFS_MAX_PATH         0x4000u
#define VITAMIPS_MSFS_STAT_SIZE        0x58u
#define VITAMIPS_MSFS_DIRENT_SIZE      0x160u
#define VITAMIPS_MSFS_DEVICE_ARG_SIZE  0x0Cu
#define VITAMIPS_MSFS_DEVINFO_SIZE     0x14u

typedef struct VitaMipsMsfsDateTime {
  uint16_t year;
  uint16_t month;
  uint16_t day;
  uint16_t hour;
  uint16_t minute;
  uint16_t second;
  uint32_t microsecond;
} VitaMipsMsfsDateTime;

typedef struct VitaMipsMsfsStat {
  uint32_t mode;
  uint32_t attr;
  int64_t size;
  VitaMipsMsfsDateTime ctime;
  VitaMipsMsfsDateTime atime;
  VitaMipsMsfsDateTime mtime;
  uint32_t private_data[6];
} VitaMipsMsfsStat;

typedef struct VitaMipsMsfsDirent {
  VitaMipsMsfsStat stat;
  char name[256];
  uint32_t private_address;
  int32_t dummy;
} VitaMipsMsfsDirent;

typedef struct VitaMipsMsfsDeviceArg {
  uint32_t words[3];
} VitaMipsMsfsDeviceArg;

typedef struct VitaMipsMsfsDevInfo {
  uint32_t max_clusters;
  uint32_t free_clusters;
  uint32_t max_sectors;
  int32_t sector_size;
  int32_t sector_count;
} VitaMipsMsfsDevInfo;

_Static_assert(sizeof(VitaMipsMsfsDateTime) == 0x10,
               "MSFS datetime wire size");
_Static_assert(sizeof(VitaMipsMsfsStat) == VITAMIPS_MSFS_STAT_SIZE,
               "MSFS stat wire size");
_Static_assert(sizeof(VitaMipsMsfsDirent) == VITAMIPS_MSFS_DIRENT_SIZE,
               "MSFS dirent wire size");
_Static_assert(sizeof(VitaMipsMsfsDeviceArg) == VITAMIPS_MSFS_DEVICE_ARG_SIZE,
               "MSFS device argument wire size");
_Static_assert(sizeof(VitaMipsMsfsDevInfo) == VITAMIPS_MSFS_DEVINFO_SIZE,
               "MSFS device info wire size");

#define VITAMIPS_MSFS_CHSTAT           0xC5Du
#define VITAMIPS_MSFS_READ             0xC5Eu
#define VITAMIPS_MSFS_DOPEN            0xC5Fu
#define VITAMIPS_MSFS_DEVCTL           0xC60u
#define VITAMIPS_MSFS_RMDIR            0xC61u
#define VITAMIPS_MSFS_LSEEK            0xC62u
#define VITAMIPS_MSFS_INIT             0xC63u
#define VITAMIPS_MSFS_DCLOSE           0xC64u
#define VITAMIPS_MSFS_DREAD            0xC65u
#define VITAMIPS_MSFS_MKDIR            0xC66u
#define VITAMIPS_MSFS_OPEN             0xC67u
#define VITAMIPS_MSFS_RENAME           0xC68u
#define VITAMIPS_MSFS_GETSTAT          0xC69u
#define VITAMIPS_MSFS_WRITE            0xC6Au
#define VITAMIPS_MSFS_CLOSE            0xC6Bu
#define VITAMIPS_MSFS_REMOVE           0xC6Cu
#define VITAMIPS_MSFS_CHDIR            0xC6Du
#define VITAMIPS_MSFS_EXIT             0xC6Eu
#define VITAMIPS_MSFS_IOCTL            0xC6Fu

/* PSP open flags used by IoFileMgr and Sony's mode-3 producer. */
#define VITAMIPS_PSP_O_RDONLY          0x0001u
#define VITAMIPS_PSP_O_WRONLY          0x0002u
#define VITAMIPS_PSP_O_RDWR            0x0003u
#define VITAMIPS_PSP_O_NBLOCK          0x0004u
#define VITAMIPS_PSP_O_APPEND          0x0100u
#define VITAMIPS_PSP_O_CREAT           0x0200u
#define VITAMIPS_PSP_O_TRUNC           0x0400u
#define VITAMIPS_PSP_O_EXCL            0x0800u

#define VITAMIPS_PSP_S_IFMT            0xF000u
#define VITAMIPS_PSP_S_IFDIR           0x1000u
#define VITAMIPS_PSP_S_IFREG           0x2000u
#define VITAMIPS_PSP_S_IFLNK           0x4000u

/* Commands which Sony's kermit_msfs producer actually forwards to ARM. */
#define VITAMIPS_PSP_DEVCTL_GET_CAPACITY 0x02425818u
#define VITAMIPS_PSP_IOCTL_FORWARD       0x02415050u

/* Convert a negative Vita/PSP errno result to a positive Newlib errno. */
static inline int vitamips_msfs_decode_errno(int64_t result)
{
  uint32_t encoded;
  if (result >= 0)
    return 0;
  if (result >= -4095)
    return (int)-result;
  encoded = (uint32_t)result;
  if ((encoded & 0xffff0000u) == 0x80010000u &&
      (encoded & 0xffffu) != 0u && (encoded & 0xffffu) < 4096u)
    return (int)(encoded & 0xffffu);
  return 5;
}

#endif
