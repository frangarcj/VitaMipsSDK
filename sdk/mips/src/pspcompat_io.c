#include <stdint.h>
#include <string.h>

#include <pspiofilemgr.h>
#include <pspiofilemgr_devctl.h>

#include <vitamips/mips/msfs.h>

typedef struct VitaMipsAsyncResult {
  SceInt64 result;
  int ready;
} VitaMipsAsyncResult;

static VitaMipsAsyncResult g_async[32];

static VitaMipsAsyncResult *async_slot(SceUID fd)
{
  if (fd < 3 || (uint32_t)(fd - 3) >= 32u)
    return 0;
  return &g_async[fd - 3];
}

static int store_async(SceUID fd, SceInt64 result)
{
  VitaMipsAsyncResult *slot = async_slot(fd);
  if (!slot)
    return -9;
  if (slot->ready)
    return -16;
  slot->result = result;
  slot->ready = 1;
  return 0;
}

static int take_async(SceUID fd, SceInt64 *result)
{
  VitaMipsAsyncResult *slot = async_slot(fd);
  if (!slot || !result)
    return -22;
  if (!slot->ready)
    return -11;
  *result = slot->result;
  slot->ready = 0;
  return 0;
}

static int async_busy(SceUID fd)
{
  VitaMipsAsyncResult *slot = async_slot(fd);
  return slot && slot->ready;
}

SceUID sceIoOpen(const char *file, int flags, SceMode mode)
{
  SceUID fd = (SceUID)vitamips_msfs_open(
      file, (uint32_t)flags, (uint32_t)mode);
  VitaMipsAsyncResult *slot = async_slot(fd);
  if (slot)
    slot->ready = 0;
  return fd;
}

int sceIoClose(SceUID fd)
{
  if (async_busy(fd))
    return -16;
  return vitamips_msfs_close((int)fd);
}

int sceIoRead(SceUID fd, void *data, SceSize size)
{
  if (async_busy(fd))
    return -16;
  return vitamips_msfs_read((int)fd, data, (uint32_t)size);
}

int sceIoWrite(SceUID fd, const void *data, SceSize size)
{
  if (async_busy(fd))
    return -16;
  return vitamips_msfs_write((int)fd, data, (uint32_t)size);
}

SceOff sceIoLseek(SceUID fd, SceOff offset, int whence)
{
  if (async_busy(fd))
    return -16;
  return (SceOff)vitamips_msfs_lseek((int)fd, (int64_t)offset, whence);
}

int sceIoLseek32(SceUID fd, int offset, int whence)
{
  return (int)vitamips_msfs_lseek((int)fd, offset, whence);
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

int sceIoDevctl(const char *device, unsigned int command,
                void *input, int input_size, void *output, int output_size)
{
  if (!device || input_size < 0 || output_size < 0)
    return -22;
  if (command == VITAMIPS_PSP_DEVCTL_GET_CAPACITY) {
    SceDevctlCmd *capacity = input;
    VitaMipsMsfsDevInfo wire;
    int result;
    if (!capacity || input_size < (int)sizeof(*capacity) ||
        !capacity->dev_inf || output || output_size)
      return -22;
    result = vitamips_msfs_devctl(
        !strcmp(device, "fatms0:") ? "ms0:" : device, command,
        0, 0, &wire, sizeof(wire));
    if (result < 0)
      return result;
    capacity->dev_inf->maxClusters = wire.max_clusters;
    capacity->dev_inf->freeClusters = wire.free_clusters;
    capacity->dev_inf->maxSectors = wire.max_sectors;
    capacity->dev_inf->sectorSize = wire.sector_size;
    capacity->dev_inf->sectorCount = wire.sector_count;
    return result;
  }
  return vitamips_msfs_devctl(
      !strcmp(device, "fatms0:") ? "ms0:" : device, command,
      input, (uint32_t)input_size, output, (uint32_t)output_size);
}

int sceIoIoctl(SceUID fd, unsigned int command, void *input, int input_size,
               void *output, int output_size)
{
  if (input_size < 0 || output_size < 0)
    return -22;
  if (async_busy(fd))
    return -16;
  return vitamips_msfs_ioctl((int)fd, command, input, (uint32_t)input_size,
                             output, (uint32_t)output_size);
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

SceUID sceIoOpenAsync(const char *file, int flags, SceMode mode)
{
  SceUID fd = sceIoOpen(file, flags, mode);
  if (fd < 0)
    return fd;
  if (store_async(fd, fd) < 0) {
    (void)sceIoClose(fd);
    return -16;
  }
  return fd;
}

int sceIoCloseAsync(SceUID fd)
{
  int result;
  if (!vitamips_msfs_is_file_handle((int)fd))
    return -9;
  if (async_slot(fd)->ready)
    return -16;
  result = sceIoClose(fd);
  return result < 0 ? result : store_async(fd, result);
}

int sceIoReadAsync(SceUID fd, void *data, SceSize size)
{
  int result;
  if (!vitamips_msfs_is_file_handle((int)fd))
    return -9;
  if (async_slot(fd)->ready)
    return -16;
  result = sceIoRead(fd, data, size);
  return store_async(fd, result);
}

int sceIoWriteAsync(SceUID fd, const void *data, SceSize size)
{
  int result;
  if (!vitamips_msfs_is_file_handle((int)fd))
    return -9;
  if (async_slot(fd)->ready)
    return -16;
  result = sceIoWrite(fd, data, size);
  return store_async(fd, result);
}

int sceIoLseekAsync(SceUID fd, SceOff offset, int whence)
{
  SceOff result;
  if (!vitamips_msfs_is_file_handle((int)fd))
    return -9;
  if (async_slot(fd)->ready)
    return -16;
  result = sceIoLseek(fd, offset, whence);
  return store_async(fd, result);
}

int sceIoLseek32Async(SceUID fd, int offset, int whence)
{
  return sceIoLseekAsync(fd, offset, whence);
}

int sceIoIoctlAsync(SceUID fd, unsigned int command,
                    void *input, int input_size,
                    void *output, int output_size)
{
  int result;
  if (!vitamips_msfs_is_file_handle((int)fd))
    return -9;
  if (async_slot(fd)->ready)
    return -16;
  result = sceIoIoctl(fd, command, input, input_size, output, output_size);
  return store_async(fd, result);
}

int sceIoWaitAsync(SceUID fd, SceInt64 *result)
{
  return take_async(fd, result);
}

int sceIoWaitAsyncCB(SceUID fd, SceInt64 *result)
{
  return take_async(fd, result);
}

int sceIoPollAsync(SceUID fd, SceInt64 *result)
{
  return take_async(fd, result);
}

int sceIoGetAsyncStat(SceUID fd, int poll, SceInt64 *result)
{
  (void)poll;
  return take_async(fd, result);
}

int sceIoCancel(SceUID fd)
{
  VitaMipsAsyncResult *slot = async_slot(fd);
  if (!slot)
    return -9;
  slot->ready = 0;
  return 0;
}

int sceIoChangeAsyncPriority(SceUID fd, int priority)
{
  (void)priority;
  return vitamips_msfs_is_file_handle((int)fd) ? 0 : -9;
}

int sceIoSetAsyncCallback(SceUID fd, SceUID callback, void *argument)
{
  (void)fd;
  (void)callback;
  (void)argument;
  return -38;
}
