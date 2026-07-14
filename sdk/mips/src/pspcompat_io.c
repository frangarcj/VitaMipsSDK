#include <stdint.h>

#include <pspiofilemgr.h>

#include <vitamips/mips/msfs.h>

SceUID sceIoOpen(const char *file, int flags, SceMode mode)
{
  return (SceUID)vitamips_msfs_open(file, (uint32_t)flags, (uint32_t)mode);
}

int sceIoClose(SceUID fd)
{
  return vitamips_msfs_close((int)fd);
}

int sceIoRead(SceUID fd, void *data, SceSize size)
{
  return vitamips_msfs_read((int)fd, data, (uint32_t)size);
}

int sceIoWrite(SceUID fd, const void *data, SceSize size)
{
  return vitamips_msfs_write((int)fd, data, (uint32_t)size);
}

SceOff sceIoLseek(SceUID fd, SceOff offset, int whence)
{
  return (SceOff)vitamips_msfs_lseek((int)fd, (int64_t)offset, whence);
}
