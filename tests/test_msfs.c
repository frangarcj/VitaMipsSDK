#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/arm/services/msfs.h>
#include <vitamips/msfs.h>

static unsigned char memory[0x10000];
static char last_path[64];
static char second_path[64];
static uint32_t last_flags;
static uint32_t last_chstat_bits;
static uint32_t last_chstat_mode;
static int64_t last_chstat_size;
static int invalidates;
static int publishes;
static int lifecycle_active;

#define CHECK(expr) do { \
  if (!(expr)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
    return 1; \
  } \
} while (0)

static void *map_mips(void *context, uint32_t address, uint32_t size)
{
  (void)context;
  if (address > sizeof(memory) || size > sizeof(memory) - address)
    return 0;
  return memory + address;
}

static void prepare(void *context, void *address, uint32_t size)
{
  (void)context; (void)address; (void)size;
  invalidates++;
}

static void publish(void *context, void *address, uint32_t size)
{
  (void)context; (void)address; (void)size;
  publishes++;
}

static int backend_open(void *context, const char *path,
                        uint32_t flags, uint32_t mode)
{
  (void)context; (void)mode;
  strcpy(last_path, path);
  last_flags = flags;
  return 7;
}

static int backend_init(void *context, VitaMipsMsfsDeviceArg *arg)
{
  (void)context;
  lifecycle_active = 1;
  arg->words[2] = 0x4d534653u;
  return 0;
}

static int backend_exit(void *context, VitaMipsMsfsDeviceArg *arg)
{
  (void)context;
  lifecycle_active = 0;
  arg->words[2] = 0;
  return 0;
}

static int backend_close(void *context, int handle)
{
  (void)context;
  return handle == 7 ? 0 : -9;
}

static int backend_read(void *context, int handle, void *buffer, uint32_t size)
{
  (void)context;
  if (handle != 7 || size < 3u)
    return -9;
  memcpy(buffer, "abc", 3);
  return 3;
}

static int backend_write(void *context, int handle, const void *buffer,
                         uint32_t size)
{
  (void)context;
  return handle == 7 && size == 3u && memcmp(buffer, "xyz", 3) == 0 ? 3 : -9;
}

static int64_t backend_lseek(void *context, int handle, int64_t offset,
                            int whence)
{
  (void)context;
  return handle == 7 && whence == 2 ? offset + 100 : -9;
}

static int backend_mkdir(void *context, const char *path, uint32_t mode)
{
  (void)context;
  strcpy(last_path, path);
  last_flags = mode;
  return 0;
}

static int backend_rmdir(void *context, const char *path)
{
  (void)context;
  strcpy(last_path, path);
  return 0;
}

static int backend_rename(void *context, const char *old_path,
                          const char *new_path)
{
  (void)context;
  strcpy(last_path, old_path);
  strcpy(second_path, new_path);
  return 0;
}

static int backend_remove(void *context, const char *path)
{
  (void)context;
  strcpy(last_path, path);
  return 0;
}

static int backend_getstat(void *context, const char *path,
                           VitaMipsMsfsStat *stat)
{
  (void)context;
  strcpy(last_path, path);
  memset(stat, 0, sizeof(*stat));
  stat->mode = VITAMIPS_PSP_S_IFREG | 0644u;
  stat->attr = 0x20u;
  stat->size = 0x123456789ll;
  stat->mtime.year = 2026;
  stat->mtime.month = 7;
  stat->mtime.day = 14;
  stat->private_data[5] = 0xfeedbeefu;
  return 0;
}

static int backend_dopen(void *context, const char *path)
{
  (void)context;
  strcpy(last_path, path);
  return 8;
}

static int backend_dclose(void *context, int handle)
{
  (void)context;
  return handle == 8 ? 0 : -9;
}

static int backend_dread(void *context, int handle,
                         VitaMipsMsfsDirent *dirent)
{
  (void)context;
  if (handle != 8)
    return -9;
  memset(dirent, 0, sizeof(*dirent));
  dirent->stat.mode = VITAMIPS_PSP_S_IFREG | 0644u;
  dirent->stat.size = 123;
  strcpy(dirent->name, "new.bin");
  dirent->private_address = 0;
  dirent->dummy = 7;
  return 1;
}

static int backend_chstat(void *context, const char *path,
                          const VitaMipsMsfsStat *stat, uint32_t bits)
{
  (void)context;
  strcpy(last_path, path);
  last_chstat_bits = bits;
  last_chstat_mode = stat->mode;
  last_chstat_size = stat->size;
  return 0;
}

static int backend_chdir(void *context, const char *path)
{
  (void)context;
  strcpy(last_path, path);
  return 0;
}

static int backend_devctl(void *context, const char *device,
                          uint32_t command, const void *input,
                          uint32_t input_size, void *output,
                          uint32_t output_size)
{
  VitaMipsMsfsDevInfo *info = output;
  (void)context;
  strcpy(last_path, device);
  last_flags = command;
  if (input || input_size || output_size != sizeof(*info))
    return -22;
  memset(info, 0, sizeof(*info));
  info->max_clusters = 1024;
  info->free_clusters = 768;
  info->max_sectors = 1024;
  info->sector_size = 512;
  info->sector_count = 64;
  return 0;
}

static int backend_ioctl(void *context, int handle, uint32_t command,
                         const void *input, uint32_t input_size,
                         void *output, uint32_t output_size)
{
  (void)context;
  last_flags = command;
  if (handle != 7 || input_size != 3u || output_size != 4u ||
      memcmp(input, "ctl", 3) != 0)
    return -22;
  memcpy(output, "done", 4);
  return 0;
}

int main(void)
{
  VitaMipsArmMsfsService service;
  VitaMipsKermitRequest request;
  const char *relative;
  uint64_t response;
  memset(&service, 0, sizeof(service));
  service.map_mips = map_mips;
  service.prepare_input = prepare;
  service.publish_output = publish;
  service.requires_init = 1;
  service.ops.init = backend_init;
  service.ops.exit = backend_exit;
  service.ops.open = backend_open;
  service.ops.close = backend_close;
  service.ops.read = backend_read;
  service.ops.write = backend_write;
  service.ops.lseek = backend_lseek;
  service.ops.mkdir = backend_mkdir;
  service.ops.rmdir = backend_rmdir;
  service.ops.rename = backend_rename;
  service.ops.remove = backend_remove;
  service.ops.getstat = backend_getstat;
  service.ops.dopen = backend_dopen;
  service.ops.dclose = backend_dclose;
  service.ops.dread = backend_dread;
  service.ops.chstat = backend_chstat;
  service.ops.chdir = backend_chdir;
  service.ops.devctl = backend_devctl;
  service.ops.ioctl = backend_ioctl;

  CHECK(sizeof(VitaMipsMsfsDateTime) == 0x10u);
  CHECK(sizeof(VitaMipsMsfsStat) == 0x58u);
  CHECK(sizeof(VitaMipsMsfsDirent) == 0x160u);
  CHECK(sizeof(VitaMipsMsfsDeviceArg) == 0x0cu);
  CHECK(sizeof(VitaMipsMsfsDevInfo) == 0x14u);
  CHECK(offsetof(VitaMipsMsfsStat, size) == 0x08u);
  CHECK(offsetof(VitaMipsMsfsStat, ctime) == 0x10u);
  CHECK(offsetof(VitaMipsMsfsStat, private_data) == 0x40u);
  CHECK(offsetof(VitaMipsMsfsDirent, name) == 0x58u);
  CHECK(offsetof(VitaMipsMsfsDirent, private_address) == 0x158u);

  CHECK(vitamips_arm_msfs_normalize_path("ms0:/games/demo.bin", 32,
                                         &relative) == 0);
  CHECK(strcmp(relative, "games/demo.bin") == 0);
  CHECK(vitamips_arm_msfs_normalize_path("ux0:data/a", 32, &relative) < 0);
  CHECK(vitamips_arm_msfs_normalize_path("ms0:/../escape", 32, &relative) < 0);
  CHECK(vitamips_arm_msfs_normalize_path("ms0:/a\\b", 32, &relative) < 0);
  CHECK(vitamips_arm_msfs_resolve_path(
            "ux0:/roms/game.bin", 32, VITAMIPS_ARM_MSFS_CONFINED,
            &relative) < 0);
  CHECK(vitamips_arm_msfs_resolve_path(
            "ux0:/roms/game.bin", 32, VITAMIPS_ARM_MSFS_TRUSTED_NATIVE,
            &relative) == 0);
  CHECK(strcmp(relative, "ux0:/roms/game.bin") == 0);
  CHECK(vitamips_arm_msfs_resolve_path(
            "ux0:/../tai/config.txt", 32,
            VITAMIPS_ARM_MSFS_TRUSTED_NATIVE, &relative) < 0);
  CHECK(vitamips_arm_msfs_resolve_path(
            "ux0:data/file.bin", 32, VITAMIPS_ARM_MSFS_TRUSTED_NATIVE,
            &relative) == 0);
  CHECK(strcmp(relative, "ux0:data/file.bin") == 0);
  CHECK(vitamips_arm_msfs_resolve_path(
            "ux0::data/file.bin", 32, VITAMIPS_ARM_MSFS_TRUSTED_NATIVE,
            &relative) < 0);
  CHECK(vitamips_arm_msfs_resolve_path(
            "ms0:/still/confined.bin", 32,
            VITAMIPS_ARM_MSFS_TRUSTED_NATIVE, &relative) == 0);
  CHECK(strcmp(relative, "still/confined.bin") == 0);

  strcpy((char *)memory + 0x100, "ms0:/games/demo.bin");
  memset(&request, 0, sizeof(request));
  request.command = VITAMIPS_MSFS_OPEN;
  request.args[0] = 0x100;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == -19);

  memset(memory + 0x80, 0, sizeof(VitaMipsMsfsDeviceArg));
  request.command = VITAMIPS_MSFS_INIT;
  request.args[0] = 0x80;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 0);
  CHECK(lifecycle_active == 1);
  CHECK(((VitaMipsMsfsDeviceArg *)(memory + 0x80))->words[2] ==
        0x4d534653u);
  CHECK(publishes == 1);

  strcpy((char *)memory + 0x100, "ms0:/games/demo.bin");
  memset(&request, 0, sizeof(request));
  request.command = VITAMIPS_MSFS_OPEN;
  request.args[0] = 0x100;
  request.args[1] = VITAMIPS_PSP_O_RDWR | VITAMIPS_PSP_O_CREAT;
  request.args[2] = 0777;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 7);
  CHECK(strcmp(last_path, "games/demo.bin") == 0);
  CHECK(last_flags == (VITAMIPS_PSP_O_RDWR | VITAMIPS_PSP_O_CREAT));

  service.path_policy = VITAMIPS_ARM_MSFS_TRUSTED_NATIVE;
  strcpy((char *)memory + 0x100, "ux0:/roms/game.bin");
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 7);
  CHECK(strcmp(last_path, "ux0:/roms/game.bin") == 0);
  service.path_policy = VITAMIPS_ARM_MSFS_CONFINED;

  request.command = VITAMIPS_MSFS_WRITE;
  request.args[0] = 7;
  request.args[1] = 0x200;
  request.args[2] = 3;
  memcpy(memory + 0x200, "xyz", 3);
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 3);

  request.command = VITAMIPS_MSFS_READ;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 3);
  CHECK(memcmp(memory + 0x200, "abc", 3) == 0);
  CHECK(publishes == 2);

  request.command = VITAMIPS_MSFS_LSEEK;
  request.args[0] = 7;
  request.args[1] = (uint64_t)-4;
  request.args[2] = 2;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 96);

  strcpy((char *)memory + 0x300, "ms0:/work");
  request.command = VITAMIPS_MSFS_MKDIR;
  request.args[0] = 0x300;
  request.args[1] = 0777;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 0);
  CHECK(strcmp(last_path, "work") == 0);

  strcpy((char *)memory + 0x300, "ms0:/work/new.bin");
  memset(memory + 0x500, 0xa5, sizeof(VitaMipsMsfsStat));
  request.command = VITAMIPS_MSFS_GETSTAT;
  request.args[0] = 0x300;
  request.args[1] = 0x500;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 0);
  CHECK(strcmp(last_path, "work/new.bin") == 0);
  {
    const VitaMipsMsfsStat *stat =
        (const VitaMipsMsfsStat *)(memory + 0x500);
    CHECK(stat->mode == (VITAMIPS_PSP_S_IFREG | 0644u));
    CHECK(stat->size == 0x123456789ll);
    CHECK(stat->mtime.year == 2026u);
    CHECK(stat->private_data[5] == 0xfeedbeefu);
  }
  CHECK(publishes == 3);

  request.command = VITAMIPS_MSFS_CHSTAT;
  request.args[0] = 0x300;
  request.args[1] = 0x500;
  request.args[2] = 1;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 0);
  CHECK(strcmp(last_path, "work/new.bin") == 0);
  CHECK(last_chstat_bits == 1u);
  CHECK(last_chstat_mode == (VITAMIPS_PSP_S_IFREG | 0644u));
  CHECK(last_chstat_size == 0x123456789ll);

  request.args[1] = sizeof(memory) - sizeof(VitaMipsMsfsStat) + 1u;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == -22);

  strcpy((char *)memory + 0x300, "ms0:/work");
  request.command = VITAMIPS_MSFS_CHDIR;
  request.args[0] = 0x300;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 0);
  CHECK(strcmp(last_path, "work") == 0);

  strcpy((char *)memory + 0x300, "ms0:/work");
  request.command = VITAMIPS_MSFS_DOPEN;
  request.args[0] = 0x300;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 8);
  CHECK(strcmp(last_path, "work") == 0);

  memset(memory + 0x600, 0xa5, sizeof(VitaMipsMsfsDirent));
  request.command = VITAMIPS_MSFS_DREAD;
  request.args[0] = 8;
  request.args[1] = 0x600;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 1);
  {
    const VitaMipsMsfsDirent *dirent =
        (const VitaMipsMsfsDirent *)(memory + 0x600);
    CHECK(strcmp(dirent->name, "new.bin") == 0);
    CHECK(dirent->stat.size == 123);
    CHECK(dirent->private_address == 0u);
    CHECK(dirent->dummy == 7);
  }
  CHECK(publishes == 4);

  request.command = VITAMIPS_MSFS_DCLOSE;
  request.args[0] = 8;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 0);
  CHECK(last_flags == 0777);

  strcpy((char *)memory + 0x300, "ms0:/work/old.bin");
  strcpy((char *)memory + 0x400, "ms0:/work/new.bin");
  request.command = VITAMIPS_MSFS_RENAME;
  request.args[0] = 0x300;
  request.args[1] = 0x400;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 0);
  CHECK(strcmp(last_path, "work/old.bin") == 0);
  CHECK(strcmp(second_path, "work/new.bin") == 0);

  request.command = VITAMIPS_MSFS_REMOVE;
  request.args[0] = 0x400;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 0);
  CHECK(strcmp(last_path, "work/new.bin") == 0);

  request.command = VITAMIPS_MSFS_RMDIR;
  request.args[0] = 0x300;
  strcpy((char *)memory + 0x300, "ms0:/work");
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 0);
  CHECK(strcmp(last_path, "work") == 0);

  strcpy((char *)memory + 0x300, "ms0:");
  memset(memory + 0x700, 0xa5, sizeof(VitaMipsMsfsDevInfo));
  request.command = VITAMIPS_MSFS_DEVCTL;
  request.args[0] = 0x300;
  request.args[1] = VITAMIPS_PSP_DEVCTL_GET_CAPACITY;
  request.args[2] = 0;
  request.args[3] = 0;
  request.args[4] = 0x700;
  request.args[5] = sizeof(VitaMipsMsfsDevInfo);
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 0);
  CHECK(strcmp(last_path, "") == 0);
  CHECK(((VitaMipsMsfsDevInfo *)(memory + 0x700))->free_clusters == 768u);
  CHECK(publishes == 5);

  memcpy(memory + 0x800, "ctl", 3);
  memset(memory + 0x900, 0, 4);
  request.command = VITAMIPS_MSFS_IOCTL;
  request.args[0] = 7;
  request.args[1] = VITAMIPS_PSP_IOCTL_FORWARD;
  request.args[2] = 0x800;
  request.args[3] = 3;
  request.args[4] = 0x900;
  request.args[5] = 4;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 0);
  CHECK(memcmp(memory + 0x900, "done", 4) == 0);
  CHECK(publishes == 6);

  request.command = VITAMIPS_MSFS_CLOSE;
  request.args[0] = 7;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 0);
  CHECK(invalidates >= 2);

  memset(memory + 0xa00, 0, sizeof(VitaMipsMsfsDeviceArg));
  request.command = VITAMIPS_MSFS_EXIT;
  request.args[0] = 0xa00;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 0);
  CHECK(lifecycle_active == 0);
  CHECK(publishes == 7);
  request.command = VITAMIPS_MSFS_CLOSE;
  request.args[0] = 7;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == -19);

  CHECK(vitamips_msfs_decode_errno(-9) == 9);
  CHECK(vitamips_msfs_decode_errno((int32_t)0x80010002u) == 2);
  CHECK(vitamips_msfs_decode_errno((int32_t)0x8001001cu) == 28);
  CHECK(vitamips_msfs_decode_errno((int32_t)0x80020001u) == 5);
  puts("ok: Sony mode-3 MSFS core and confined/trusted path policies");
  return 0;
}
