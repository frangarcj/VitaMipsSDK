#ifndef VITAMIPS_MIPS_MSFS_H
#define VITAMIPS_MIPS_MSFS_H

#include <stddef.h>
#include <stdint.h>
#include <vitamips/msfs.h>

int vitamips_msfs_open(const char *path, uint32_t flags, uint32_t mode);
int vitamips_msfs_close(int handle);
int vitamips_msfs_read(int handle, void *buffer, uint32_t size);
int vitamips_msfs_write(int handle, const void *buffer, uint32_t size);
int64_t vitamips_msfs_lseek(int handle, int64_t offset, int whence);
int vitamips_msfs_mkdir(const char *path, uint32_t mode);
int vitamips_msfs_rmdir(const char *path);
int vitamips_msfs_rename(const char *old_path, const char *new_path);
int vitamips_msfs_remove(const char *path);
int vitamips_msfs_getstat(const char *path, VitaMipsMsfsStat *stat);
int vitamips_msfs_dopen(const char *path);
int vitamips_msfs_dclose(int handle);
int vitamips_msfs_dread(int handle, VitaMipsMsfsDirent *dirent);
int vitamips_msfs_chstat(const char *path, const VitaMipsMsfsStat *stat,
                         uint32_t bits);
int vitamips_msfs_chdir(const char *path);

#endif
