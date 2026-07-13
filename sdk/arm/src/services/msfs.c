#include <vitamips/arm/services/msfs.h>
#include <vitamips/msfs.h>

#include <stdint.h>

#define MSFS_EINVAL (-22)
#define MSFS_ENOSYS (-38)

static size_t bounded_length(const char *text, size_t capacity)
{
  size_t length;
  for (length = 0; length < capacity && text[length]; length++) { }
  return length;
}

int vitamips_arm_msfs_normalize_path(const char *path, size_t capacity,
                                     const char **relative_path)
{
  const char *cursor;
  size_t length;
  if (!path || !relative_path || capacity < 5u)
    return MSFS_EINVAL;
  length = bounded_length(path, capacity);
  if (length == capacity || path[0] != 'm' || path[1] != 's' ||
      path[2] != '0' || path[3] != ':')
    return MSFS_EINVAL;
  cursor = path + 4;
  while (*cursor == '/')
    cursor++;
  while (*cursor) {
    const char *component = cursor;
    size_t component_length = 0;
    while (*cursor && *cursor != '/') {
      if (*cursor == '\\' || *cursor == ':')
        return MSFS_EINVAL;
      component_length++;
      cursor++;
    }
    if ((component_length == 1u && component[0] == '.') ||
        (component_length == 2u && component[0] == '.' &&
         component[1] == '.'))
      return MSFS_EINVAL;
    while (*cursor == '/')
      cursor++;
  }
  *relative_path = path + 4;
  while (**relative_path == '/')
    (*relative_path)++;
  return 0;
}

static int map_path(VitaMipsArmMsfsService *service, uint32_t address,
                    const char **relative)
{
  char *path;
  if (!service->map_mips)
    return MSFS_EINVAL;
  path = service->map_mips(service->backend_context, address,
                           VITAMIPS_MSFS_MAX_PATH);
  if (!path)
    return MSFS_EINVAL;
  if (service->prepare_input)
    service->prepare_input(service->backend_context, path,
                           VITAMIPS_MSFS_MAX_PATH);
  return vitamips_arm_msfs_normalize_path(path, VITAMIPS_MSFS_MAX_PATH,
                                          relative);
}

static int finish(uint64_t *response, int64_t result)
{
  if (!response)
    return -1;
  *response = (uint64_t)result;
  return 0;
}

int vitamips_arm_msfs_handle(void *context,
                             const VitaMipsKermitRequest *request,
                             uint64_t *response)
{
  VitaMipsArmMsfsService *service = context;
  void *buffer;
  uint32_t size;
  int result;
  if (!service || !request || !response)
    return -1;
  switch (request->command) {
  case VITAMIPS_MSFS_OPEN: {
    const char *relative;
    if (!service->ops.open ||
        map_path(service, (uint32_t)request->args[0], &relative) < 0)
      return finish(response, service->ops.open ? MSFS_EINVAL : MSFS_ENOSYS);
    result = service->ops.open(service->backend_context, relative,
                               (uint32_t)request->args[1],
                               (uint32_t)request->args[2]);
    return finish(response, result);
  }
  case VITAMIPS_MSFS_CLOSE:
    if (!service->ops.close)
      return finish(response, MSFS_ENOSYS);
    return finish(response, service->ops.close(
        service->backend_context, (int32_t)request->args[0]));
  case VITAMIPS_MSFS_READ:
  case VITAMIPS_MSFS_WRITE:
    size = (uint32_t)request->args[2];
    if (size > VITAMIPS_MSFS_MAX_TRANSFER || !service->map_mips)
      return finish(response, MSFS_EINVAL);
    buffer = service->map_mips(service->backend_context,
                               (uint32_t)request->args[1], size);
    if (!buffer && size)
      return finish(response, MSFS_EINVAL);
    if (request->command == VITAMIPS_MSFS_READ) {
      if (!service->ops.read)
        return finish(response, MSFS_ENOSYS);
      result = service->ops.read(service->backend_context,
                                 (int32_t)request->args[0], buffer, size);
      if (result > 0 && service->publish_output)
        service->publish_output(service->backend_context, buffer,
                                (uint32_t)result);
    } else {
      if (!service->ops.write)
        return finish(response, MSFS_ENOSYS);
      if (size && service->prepare_input)
        service->prepare_input(service->backend_context, buffer, size);
      result = service->ops.write(service->backend_context,
                                  (int32_t)request->args[0], buffer, size);
    }
    return finish(response, result);
  case VITAMIPS_MSFS_LSEEK:
    if (!service->ops.lseek)
      return finish(response, MSFS_ENOSYS);
    return finish(response, service->ops.lseek(
        service->backend_context, (int32_t)request->args[0],
        (int64_t)request->args[1], (int32_t)request->args[2]));
  default:
    return finish(response, MSFS_ENOSYS);
  }
}
