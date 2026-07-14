#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/arm/services/msfs.h>
#include <vitamips/msfs.h>

static unsigned char memory[0x10000];
static char last_path[64];
static uint32_t last_flags;
static int invalidates;
static int publishes;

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
  service.ops.open = backend_open;
  service.ops.close = backend_close;
  service.ops.read = backend_read;
  service.ops.write = backend_write;
  service.ops.lseek = backend_lseek;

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
  CHECK(publishes == 1);

  request.command = VITAMIPS_MSFS_LSEEK;
  request.args[0] = 7;
  request.args[1] = (uint64_t)-4;
  request.args[2] = 2;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 96);

  request.command = VITAMIPS_MSFS_CLOSE;
  CHECK(vitamips_arm_msfs_handle(&service, &request, &response) == 0);
  CHECK((int64_t)response == 0);
  CHECK(invalidates >= 2);
  puts("ok: Sony mode-3 MSFS core and confined/trusted path policies");
  return 0;
}
