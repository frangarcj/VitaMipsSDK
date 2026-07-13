#include <vitamips/arm/services/display.h>
#include <vitamips/rpc_contract.h>

int vitamips_arm_display_handle_me(
    void *context, const VitaMipsKermitRequest *request, uint64_t *response)
{
  VitaMipsArmDisplayService *service = context;
  uint32_t bytes;
  uint32_t vertex_count;
  int32_t *coords;
  (void)response;
  if (!service || !request || !service->map_mips_address || !service->draw)
    return -1;
  bytes = (uint32_t)request->args[3];
  vertex_count = (uint32_t)request->args[4];
  coords = service->map_mips_address(service->backend_context,
                                     (uint32_t)request->args[2], bytes);
  if (!coords || vertex_count != 3 || bytes != vertex_count * 2u * 4u)
    return -1;
  if (service->invalidate)
    service->invalidate(service->backend_context, coords, bytes);
  return service->draw(service->backend_context, coords, vertex_count,
                       (uint32_t)request->args[5]);
}

int vitamips_arm_display_handle_extra(
    void *context, const VitaMipsKermitRequest *request, uint64_t *response)
{
  VitaMipsArmDisplayService *service = context;
  VitaMipsExtraDraw *draw;
  uint32_t offset;
  uint32_t size;
  uint32_t sequence;
  (void)response;
  if (!service || !request || !service->map_offset || !service->draw)
    return -1;
  offset = (uint32_t)request->args[1];
  size = (uint32_t)(request->args[1] >> 32);
  sequence = vitamips_request_sequence(request);
  draw = service->map_offset(service->backend_context, offset, size);
  if (!draw || size != sizeof(*draw))
    return -1;
  if (service->invalidate)
    service->invalidate(service->backend_context, draw, sizeof(*draw));
  if (vitamips_validate_extra(draw, offset, size, sequence) !=
      VITAMIPS_EXTRA_VALID)
    return -1;
  return service->draw(service->backend_context, draw->coords, 3,
                       draw->color);
}
