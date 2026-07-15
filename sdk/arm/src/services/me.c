#include <vitamips/arm/services/me.h>
#include <vitamips/me.h>

#define ME_ENOSYS (-38)

static int finish(uint64_t *response, int result)
{
  if (!response)
    return -1;
  *response = (uint64_t)(int64_t)result;
  return 0;
}

static void read_low_words(const VitaMipsKermitRequest *request,
                           uint32_t *args, uint32_t count)
{
  uint32_t index;
  for (index = 0; index < count; index++)
    args[index] = (uint32_t)request->args[index];
}

int vitamips_arm_me_handle(void *context,
                           const VitaMipsKermitRequest *request,
                           uint64_t *response)
{
  VitaMipsArmMeService *service = context;
  uint32_t args[VITAMIPS_ME_LONG_ARGS];

  if (!service || !request || !response)
    return -1;
  switch (request->command) {
  case VITAMIPS_ME_BOOT:
    if (!service->ops.boot)
      return finish(response, ME_ENOSYS);
    service->ops.boot(service->backend_context);
    return finish(response, 0);
  case VITAMIPS_ME_EXEC_SHORT:
    if (!service->ops.exec_short)
      return finish(response, ME_ENOSYS);
    read_low_words(request, args, VITAMIPS_ME_SHORT_ARGS);
    return finish(response,
                  service->ops.exec_short(service->backend_context, args));
  case VITAMIPS_ME_EXEC_LONG:
    if (!service->ops.exec_long)
      return finish(response, ME_ENOSYS);
    read_low_words(request, args, VITAMIPS_ME_LONG_ARGS);
    if (args[0] > VITAMIPS_ME_MAX_SUBCOMMAND)
      return finish(response, VITAMIPS_ME_ERROR_INVALID_SUBCOMMAND);
    return finish(response,
                  service->ops.exec_long(service->backend_context, args));
  default:
    return finish(response, ME_ENOSYS);
  }
}
