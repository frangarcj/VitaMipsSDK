#include <psp2/io/dirent.h>
#include <psp2/io/devctl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/compat.h>

#include <stdio.h>
#include <string.h>

#include <vitamips/arm/vita/msfs.h>
#include <vitamips/msfs.h>

#define MSFS_EMFILE (-24)
#define MSFS_EBADF  (-9)
#define MSFS_ENOTSUP (-95)

static VitaMipsVitaMsfs *backend(void *context)
{
  return context;
}

static void *map_mips(void *context, uint32_t address, uint32_t size)
{
  return vitamips_vita_map_mips(backend(context)->platform, address, size);
}

static void prepare_input(void *context, void *address, uint32_t size)
{
  (void)context;
  vitamips_vita_cache_invalidate(address, size);
}

static void publish_output(void *context, void *address, uint32_t size)
{
  (void)context;
  vitamips_vita_cache_writeback(address, size);
}

static int vita_flags(uint32_t flags)
{
  int result;
  switch (flags & VITAMIPS_PSP_O_RDWR) {
  case VITAMIPS_PSP_O_RDONLY: result = SCE_O_RDONLY; break;
  case VITAMIPS_PSP_O_WRONLY: result = SCE_O_WRONLY; break;
  case VITAMIPS_PSP_O_RDWR: result = SCE_O_RDWR; break;
  default: return -1;
  }
  if (flags & VITAMIPS_PSP_O_NBLOCK) result |= SCE_O_NBLOCK;
  if (flags & VITAMIPS_PSP_O_APPEND) result |= SCE_O_APPEND;
  if (flags & VITAMIPS_PSP_O_CREAT) result |= SCE_O_CREAT;
  if (flags & VITAMIPS_PSP_O_TRUNC) result |= SCE_O_TRUNC;
  if (flags & VITAMIPS_PSP_O_EXCL) result |= SCE_O_EXCL;
  return result;
}

static int native_handle(VitaMipsVitaMsfs *msfs, int handle, int directory)
{
  uint32_t index;
  if (handle < 3)
    return MSFS_EBADF;
  index = (uint32_t)(handle - 3);
  if (index >= VITAMIPS_VITA_MSFS_MAX_HANDLES || !msfs->handles[index].used ||
      msfs->handles[index].directory != directory)
    return MSFS_EBADF;
  return msfs->handles[index].fd;
}

static int make_vita_path(VitaMipsVitaMsfs *msfs, const char *backend_path,
                          char *path, size_t capacity)
{
  int length;
  if (strchr(backend_path, ':'))
    length = snprintf(path, capacity, "%s", backend_path);
  else
    length = snprintf(path, capacity, "%s/%s", msfs->root, backend_path);
  return length < 0 || (size_t)length >= capacity ? -36 : 0;
}

static int msfs_open(void *context, const char *relative_path,
                     uint32_t flags, uint32_t mode)
{
  VitaMipsVitaMsfs *msfs = backend(context);
  char path[512];
  SceUID fd;
  uint32_t index;
  int translated = vita_flags(flags);
  if (translated < 0)
    return translated;
  if (make_vita_path(msfs, relative_path, path, sizeof(path)) < 0)
    return -36;
  fd = sceIoOpen(path, translated, (SceMode)mode);
  if (fd < 0)
    return fd;
  for (index = 0; index < VITAMIPS_VITA_MSFS_MAX_HANDLES; index++)
    if (!msfs->handles[index].used) {
      msfs->handles[index].used = 1;
      msfs->handles[index].fd = fd;
      msfs->handles[index].directory = 0;
      return (int)index + 3;
    }
  sceIoClose(fd);
  return MSFS_EMFILE;
}

static int msfs_close(void *context, int handle)
{
  VitaMipsVitaMsfs *msfs = backend(context);
  int fd = native_handle(msfs, handle, 0);
  int result;
  if (fd < 0)
    return fd;
  result = sceIoClose(fd);
  if (result >= 0)
    msfs->handles[(uint32_t)(handle - 3)].used = 0;
  return result;
}

static int msfs_read(void *context, int handle, void *buffer, uint32_t size)
{
  int fd = native_handle(backend(context), handle, 0);
  return fd < 0 ? fd : sceIoRead(fd, buffer, size);
}

static int msfs_write(void *context, int handle, const void *buffer,
                      uint32_t size)
{
  int fd = native_handle(backend(context), handle, 0);
  return fd < 0 ? fd : sceIoWrite(fd, buffer, size);
}

static int64_t msfs_lseek(void *context, int handle, int64_t offset, int whence)
{
  int fd = native_handle(backend(context), handle, 0);
  return fd < 0 ? fd : sceIoLseek(fd, offset, whence);
}

static int msfs_mkdir(void *context, const char *backend_path, uint32_t mode)
{
  VitaMipsVitaMsfs *msfs = backend(context);
  char path[512];
  int result = make_vita_path(msfs, backend_path, path, sizeof(path));
  return result < 0 ? result : sceIoMkdir(path, (SceMode)mode);
}

static int msfs_rmdir(void *context, const char *backend_path)
{
  VitaMipsVitaMsfs *msfs = backend(context);
  char path[512];
  int result = make_vita_path(msfs, backend_path, path, sizeof(path));
  return result < 0 ? result : sceIoRmdir(path);
}

static int msfs_rename(void *context, const char *old_backend_path,
                       const char *new_backend_path)
{
  VitaMipsVitaMsfs *msfs = backend(context);
  char old_path[512];
  char new_path[512];
  int result = make_vita_path(msfs, old_backend_path, old_path,
                              sizeof(old_path));
  if (result < 0)
    return result;
  result = make_vita_path(msfs, new_backend_path, new_path, sizeof(new_path));
  return result < 0 ? result : sceIoRename(old_path, new_path);
}

static int msfs_remove(void *context, const char *backend_path)
{
  VitaMipsVitaMsfs *msfs = backend(context);
  char path[512];
  int result = make_vita_path(msfs, backend_path, path, sizeof(path));
  return result < 0 ? result : sceIoRemove(path);
}

static void copy_datetime(VitaMipsMsfsDateTime *output,
                          const SceDateTime *input)
{
  output->year = input->year;
  output->month = input->month;
  output->day = input->day;
  output->hour = input->hour;
  output->minute = input->minute;
  output->second = input->second;
  output->microsecond = input->microsecond;
}

static void copy_native_stat(VitaMipsMsfsStat *output,
                             const SceIoStat *native)
{
  uint32_t index;
  output->mode = (uint32_t)native->st_mode;
  output->attr = native->st_attr;
  output->size = (int64_t)native->st_size;
  copy_datetime(&output->ctime, &native->st_ctime);
  copy_datetime(&output->atime, &native->st_atime);
  copy_datetime(&output->mtime, &native->st_mtime);
  for (index = 0; index < 6u; index++)
    output->private_data[index] = native->st_private[index];
}

static void copy_wire_datetime(SceDateTime *output,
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

static void copy_wire_stat(SceIoStat *output,
                           const VitaMipsMsfsStat *wire)
{
  uint32_t index;
  memset(output, 0, sizeof(*output));
  output->st_mode = (SceMode)wire->mode;
  output->st_attr = wire->attr;
  output->st_size = (SceOff)wire->size;
  copy_wire_datetime(&output->st_ctime, &wire->ctime);
  copy_wire_datetime(&output->st_atime, &wire->atime);
  copy_wire_datetime(&output->st_mtime, &wire->mtime);
  for (index = 0; index < 6u; index++)
    output->st_private[index] = wire->private_data[index];
}

static int msfs_getstat(void *context, const char *backend_path,
                        VitaMipsMsfsStat *output)
{
  VitaMipsVitaMsfs *msfs = backend(context);
  SceIoStat native;
  char path[512];
  int result = make_vita_path(msfs, backend_path, path, sizeof(path));
  if (result < 0)
    return result;
  memset(&native, 0, sizeof(native));
  result = sceIoGetstat(path, &native);
  if (result < 0)
    return result;
  copy_native_stat(output, &native);
  return result;
}

static int msfs_dopen(void *context, const char *backend_path)
{
  VitaMipsVitaMsfs *msfs = backend(context);
  char path[512];
  SceUID fd;
  uint32_t index;
  int result = make_vita_path(msfs, backend_path, path, sizeof(path));
  if (result < 0)
    return result;
  fd = sceIoDopen(path);
  if (fd < 0)
    return fd;
  for (index = 0; index < VITAMIPS_VITA_MSFS_MAX_HANDLES; index++)
    if (!msfs->handles[index].used) {
      msfs->handles[index].used = 1;
      msfs->handles[index].fd = fd;
      msfs->handles[index].directory = 1;
      return (int)index + 3;
    }
  sceIoDclose(fd);
  return MSFS_EMFILE;
}

static int msfs_dclose(void *context, int handle)
{
  VitaMipsVitaMsfs *msfs = backend(context);
  int fd = native_handle(msfs, handle, 1);
  int result;
  if (fd < 0)
    return fd;
  result = sceIoDclose(fd);
  if (result >= 0)
    msfs->handles[(uint32_t)(handle - 3)].used = 0;
  return result;
}

static int msfs_dread(void *context, int handle, VitaMipsMsfsDirent *output)
{
  int fd = native_handle(backend(context), handle, 1);
  SceIoDirent native;
  int result;
  if (fd < 0)
    return fd;
  memset(&native, 0, sizeof(native));
  result = sceIoDread(fd, &native);
  if (result <= 0)
    return result;
  copy_native_stat(&output->stat, &native.d_stat);
  memcpy(output->name, native.d_name, sizeof(output->name));
  output->private_address = 0;
  output->dummy = native.dummy;
  return result;
}

static int msfs_chstat(void *context, const char *backend_path,
                       const VitaMipsMsfsStat *wire, uint32_t bits)
{
  VitaMipsVitaMsfs *msfs = backend(context);
  SceIoStat native;
  char path[512];
  int result = make_vita_path(msfs, backend_path, path, sizeof(path));
  if (result < 0)
    return result;
  copy_wire_stat(&native, wire);
  return sceIoChstat(path, &native, (int)bits);
}

static int msfs_chdir(void *context, const char *backend_path)
{
  VitaMipsVitaMsfs *msfs = backend(context);
  char path[512];
  SceUID fd;
  int result = make_vita_path(msfs, backend_path, path, sizeof(path));
  if (result < 0)
    return result;

  /*
   * Vita's public user API has no sceIoChdir.  The current directory belongs
   * to the MIPS client, so validate the target with the equivalent directory
   * open and let the MIPS side commit its cwd only after this succeeds.
   */
  fd = sceIoDopen(path);
  if (fd < 0)
    return fd;
  return sceIoDclose(fd);
}

static void close_all(VitaMipsVitaMsfs *msfs)
{
  uint32_t index;
  for (index = 0; index < VITAMIPS_VITA_MSFS_MAX_HANDLES; index++)
    if (msfs->handles[index].used) {
      if (msfs->handles[index].directory)
        sceIoDclose(msfs->handles[index].fd);
      else
        sceIoClose(msfs->handles[index].fd);
      msfs->handles[index].used = 0;
    }
}

static int msfs_device_init(void *context, VitaMipsMsfsDeviceArg *arg)
{
  VitaMipsVitaMsfs *msfs = backend(context);
  (void)arg;
  if (!msfs->active) {
    memset(msfs->handles, 0, sizeof(msfs->handles));
    msfs->active = 1;
  }
  return 0;
}

static int msfs_device_exit(void *context, VitaMipsMsfsDeviceArg *arg)
{
  VitaMipsVitaMsfs *msfs = backend(context);
  (void)arg;
  close_all(msfs);
  msfs->active = 0;
  return 0;
}

static int msfs_devctl(void *context, const char *device, uint32_t command,
                       const void *input, uint32_t input_size,
                       void *output, uint32_t output_size)
{
  SceIoDevInfo native;
  VitaMipsMsfsDevInfo *wire = output;
  uint64_t cluster_size;
  uint64_t max_clusters;
  uint64_t free_clusters;
  int result;
  (void)context;
  (void)device;
  if (command != VITAMIPS_PSP_DEVCTL_GET_CAPACITY)
    return MSFS_ENOTSUP;
  if (input || input_size || !wire || output_size != sizeof(*wire))
    return -22;
  memset(&native, 0, sizeof(native));
  result = sceCompatGetDevInf(&native);
  if (result < 0)
    return result;
  cluster_size = native.cluster_size ? native.cluster_size : 32768u;
  max_clusters = (uint64_t)native.max_size / cluster_size;
  free_clusters = (uint64_t)native.free_size / cluster_size;
  if (max_clusters > 0xffffffffu)
    max_clusters = 0xffffffffu;
  if (free_clusters > max_clusters)
    free_clusters = max_clusters;
  wire->max_clusters = (uint32_t)max_clusters;
  wire->free_clusters = (uint32_t)free_clusters;
  wire->max_sectors = (uint32_t)max_clusters;
  wire->sector_size = 512;
  wire->sector_count = (int32_t)(cluster_size / 512u);
  if (wire->sector_count < 1)
    wire->sector_count = 1;
  return 0;
}

static int msfs_ioctl(void *context, int handle, uint32_t command,
                      const void *input, uint32_t input_size,
                      void *output, uint32_t output_size)
{
  int fd = native_handle(backend(context), handle, 0);
  if (fd < 0)
    return fd;
  if (command != VITAMIPS_PSP_IOCTL_FORWARD)
    return MSFS_ENOTSUP;
  return sceIoIoctl(fd, command, (void *)input, (int)input_size,
                    output, (int)output_size);
}

int vitamips_vita_msfs_init(VitaMipsVitaMsfs *msfs,
                            VitaMipsVitaPlatform *platform,
                            const char *root)
{
  return vitamips_vita_msfs_init_with_policy(
      msfs, platform, root, VITAMIPS_ARM_MSFS_CONFINED);
}

int vitamips_vita_msfs_init_with_policy(
    VitaMipsVitaMsfs *msfs, VitaMipsVitaPlatform *platform, const char *root,
    VitaMipsArmMsfsPathPolicy policy)
{
  if (!msfs || !platform || !root ||
      (policy != VITAMIPS_ARM_MSFS_CONFINED &&
       policy != VITAMIPS_ARM_MSFS_TRUSTED_NATIVE))
    return -1;
  memset(msfs, 0, sizeof(*msfs));
  msfs->platform = platform;
  msfs->root = root;
  msfs->service.map_mips = map_mips;
  msfs->service.prepare_input = prepare_input;
  msfs->service.publish_output = publish_output;
  msfs->service.path_policy = policy;
  msfs->service.requires_init = 1;
  msfs->service.ops.init = msfs_device_init;
  msfs->service.ops.exit = msfs_device_exit;
  msfs->service.ops.open = msfs_open;
  msfs->service.ops.close = msfs_close;
  msfs->service.ops.read = msfs_read;
  msfs->service.ops.write = msfs_write;
  msfs->service.ops.lseek = msfs_lseek;
  msfs->service.ops.mkdir = msfs_mkdir;
  msfs->service.ops.rmdir = msfs_rmdir;
  msfs->service.ops.rename = msfs_rename;
  msfs->service.ops.remove = msfs_remove;
  msfs->service.ops.getstat = msfs_getstat;
  msfs->service.ops.dopen = msfs_dopen;
  msfs->service.ops.dclose = msfs_dclose;
  msfs->service.ops.dread = msfs_dread;
  msfs->service.ops.chstat = msfs_chstat;
  msfs->service.ops.chdir = msfs_chdir;
  msfs->service.ops.devctl = msfs_devctl;
  msfs->service.ops.ioctl = msfs_ioctl;
  msfs->service.backend_context = msfs;
  return 0;
}

void vitamips_vita_msfs_finish(VitaMipsVitaMsfs *msfs)
{
  if (!msfs)
    return;
  close_all(msfs);
  msfs->active = 0;
  msfs->service.initialized = 0;
}
