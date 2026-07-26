#include <stdint.h>
#include <string.h>

#include <vitamips/mips/msfs.h>
#include <vitamips/mips/module.h>
#include <vitamips/mips/runtime.h>
#include <vitamips/msfs.h>
#include <vitamips/rpc.h>

/* Private staging storage: the runtime copies this into channel 0's own
   stable slot, draining GE's in-flight owner first if one is active, so
   MSFS can never overwrite bytes GE (or control) is still using. */
static VitaMipsKermitRequest g_request_storage;
static volatile VitaMipsKermitRequest *const request =
    (volatile VitaMipsKermitRequest *)&g_request_storage;
static uint8_t g_msfs_bounce[3][VITAMIPS_MSFS_MAX_TRANSFER]
    __attribute__((aligned(64)));
static VitaMipsMsfsDeviceArg g_msfs_device_arg __attribute__((aligned(64)));
static char g_msfs_cwd[512];
static char g_msfs_handle_path[32][512];
static int g_msfs_initialized;

static volatile uint8_t *bounce_buffer(uint32_t index)
{
  uintptr_t physical = (uintptr_t)g_msfs_bounce[index] & 0x1fffffffu;
  return (volatile uint8_t *)(physical | 0xa0000000u);
}

static void copy_to_bounce_at(const void *source, uint32_t size,
                              uint32_t bounce_index)
{
  const uint8_t *input = source;
  volatile uint8_t *output = bounce_buffer(bounce_index);
  uint32_t index;
  for (index = 0; index < size; index++)
    output[index] = input[index];
  __asm__ volatile ("sync" ::: "memory");
}

static void copy_to_bounce(const void *source, uint32_t size)
{
  copy_to_bounce_at(source, size, 0);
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

static int64_t raw_call(uint32_t command)
{
  uint64_t response;
  int result = vitamips_kermit_request(VITAMIPS_MSFS_MODE, command,
                                       VITAMIPS_MSFS_CHANNEL, request,
                                       &response);
  return result == VITAMIPS_MIPS_OK ? (int64_t)response : -5;
}

static volatile VitaMipsMsfsDeviceArg *device_arg_uncached(void)
{
  uintptr_t physical = (uintptr_t)&g_msfs_device_arg & 0x1fffffffu;
  return (volatile VitaMipsMsfsDeviceArg *)(physical | 0xa0000000u);
}

int vitamips_msfs_device_init(VitaMipsMsfsDeviceArg *arg)
{
  volatile VitaMipsMsfsDeviceArg *wire = device_arg_uncached();
  uint32_t index;
  int result;
  if (g_msfs_initialized)
    return 0;
  for (index = 0; index < 3u; index++)
    wire->words[index] = arg ? arg->words[index] : 0;
  __asm__ volatile ("sync" ::: "memory");
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)wire;
  result = (int)raw_call(VITAMIPS_MSFS_INIT);
  if (result < 0)
    return result;
  if (arg)
    for (index = 0; index < 3u; index++)
      arg->words[index] = wire->words[index];
  g_msfs_initialized = 1;
  return result;
}

int vitamips_msfs_device_exit(VitaMipsMsfsDeviceArg *arg)
{
  volatile VitaMipsMsfsDeviceArg *wire = device_arg_uncached();
  uint32_t index;
  int result;
  if (!g_msfs_initialized)
    return 0;
  for (index = 0; index < 3u; index++)
    wire->words[index] = arg ? arg->words[index] : 0;
  __asm__ volatile ("sync" ::: "memory");
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)wire;
  result = (int)raw_call(VITAMIPS_MSFS_EXIT);
  if (result < 0)
    return result;
  if (arg)
    for (index = 0; index < 3u; index++)
      arg->words[index] = wire->words[index];
  g_msfs_initialized = 0;
  for (index = 0; index < 32u; index++)
    g_msfs_handle_path[index][0] = '\0';
  return result;
}

static int ensure_initialized(void)
{
  return g_msfs_initialized ? 0 : vitamips_msfs_device_init(0);
}

static int msfs_module_start(void *context)
{
  (void)context;
  return 0;
}

static void msfs_module_stop(void *context)
{
  (void)context;
  (void)vitamips_msfs_device_exit(0);
}

VITAMIPS_DEFINE_MODULE(g_msfs_module, "msfs", 200,
                       msfs_module_start, msfs_module_stop, 0);

static int copy_path(const char *path, uint32_t bounce_index,
                     volatile uint8_t **result)
{
  volatile uint8_t *bounce;
  uint32_t length = 0;
  uint32_t path_index = 0;
  uint32_t cwd_length = 0;
  int has_device = 0;
  if (!path || bounce_index >= 3u || !result)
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
  int result = ensure_initialized();
  uint32_t index;
  int handle;
  if (result < 0)
    return result;
  result = copy_path(path, 0, &bounce);
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)bounce;
  request->args[1] = flags;
  request->args[2] = mode;
  handle = (int)raw_call(VITAMIPS_MSFS_OPEN);
  if (handle >= 3 && (uint32_t)(handle - 3) < 32u) {
    index = 0;
    while (bounce[index] && index + 1u < sizeof(g_msfs_handle_path[0])) {
      g_msfs_handle_path[handle - 3][index] = (char)bounce[index];
      index++;
    }
    g_msfs_handle_path[handle - 3][index] = '\0';
  }
  return handle;
}

int vitamips_msfs_close(int handle)
{
  int result;
  if (handle < 3)
    return -9;
  result = ensure_initialized();
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)handle;
  result = (int)raw_call(VITAMIPS_MSFS_CLOSE);
  if (result >= 0 && (uint32_t)(handle - 3) < 32u)
    g_msfs_handle_path[handle - 3][0] = '\0';
  return result;
}

int vitamips_msfs_read(int handle, void *buffer, uint32_t size)
{
  uint8_t *output = buffer;
  uint32_t total = 0;
  int initialized;
  if (!buffer && size)
    return -22;
  if (handle < 3)
    return -9;
  if (size > 0x7fffffffu)
    return -22;
  initialized = ensure_initialized();
  if (initialized < 0)
    return initialized;
  while (total < size) {
    uint32_t chunk = size - total;
    int result;
    if (chunk > VITAMIPS_MSFS_MAX_TRANSFER)
      chunk = VITAMIPS_MSFS_MAX_TRANSFER;
    clear_request();
    request->args[0] = (uint32_t)handle;
    request->args[1] = (uint32_t)(uintptr_t)bounce_buffer(0);
    request->args[2] = chunk;
    result = (int)raw_call(VITAMIPS_MSFS_READ);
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
  int initialized;
  if (!buffer && size)
    return -22;
  if (size > 0x7fffffffu)
    return -22;
  if (handle < 3)
    return -9;
  initialized = ensure_initialized();
  if (initialized < 0)
    return initialized;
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
    result = (int)raw_call(VITAMIPS_MSFS_WRITE);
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
  int result;
  if (handle < 3)
    return -9;
  result = ensure_initialized();
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)handle;
  request->args[1] = (uint64_t)offset;
  request->args[2] = (uint32_t)whence;
  return raw_call(VITAMIPS_MSFS_LSEEK);
}

int vitamips_msfs_mkdir(const char *path, uint32_t mode)
{
  volatile uint8_t *bounce;
  int result = ensure_initialized();
  if (result < 0)
    return result;
  result = copy_path(path, 0, &bounce);
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)bounce;
  request->args[1] = mode;
  return (int)raw_call(VITAMIPS_MSFS_MKDIR);
}

static int path_call(const char *path, uint32_t command)
{
  volatile uint8_t *bounce;
  int result = ensure_initialized();
  if (result < 0)
    return result;
  result = copy_path(path, 0, &bounce);
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)bounce;
  return (int)raw_call(command);
}

int vitamips_msfs_rmdir(const char *path)
{
  return path_call(path, VITAMIPS_MSFS_RMDIR);
}

int vitamips_msfs_rename(const char *old_path, const char *new_path)
{
  volatile uint8_t *old_bounce;
  volatile uint8_t *new_bounce;
  uint32_t handle_index;
  int call_result;
  int result = ensure_initialized();
  if (result < 0)
    return result;
  result = copy_path(old_path, 0, &old_bounce);
  if (result < 0)
    return result;
  result = copy_path(new_path, 1, &new_bounce);
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)old_bounce;
  request->args[1] = (uint32_t)(uintptr_t)new_bounce;
  call_result = (int)raw_call(VITAMIPS_MSFS_RENAME);
  if (call_result >= 0)
    for (handle_index = 0; handle_index < 32u; handle_index++)
      if (g_msfs_handle_path[handle_index][0] &&
          !strcmp(g_msfs_handle_path[handle_index],
                  (const char *)old_bounce)) {
        uint32_t path_index = 0;
        while (new_bounce[path_index] &&
               path_index + 1u < sizeof(g_msfs_handle_path[0])) {
          g_msfs_handle_path[handle_index][path_index] =
              (char)new_bounce[path_index];
          path_index++;
        }
        g_msfs_handle_path[handle_index][path_index] = '\0';
      }
  return call_result;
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
  result = ensure_initialized();
  if (result < 0)
    return result;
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
  result = (int)raw_call(VITAMIPS_MSFS_GETSTAT);
  if (result >= 0)
    copy_from_bounce_at(stat, sizeof(*stat), 1);
  return result;
}

int vitamips_msfs_dopen(const char *path)
{
  volatile uint8_t *bounce;
  int result = ensure_initialized();
  if (result < 0)
    return result;
  result = copy_path(path, 0, &bounce);
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)bounce;
  return (int)raw_call(VITAMIPS_MSFS_DOPEN);
}

int vitamips_msfs_dclose(int handle)
{
  int result;
  if (handle < 3)
    return -9;
  result = ensure_initialized();
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)handle;
  return (int)raw_call(VITAMIPS_MSFS_DCLOSE);
}

int vitamips_msfs_dread(int handle, VitaMipsMsfsDirent *dirent)
{
  volatile uint8_t *bounce;
  uint32_t index;
  int result;
  if (!dirent)
    return -22;
  if (handle < 3)
    return -9;
  result = ensure_initialized();
  if (result < 0)
    return result;
  bounce = bounce_buffer(1);
  for (index = 0; index < sizeof(*dirent); index++)
    bounce[index] = 0;
  __asm__ volatile ("sync" ::: "memory");
  clear_request();
  request->args[0] = (uint32_t)handle;
  request->args[1] = (uint32_t)(uintptr_t)bounce;
  result = (int)raw_call(VITAMIPS_MSFS_DREAD);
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
  result = ensure_initialized();
  if (result < 0)
    return result;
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
  return (int)raw_call(VITAMIPS_MSFS_CHSTAT);
}

int vitamips_msfs_chdir(const char *path)
{
  volatile uint8_t *bounce;
  uint32_t length = 0;
  int result = ensure_initialized();
  if (result < 0)
    return result;
  result = copy_path(path, 0, &bounce);
  if (result < 0)
    return result;
  while (bounce[length]) {
    if (length + 1u >= sizeof(g_msfs_cwd))
      return -36;
    length++;
  }
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)bounce;
  result = (int)raw_call(VITAMIPS_MSFS_CHDIR);
  if (result < 0)
    return result;
  for (length = 0; bounce[length]; length++)
    g_msfs_cwd[length] = (char)bounce[length];
  while (length > 5u && g_msfs_cwd[length - 1u] == '/')
    length--;
  g_msfs_cwd[length] = '\0';
  return result;
}

int vitamips_msfs_fstat(int handle, VitaMipsMsfsStat *stat)
{
  if (!stat)
    return -22;
  if (handle < 3 || (uint32_t)(handle - 3) >= 32u ||
      !g_msfs_handle_path[handle - 3][0])
    return -9;
  return vitamips_msfs_getstat(g_msfs_handle_path[handle - 3], stat);
}

int vitamips_msfs_is_file_handle(int handle)
{
  return handle >= 3 && (uint32_t)(handle - 3) < 32u &&
         g_msfs_handle_path[handle - 3][0] != '\0';
}

static int control_buffers(const void *input, uint32_t input_size,
                           void *output, uint32_t output_size,
                           uint32_t input_index, uint32_t output_index)
{
  if (input_size > VITAMIPS_MSFS_MAX_TRANSFER ||
      output_size > VITAMIPS_MSFS_MAX_TRANSFER ||
      (input_size && !input) || (output_size && !output))
    return -22;
  if (input_size)
    copy_to_bounce_at(input, input_size, input_index);
  if (output_size) {
    volatile uint8_t *bounce = bounce_buffer(output_index);
    uint32_t index;
    for (index = 0; index < output_size; index++)
      bounce[index] = 0;
    __asm__ volatile ("sync" ::: "memory");
  }
  return 0;
}

int vitamips_msfs_devctl(const char *device, uint32_t command,
                         const void *input, uint32_t input_size,
                         void *output, uint32_t output_size)
{
  volatile uint8_t *path_bounce;
  int result = ensure_initialized();
  if (result < 0)
    return result;
  result = copy_path(device, 0, &path_bounce);
  if (result < 0)
    return result;
  result = control_buffers(input, input_size, output, output_size, 1, 2);
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)path_bounce;
  request->args[1] = command;
  request->args[2] = input_size
                         ? (uint32_t)(uintptr_t)bounce_buffer(1) : 0;
  request->args[3] = input_size;
  request->args[4] = output_size
                         ? (uint32_t)(uintptr_t)bounce_buffer(2) : 0;
  request->args[5] = output_size;
  result = (int)raw_call(VITAMIPS_MSFS_DEVCTL);
  if (result >= 0 && output_size)
    copy_from_bounce_at(output, output_size, 2);
  return result;
}

int vitamips_msfs_ioctl(int handle, uint32_t command,
                        const void *input, uint32_t input_size,
                        void *output, uint32_t output_size)
{
  int result;
  if (handle < 3)
    return -9;
  result = ensure_initialized();
  if (result < 0)
    return result;
  result = control_buffers(input, input_size, output, output_size, 0, 1);
  if (result < 0)
    return result;
  clear_request();
  request->args[0] = (uint32_t)handle;
  request->args[1] = command;
  request->args[2] = input_size
                         ? (uint32_t)(uintptr_t)bounce_buffer(0) : 0;
  request->args[3] = input_size;
  request->args[4] = output_size
                         ? (uint32_t)(uintptr_t)bounce_buffer(1) : 0;
  request->args[5] = output_size;
  result = (int)raw_call(VITAMIPS_MSFS_IOCTL);
  if (result >= 0 && output_size)
    copy_from_bounce_at(output, output_size, 1);
  return result;
}
