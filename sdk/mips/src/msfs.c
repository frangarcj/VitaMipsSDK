#include <stdint.h>

#include <vitamips/mips/msfs.h>
#include <vitamips/mips/runtime.h>
#include <vitamips/msfs.h>
#include <vitamips/rpc.h>

static volatile VitaMipsKermitRequest *const request =
    (volatile VitaMipsKermitRequest *)VITAMIPS_REQUEST_BASE;
static uint8_t g_msfs_bounce[2][VITAMIPS_MSFS_MAX_TRANSFER]
    __attribute__((aligned(64)));
static char g_msfs_cwd[512];

static volatile uint8_t *bounce_buffer(uint32_t index)
{
  uintptr_t physical = (uintptr_t)g_msfs_bounce[index] & 0x1fffffffu;
  return (volatile uint8_t *)(physical | 0xa0000000u);
}

static void copy_to_bounce(const void *source, uint32_t size)
{
  const uint8_t *input = source;
  volatile uint8_t *output = bounce_buffer(0);
  uint32_t index;
  for (index = 0; index < size; index++)
    output[index] = input[index];
  __asm__ volatile ("sync" ::: "memory");
}

static void copy_from_bounce_at(void *destination, uint32_t size,
                                uint32_t bounce_index)
{
  uint8_t *output = destination;
  volatile const uint8_t *input = bounce_buffer(bounce_index);
  uint32_t index;
  __asm__ volatile ("sync" ::: "memory");
  for (index = 0; index < size; index++)
    output[index] = input[index];
}

static void copy_from_bounce(void *destination, uint32_t size)
{
  copy_from_bounce_at(destination, size, 0);
}

static void clear_request(void)
{
  volatile uint32_t *word = (volatile uint32_t *)request;
  uint32_t index;
  for (index = 0; index < sizeof(*request) / sizeof(*word); index++)
    word[index] = 0;
}

static int64_t call(uint32_t command)
{
  uint64_t response;
  int result = vitamips_kermit_request(VITAMIPS_MSFS_MODE, command,
                                       VITAMIPS_MSFS_CHANNEL, request,
                                       &response);
  return result == VITAMIPS_MIPS_OK ? (int64_t)response : -5;
}

static int copy_path(const char *path, uint32_t bounce_index,
                     volatile uint8_t **result)
{
  volatile uint8_t *bounce;
  uint32_t length = 0;
  uint32_t path_index = 0;
  uint32_t cwd_length = 0;
  int has_device = 0;
  if (!path || bounce_index >= 2u || !result)
    return -22;
  bounce = bounce_buffer(bounce_index);
  while (path[path_index]) {
    if (path[path_index] == ':') {
      has_device = 1;
      break;
    }
    path_index++;
  }
  if (!has_device) {
    if (!g_msfs_cwd[0]) {
      g_msfs_cwd[0] = 'm';
      g_msfs_cwd[1] = 's';
      g_msfs_cwd[2] = '0';
      g_msfs_cwd[3] = ':';
      g_msfs_cwd[4] = '/';
      g_msfs_cwd[5] = '\0';
    }
    while (g_msfs_cwd[cwd_length]) {
      if (length + 1u >= VITAMIPS_MSFS_MAX_PATH)
        return -36;
      bounce[length++] = (uint8_t)g_msfs_cwd[cwd_length++];
    }
    if (length && bounce[length - 1u] != '/')
      bounce[length++] = '/';
  }
  path_index = 0;
  while (path[path_index]) {
    if (length + 1u >= VITAMIPS_MSFS_MAX_PATH)
      return -36;
    bounce[length++] = (uint8_t)path[path_index++];
  }
  bounce[length] = 0;
  __asm__ volatile ("sync" ::: "memory");
  *result = bounce;
  return 0;
}

int vitamips_msfs_open(const char *path, uint32_t flags, uint32_t mode)
{
  volatile uint8_t *bounce;
  int result = copy_path(path, 0, &bounce);
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)bounce;
  request->args[1] = flags;
  request->args[2] = mode;
  return (int)call(VITAMIPS_MSFS_OPEN);
}

int vitamips_msfs_close(int handle)
{
  clear_request();
  request->args[0] = (uint32_t)handle;
  return (int)call(VITAMIPS_MSFS_CLOSE);
}

int vitamips_msfs_read(int handle, void *buffer, uint32_t size)
{
  uint8_t *output = buffer;
  uint32_t total = 0;
  if (!buffer && size)
    return -22;
  if (size > 0x7fffffffu)
    return -22;
  while (total < size) {
    uint32_t chunk = size - total;
    int result;
    if (chunk > VITAMIPS_MSFS_MAX_TRANSFER)
      chunk = VITAMIPS_MSFS_MAX_TRANSFER;
    clear_request();
    request->args[0] = (uint32_t)handle;
    request->args[1] = (uint32_t)(uintptr_t)bounce_buffer(0);
    request->args[2] = chunk;
    result = (int)call(VITAMIPS_MSFS_READ);
    if (result < 0)
      return result;
    if ((uint32_t)result > chunk)
      return -5;
    if (result > 0)
      copy_from_bounce(output + total, (uint32_t)result);
    total += (uint32_t)result;
    if ((uint32_t)result < chunk)
      break;
  }
  return (int)total;
}

int vitamips_msfs_write(int handle, const void *buffer, uint32_t size)
{
  const uint8_t *input = buffer;
  uint32_t total = 0;
  if (!buffer && size)
    return -22;
  if (size > 0x7fffffffu)
    return -22;
  while (total < size) {
    uint32_t chunk = size - total;
    int result;
    if (chunk > VITAMIPS_MSFS_MAX_TRANSFER)
      chunk = VITAMIPS_MSFS_MAX_TRANSFER;
    copy_to_bounce(input + total, chunk);
    clear_request();
    request->args[0] = (uint32_t)handle;
    request->args[1] = (uint32_t)(uintptr_t)bounce_buffer(0);
    request->args[2] = chunk;
    result = (int)call(VITAMIPS_MSFS_WRITE);
    if (result < 0)
      return result;
    if ((uint32_t)result > chunk)
      return -5;
    total += (uint32_t)result;
    if ((uint32_t)result < chunk)
      break;
  }
  return (int)total;
}

int64_t vitamips_msfs_lseek(int handle, int64_t offset, int whence)
{
  clear_request();
  request->args[0] = (uint32_t)handle;
  request->args[1] = (uint64_t)offset;
  request->args[2] = (uint32_t)whence;
  return call(VITAMIPS_MSFS_LSEEK);
}

int vitamips_msfs_mkdir(const char *path, uint32_t mode)
{
  volatile uint8_t *bounce;
  int result = copy_path(path, 0, &bounce);
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)bounce;
  request->args[1] = mode;
  return (int)call(VITAMIPS_MSFS_MKDIR);
}

static int path_call(const char *path, uint32_t command)
{
  volatile uint8_t *bounce;
  int result = copy_path(path, 0, &bounce);
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)bounce;
  return (int)call(command);
}

int vitamips_msfs_rmdir(const char *path)
{
  return path_call(path, VITAMIPS_MSFS_RMDIR);
}

int vitamips_msfs_rename(const char *old_path, const char *new_path)
{
  volatile uint8_t *old_bounce;
  volatile uint8_t *new_bounce;
  int result = copy_path(old_path, 0, &old_bounce);
  if (result < 0)
    return result;
  result = copy_path(new_path, 1, &new_bounce);
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)old_bounce;
  request->args[1] = (uint32_t)(uintptr_t)new_bounce;
  return (int)call(VITAMIPS_MSFS_RENAME);
}

int vitamips_msfs_remove(const char *path)
{
  return path_call(path, VITAMIPS_MSFS_REMOVE);
}

int vitamips_msfs_getstat(const char *path, VitaMipsMsfsStat *stat)
{
  volatile uint8_t *path_bounce;
  volatile uint8_t *stat_bounce;
  uint32_t index;
  int result;
  if (!stat)
    return -22;
  result = copy_path(path, 0, &path_bounce);
  if (result < 0)
    return result;
  stat_bounce = bounce_buffer(1);
  for (index = 0; index < sizeof(*stat); index++)
    stat_bounce[index] = 0;
  __asm__ volatile ("sync" ::: "memory");
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)path_bounce;
  request->args[1] = (uint32_t)(uintptr_t)stat_bounce;
  result = (int)call(VITAMIPS_MSFS_GETSTAT);
  if (result >= 0)
    copy_from_bounce_at(stat, sizeof(*stat), 1);
  return result;
}

int vitamips_msfs_dopen(const char *path)
{
  volatile uint8_t *bounce;
  int result = copy_path(path, 0, &bounce);
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)bounce;
  return (int)call(VITAMIPS_MSFS_DOPEN);
}

int vitamips_msfs_dclose(int handle)
{
  clear_request();
  request->args[0] = (uint32_t)handle;
  return (int)call(VITAMIPS_MSFS_DCLOSE);
}

int vitamips_msfs_dread(int handle, VitaMipsMsfsDirent *dirent)
{
  volatile uint8_t *bounce;
  uint32_t index;
  int result;
  if (!dirent)
    return -22;
  bounce = bounce_buffer(1);
  for (index = 0; index < sizeof(*dirent); index++)
    bounce[index] = 0;
  __asm__ volatile ("sync" ::: "memory");
  clear_request();
  request->args[0] = (uint32_t)handle;
  request->args[1] = (uint32_t)(uintptr_t)bounce;
  result = (int)call(VITAMIPS_MSFS_DREAD);
  if (result > 0)
    copy_from_bounce_at(dirent, sizeof(*dirent), 1);
  return result;
}

int vitamips_msfs_chstat(const char *path, const VitaMipsMsfsStat *stat,
                         uint32_t bits)
{
  volatile uint8_t *path_bounce;
  volatile uint8_t *stat_bounce;
  const uint8_t *source = (const uint8_t *)stat;
  uint32_t index;
  int result;
  if (!stat)
    return -22;
  result = copy_path(path, 0, &path_bounce);
  if (result < 0)
    return result;
  stat_bounce = bounce_buffer(1);
  for (index = 0; index < sizeof(*stat); index++)
    stat_bounce[index] = source[index];
  __asm__ volatile ("sync" ::: "memory");
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)path_bounce;
  request->args[1] = (uint32_t)(uintptr_t)stat_bounce;
  request->args[2] = bits;
  return (int)call(VITAMIPS_MSFS_CHSTAT);
}

int vitamips_msfs_chdir(const char *path)
{
  volatile uint8_t *bounce;
  uint32_t length = 0;
  int result = copy_path(path, 0, &bounce);
  if (result < 0)
    return result;
  while (bounce[length]) {
    if (length + 1u >= sizeof(g_msfs_cwd))
      return -36;
    length++;
  }
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)bounce;
  result = (int)call(VITAMIPS_MSFS_CHDIR);
  if (result < 0)
    return result;
  for (length = 0; bounce[length]; length++)
    g_msfs_cwd[length] = (char)bounce[length];
  while (length > 5u && g_msfs_cwd[length - 1u] == '/')
    length--;
  g_msfs_cwd[length] = '\0';
  return result;
}
