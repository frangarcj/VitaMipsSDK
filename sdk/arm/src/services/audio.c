#include <vitamips/arm/services/audio.h>
#include <vitamips/audio.h>

#define AUDIO_EINVAL (-22)
#define AUDIO_ENOSYS (-38)

static int finish(uint64_t *response, int result)
{
  if (!response)
    return -1;
  *response = (uint64_t)(int64_t)result;
  return 0;
}

int vitamips_arm_audio_handle(void *context,
                              const VitaMipsKermitRequest *request,
                              uint64_t *response)
{
  VitaMipsArmAudioService *service = context;
  const int16_t *pcm;
  uint32_t frames;
  uint32_t volume;
  uint32_t frequency;
  uint32_t bytes;
  int result;

  if (!service || !request || !response)
    return -1;
  switch (request->command) {
  case VITAMIPS_AUDIO_REGISTER:
    if (!service->map_mips)
      return finish(response, AUDIO_EINVAL);
    service->producer_control = service->map_mips(
        service->backend_context, (uint32_t)request->args[0],
        VITAMIPS_AUDIO_CONTROL_BYTES);
    if (!service->producer_control)
      return finish(response, AUDIO_EINVAL);
    if (service->prepare_input)
      service->prepare_input(service->backend_context,
                             service->producer_control,
                             VITAMIPS_AUDIO_CONTROL_BYTES);
    return finish(response, 0);
  case VITAMIPS_AUDIO_GET_STATE:
    return finish(response, (int)service->output_state);
  case VITAMIPS_AUDIO_STOP:
    result = service->ops.stop
                 ? service->ops.stop(service->backend_context) : 0;
    if (result >= 0)
      service->output_state = 0;
    return finish(response, result);
  case VITAMIPS_AUDIO_START:
    result = service->ops.start
                 ? service->ops.start(service->backend_context) : 0;
    if (result >= 0)
      service->output_state = 1;
    return finish(response, result);
  case VITAMIPS_AUDIO_GET_REST:
    /* This receiver build returns a literal zero for command 0x3E3. */
    return finish(response, 0);
  case VITAMIPS_AUDIO_OUTPUT:
    break;
  default:
    return finish(response, AUDIO_ENOSYS);
  }
  frames = (uint32_t)request->args[1];
  volume = (uint32_t)request->args[2];
  frequency = (uint32_t)request->args[3];
  if (frames < VITAMIPS_AUDIO_MIN_FRAMES ||
      frames > VITAMIPS_AUDIO_MAX_FRAMES || (frames & 63u) != 0u ||
      volume > VITAMIPS_AUDIO_MAX_VOLUME ||
      !vitamips_audio_frequency_valid(frequency) || !service->map_mips)
    return finish(response, AUDIO_EINVAL);
  bytes = frames * VITAMIPS_AUDIO_FRAME_BYTES;
  pcm = service->map_mips(service->backend_context,
                          (uint32_t)request->args[0], bytes);
  if (!pcm)
    return finish(response, AUDIO_EINVAL);
  if (service->prepare_input)
    service->prepare_input(service->backend_context, (void *)pcm, bytes);
  if (!service->ops.output)
    return finish(response, AUDIO_ENOSYS);
  return finish(response, service->ops.output(service->backend_context, pcm,
                                               frames, volume, frequency));
}
