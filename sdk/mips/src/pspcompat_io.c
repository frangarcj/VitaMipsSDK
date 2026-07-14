#include <stdint.h>
#include <string.h>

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

static void copy_psp_stat(SceIoStat *output, const VitaMipsMsfsStat *wire)
{
  uint32_t index;
  output->st_mode = (SceMode)wire->mode;
  output->st_attr = wire->attr;
  output->st_size = (SceOff)wire->size;
  copy_psp_datetime(&output->sce_st_ctime, &wire->ctime);
  copy_psp_datetime(&output->sce_st_atime, &wire->atime);
  copy_psp_datetime(&output->sce_st_mtime, &wire->mtime);
  for (index = 0; index < 6u; index++)
    output->st_private[index] = wire->private_data[index];
}

static void copy_wire_datetime(VitaMipsMsfsDateTime *output,
                               const ScePspDateTime *input)
{
  output->year = input->year;
  output->month = input->month;
  output->day = input->day;
  output->hour = input->hour;
  output->minute = input->minute;
  output->second = input->second;
  output->microsecond = input->microsecond;
}

static void copy_wire_stat(VitaMipsMsfsStat *output, const SceIoStat *input)
{
  uint32_t index;
  output->mode = (uint32_t)input->st_mode;
  output->attr = input->st_attr;
  output->size = (int64_t)input->st_size;
  copy_wire_datetime(&output->ctime, &input->sce_st_ctime);
  copy_wire_datetime(&output->atime, &input->sce_st_atime);
  copy_wire_datetime(&output->mtime, &input->sce_st_mtime);
  for (index = 0; index < 6u; index++)
    output->private_data[index] = input->st_private[index];
}

int sceIoGetstat(const char *file, SceIoStat *stat)
{
  VitaMipsMsfsStat wire;
  int result;
  if (!stat)
    return -22;
  result = vitamips_msfs_getstat(file, &wire);
  if (result < 0)
    return result;
  copy_psp_stat(stat, &wire);
  return result;
}

int sceIoChstat(const char *file, SceIoStat *stat, int bits)
{
  VitaMipsMsfsStat wire;
  if (!stat)
    return -22;
  copy_wire_stat(&wire, stat);
  return vitamips_msfs_chstat(file, &wire, (uint32_t)bits);
}

int sceIoChdir(const char *path)
{
  return vitamips_msfs_chdir(path);
}

SceUID sceIoDopen(const char *dirname)
{
  return (SceUID)vitamips_msfs_dopen(dirname);
}

int sceIoDclose(SceUID fd)
{
  return vitamips_msfs_dclose((int)fd);
}

int sceIoDread(SceUID fd, SceIoDirent *dir)
{
  VitaMipsMsfsDirent wire;
  int result;
  if (!dir)
    return -22;
  result = vitamips_msfs_dread((int)fd, &wire);
  if (result <= 0)
    return result;
  copy_psp_stat(&dir->d_stat, &wire.stat);
  memcpy(dir->d_name, wire.name, sizeof(dir->d_name));
  dir->d_private = 0;
  dir->dummy = wire.dummy;
  return result;
}
