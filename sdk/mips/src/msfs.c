#include <stdint.h>

#include <vitamips/mips/msfs.h>
#include <vitamips/mips/runtime.h>
#include <vitamips/msfs.h>
#include <vitamips/rpc.h>

static volatile VitaMipsKermitRequest *const request =
    (volatile VitaMipsKermitRequest *)VITAMIPS_REQUEST_BASE;
static uint8_t g_msfs_bounce[VITAMIPS_MSFS_MAX_TRANSFER]
    __attribute__((aligned(64)));

static volatile uint8_t *bounce_buffer(void)
{
  uintptr_t physical = (uintptr_t)g_msfs_bounce & 0x1fffffffu;
  return (volatile uint8_t *)(physical | 0xa0000000u);
}

static void copy_to_bounce(const void *source, uint32_t size)
{
  const uint8_t *input = source;
  volatile uint8_t *output = bounce_buffer();
  uint32_t index;
  for (index = 0; index < size; index++)
    output[index] = input[index];
  __asm__ volatile ("sync" ::: "memory");
}

static void copy_from_bounce(void *destination, uint32_t size)
{
  uint8_t *output = destination;
  volatile const uint8_t *input = bounce_buffer();
  uint32_t index;
  __asm__ volatile ("sync" ::: "memory");
  for (index = 0; index < size; index++)
    output[index] = input[index];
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

int vitamips_msfs_open(const char *path, uint32_t flags, uint32_t mode)
{
  volatile uint8_t *bounce = bounce_buffer();
  uint32_t length;
  if (!path)
    return -22;
  for (length = 0; length < VITAMIPS_MSFS_MAX_PATH; length++) {
    bounce[length] = (uint8_t)path[length];
    if (path[length] == '\0')
      break;
  }
  if (length == VITAMIPS_MSFS_MAX_PATH)
    return -36;
  __asm__ volatile ("sync" ::: "memory");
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
    request->args[1] = (uint32_t)(uintptr_t)bounce_buffer();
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
    request->args[1] = (uint32_t)(uintptr_t)bounce_buffer();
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
