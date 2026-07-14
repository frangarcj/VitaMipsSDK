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

static int validate_components(const char *cursor)
{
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
  return 0;
}

static int device_character(char value)
{
  return (value >= 'a' && value <= 'z') ||
         (value >= 'A' && value <= 'Z') ||
         (value >= '0' && value <= '9') || value == '_';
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
  if (validate_components(cursor) < 0)
    return MSFS_EINVAL;
  *relative_path = path + 4;
  while (**relative_path == '/')
    (*relative_path)++;
  return 0;
}

int vitamips_arm_msfs_resolve_path(const char *path, size_t capacity,
                                   VitaMipsArmMsfsPathPolicy policy,
                                   const char **backend_path)
{
  const char *cursor;
  size_t length;
  if (vitamips_arm_msfs_normalize_path(path, capacity, backend_path) == 0)
    return 0;
  if (!path || !backend_path || policy != VITAMIPS_ARM_MSFS_TRUSTED_NATIVE)
    return MSFS_EINVAL;
  length = bounded_length(path, capacity);
  if (length == capacity || length < 4u)
    return MSFS_EINVAL;
  cursor = path;
  while (*cursor && *cursor != ':') {
    if (!device_character(*cursor))
      return MSFS_EINVAL;
    cursor++;
  }
  if (cursor == path || *cursor != ':')
    return MSFS_EINVAL;
  cursor++;
  if (validate_components(cursor) < 0)
    return MSFS_EINVAL;
  *backend_path = path;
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
  return vitamips_arm_msfs_resolve_path(path, VITAMIPS_MSFS_MAX_PATH,
                                        service->path_policy, relative);
}

static int finish(uint64_t *response, int64_t result)
{
  if (!response)
    return -1;
  *response = (uint64_t)result;
  return 0;
}

static int map_control_buffers(VitaMipsArmMsfsService *service,
                               const VitaMipsKermitRequest *request,
                               const void **input, void **output)
{
  uint32_t input_size = (uint32_t)request->args[3];
  uint32_t output_size = (uint32_t)request->args[5];
  if (input_size > VITAMIPS_MSFS_MAX_TRANSFER ||
      output_size > VITAMIPS_MSFS_MAX_TRANSFER || !service->map_mips)
    return MSFS_EINVAL;
  *input = input_size ? service->map_mips(
      service->backend_context, (uint32_t)request->args[2], input_size) : 0;
  *output = output_size ? service->map_mips(
      service->backend_context, (uint32_t)request->args[4], output_size) : 0;
  if ((input_size && !*input) || (output_size && !*output))
    return MSFS_EINVAL;
  if (input_size && service->prepare_input)
    service->prepare_input(service->backend_context, (void *)*input,
                           input_size);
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
  if (service->requires_init && !service->initialized &&
      request->command != VITAMIPS_MSFS_INIT)
    return finish(response, -19);
  switch (request->command) {
  case VITAMIPS_MSFS_INIT:
  case VITAMIPS_MSFS_EXIT: {
    VitaMipsMsfsDeviceArg *arg;
    int (*operation)(void *, VitaMipsMsfsDeviceArg *) =
        request->command == VITAMIPS_MSFS_INIT ? service->ops.init
                                              : service->ops.exit;
    if (!operation || !service->map_mips)
      return finish(response, operation ? MSFS_EINVAL : MSFS_ENOSYS);
    arg = service->map_mips(service->backend_context,
                            (uint32_t)request->args[0], sizeof(*arg));
    if (!arg)
      return finish(response, MSFS_EINVAL);
    if (service->prepare_input)
      service->prepare_input(service->backend_context, arg, sizeof(*arg));
    result = operation(service->backend_context, arg);
    if (result >= 0)
      service->initialized = request->command == VITAMIPS_MSFS_INIT;
    if (result >= 0 && service->publish_output)
      service->publish_output(service->backend_context, arg, sizeof(*arg));
    return finish(response, result);
  }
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
  case VITAMIPS_MSFS_MKDIR: {
    const char *path;
    if (!service->ops.mkdir ||
        map_path(service, (uint32_t)request->args[0], &path) < 0)
      return finish(response, service->ops.mkdir ? MSFS_EINVAL : MSFS_ENOSYS);
    return finish(response, service->ops.mkdir(
        service->backend_context, path, (uint32_t)request->args[1]));
  }
  case VITAMIPS_MSFS_RMDIR: {
    const char *path;
    if (!service->ops.rmdir ||
        map_path(service, (uint32_t)request->args[0], &path) < 0)
      return finish(response, service->ops.rmdir ? MSFS_EINVAL : MSFS_ENOSYS);
    return finish(response, service->ops.rmdir(service->backend_context,
                                               path));
  }
  case VITAMIPS_MSFS_RENAME: {
    const char *old_path;
    const char *new_path;
    if (!service->ops.rename ||
        map_path(service, (uint32_t)request->args[0], &old_path) < 0 ||
        map_path(service, (uint32_t)request->args[1], &new_path) < 0)
      return finish(response, service->ops.rename ? MSFS_EINVAL : MSFS_ENOSYS);
    return finish(response, service->ops.rename(
        service->backend_context, old_path, new_path));
  }
  case VITAMIPS_MSFS_REMOVE: {
    const char *path;
    if (!service->ops.remove ||
        map_path(service, (uint32_t)request->args[0], &path) < 0)
      return finish(response, service->ops.remove ? MSFS_EINVAL : MSFS_ENOSYS);
    return finish(response, service->ops.remove(service->backend_context,
                                                path));
  }
  case VITAMIPS_MSFS_GETSTAT: {
    const char *path;
    VitaMipsMsfsStat *stat;
    if (!service->ops.getstat ||
        map_path(service, (uint32_t)request->args[0], &path) < 0)
      return finish(response, service->ops.getstat ? MSFS_EINVAL : MSFS_ENOSYS);
    if (!service->map_mips)
      return finish(response, MSFS_EINVAL);
    stat = service->map_mips(service->backend_context,
                             (uint32_t)request->args[1], sizeof(*stat));
    if (!stat)
      return finish(response, MSFS_EINVAL);
    result = service->ops.getstat(service->backend_context, path, stat);
    if (result >= 0 && service->publish_output)
      service->publish_output(service->backend_context, stat, sizeof(*stat));
    return finish(response, result);
  }
  case VITAMIPS_MSFS_DOPEN: {
    const char *path;
    if (!service->ops.dopen ||
        map_path(service, (uint32_t)request->args[0], &path) < 0)
      return finish(response, service->ops.dopen ? MSFS_EINVAL : MSFS_ENOSYS);
    return finish(response, service->ops.dopen(service->backend_context,
                                               path));
  }
  case VITAMIPS_MSFS_DCLOSE:
    if (!service->ops.dclose)
      return finish(response, MSFS_ENOSYS);
    return finish(response, service->ops.dclose(
        service->backend_context, (int32_t)request->args[0]));
  case VITAMIPS_MSFS_DREAD: {
    VitaMipsMsfsDirent *dirent;
    if (!service->ops.dread || !service->map_mips)
      return finish(response, service->ops.dread ? MSFS_EINVAL : MSFS_ENOSYS);
    dirent = service->map_mips(service->backend_context,
                               (uint32_t)request->args[1], sizeof(*dirent));
    if (!dirent)
      return finish(response, MSFS_EINVAL);
    result = service->ops.dread(service->backend_context,
                                (int32_t)request->args[0], dirent);
    if (result > 0 && service->publish_output)
      service->publish_output(service->backend_context, dirent,
                              sizeof(*dirent));
    return finish(response, result);
  }
  case VITAMIPS_MSFS_CHSTAT: {
    const char *path;
    VitaMipsMsfsStat *stat;
    if (!service->ops.chstat ||
        map_path(service, (uint32_t)request->args[0], &path) < 0 ||
        !service->map_mips)
      return finish(response, service->ops.chstat ? MSFS_EINVAL : MSFS_ENOSYS);
    stat = service->map_mips(service->backend_context,
                             (uint32_t)request->args[1], sizeof(*stat));
    if (!stat)
      return finish(response, MSFS_EINVAL);
    if (service->prepare_input)
      service->prepare_input(service->backend_context, stat, sizeof(*stat));
    return finish(response, service->ops.chstat(
        service->backend_context, path, stat, (uint32_t)request->args[2]));
  }
  case VITAMIPS_MSFS_CHDIR: {
    const char *path;
    if (!service->ops.chdir ||
        map_path(service, (uint32_t)request->args[0], &path) < 0)
      return finish(response, service->ops.chdir ? MSFS_EINVAL : MSFS_ENOSYS);
    return finish(response, service->ops.chdir(service->backend_context,
                                               path));
  }
  case VITAMIPS_MSFS_DEVCTL: {
    const char *device;
    const void *input;
    void *output;
    uint32_t output_size = (uint32_t)request->args[5];
    if (!service->ops.devctl ||
        map_path(service, (uint32_t)request->args[0], &device) < 0)
      return finish(response, service->ops.devctl ? MSFS_EINVAL : MSFS_ENOSYS);
    if (map_control_buffers(service, request, &input, &output) < 0)
      return finish(response, MSFS_EINVAL);
    result = service->ops.devctl(
        service->backend_context, device, (uint32_t)request->args[1], input,
        (uint32_t)request->args[3], output, output_size);
    if (result >= 0 && output_size && service->publish_output)
      service->publish_output(service->backend_context, output, output_size);
    return finish(response, result);
  }
  case VITAMIPS_MSFS_IOCTL: {
    const void *input;
    void *output;
    uint32_t output_size = (uint32_t)request->args[5];
    if (!service->ops.ioctl)
      return finish(response, MSFS_ENOSYS);
    if (map_control_buffers(service, request, &input, &output) < 0)
      return finish(response, MSFS_EINVAL);
    result = service->ops.ioctl(
        service->backend_context, (int32_t)request->args[0],
        (uint32_t)request->args[1], input, (uint32_t)request->args[3],
        output, output_size);
    if (result >= 0 && output_size && service->publish_output)
      service->publish_output(service->backend_context, output, output_size);
    return finish(response, result);
  }
  default:
    return finish(response, MSFS_ENOSYS);
  }
}
