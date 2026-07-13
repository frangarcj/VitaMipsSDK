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

#endif
