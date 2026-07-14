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

int sceIoMkdir(const char *dir, SceMode mode)
{
  return vitamips_msfs_mkdir(dir, (uint32_t)mode);
}

int sceIoRmdir(const char *path)
{
  return vitamips_msfs_rmdir(path);
}

int sceIoRename(const char *oldname, const char *newname)
{
  return vitamips_msfs_rename(oldname, newname);
}

int sceIoRemove(const char *file)
{
  return vitamips_msfs_remove(file);
}

static void copy_psp_datetime(ScePspDateTime *output,
                              const VitaMipsMsfsDateTime *input)
{
  output->year = input->year;
  output->month = input->month;
  output->day = input->day;
  output->hour = input->hour;
  output->minute = input->minute;
  output->second = input->second;
  output->microsecond = input->microsecond;
}

int sceIoGetstat(const char *file, SceIoStat *stat)
{
  VitaMipsMsfsStat wire;
  uint32_t index;
  int result;
  if (!stat)
    return -22;
  result = vitamips_msfs_getstat(file, &wire);
  if (result < 0)
    return result;
  stat->st_mode = (SceMode)wire.mode;
  stat->st_attr = wire.attr;
  stat->st_size = (SceOff)wire.size;
  copy_psp_datetime(&stat->sce_st_ctime, &wire.ctime);
  copy_psp_datetime(&stat->sce_st_atime, &wire.atime);
  copy_psp_datetime(&stat->sce_st_mtime, &wire.mtime);
  for (index = 0; index < 6u; index++)
    stat->st_private[index] = wire.private_data[index];
  return result;
}
