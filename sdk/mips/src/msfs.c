#include <stdint.h>

#include <vitamips/mips/msfs.h>
#include <vitamips/mips/runtime.h>
#include <vitamips/msfs.h>
#include <vitamips/rpc.h>

static volatile VitaMipsKermitRequest *const request =
    (volatile VitaMipsKermitRequest *)VITAMIPS_REQUEST_BASE;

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
  clear_request();
  request->args[0] = (uint32_t)(uintptr_t)path;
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
  if (size > VITAMIPS_MSFS_MAX_TRANSFER)
    size = VITAMIPS_MSFS_MAX_TRANSFER;
  clear_request();
  request->args[0] = (uint32_t)handle;
  request->args[1] = (uint32_t)(uintptr_t)buffer;
  request->args[2] = size;
  return (int)call(VITAMIPS_MSFS_READ);
}

int vitamips_msfs_write(int handle, const void *buffer, uint32_t size)
{
  if (size > VITAMIPS_MSFS_MAX_TRANSFER)
    size = VITAMIPS_MSFS_MAX_TRANSFER;
  clear_request();
  request->args[0] = (uint32_t)handle;
  request->args[1] = (uint32_t)(uintptr_t)buffer;
  request->args[2] = size;
  return (int)call(VITAMIPS_MSFS_WRITE);
}

int64_t vitamips_msfs_lseek(int handle, int64_t offset, int whence)
{
  clear_request();
  request->args[0] = (uint32_t)handle;
  request->args[1] = (uint64_t)offset;
  request->args[2] = (uint32_t)whence;
  return call(VITAMIPS_MSFS_LSEEK);
}
