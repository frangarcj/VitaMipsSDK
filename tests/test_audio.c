#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/arm/services/audio.h>
#include <vitamips/audio.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

typedef struct FakeAudio {
  uint8_t memory[0x1000];
  uint32_t prepared;
  uint32_t frames;
  uint32_t volume;
  uint32_t frequency;
  const int16_t *pcm;
  int output_result;
} FakeAudio;

static void *map_mips(void *context, uint32_t address, uint32_t size)
{
  FakeAudio *fake = context;
  uint32_t offset;
  if (address < 0x08000000u)
    return 0;
  offset = address - 0x08000000u;
  return offset <= sizeof(fake->memory) &&
         size <= sizeof(fake->memory) - offset
             ? fake->memory + offset : 0;
}

static void prepare_input(void *context, void *address, uint32_t size)
{
  FakeAudio *fake = context;
  (void)address;
  fake->prepared = size;
}

static int output(void *context, const int16_t *pcm, uint32_t frames,
                  uint32_t volume, uint32_t frequency)
{
  FakeAudio *fake = context;
  fake->pcm = pcm;
  fake->frames = frames;
  fake->volume = volume;
  fake->frequency = frequency;
  return fake->output_result;
}

static VitaMipsKermitRequest request(void)
{
  VitaMipsKermitRequest result;
  memset(&result, 0, sizeof(result));
  result.command = VITAMIPS_AUDIO_OUTPUT;
  result.args[0] = 0x08000100u;
  result.args[1] = 64u;
  result.args[2] = VITAMIPS_AUDIO_MAX_VOLUME;
  result.args[3] = 44100u;
  return result;
}

int main(void)
{
  FakeAudio fake;
  VitaMipsArmAudioService service;
  VitaMipsKermitRequest req;
  uint64_t response;

  memset(&fake, 0, sizeof(fake));
  memset(&service, 0, sizeof(service));
  service.map_mips = map_mips;
  service.prepare_input = prepare_input;
  service.ops.output = output;
  service.backend_context = &fake;
  fake.output_result = 17;
  req = request();

  CHECK(vitamips_arm_audio_handle(&service, &req, &response) == 0);
  CHECK((int64_t)response == 17);
  CHECK(fake.prepared == 64u * 4u && fake.frames == 64u);
  CHECK(fake.volume == 0x8000u && fake.frequency == 44100u);
  CHECK(fake.pcm == (const int16_t *)(fake.memory + 0x100));

  req = request();
  req.command = VITAMIPS_AUDIO_REGISTER;
  req.args[0] = 0x08000200u;
  CHECK(vitamips_arm_audio_handle(&service, &req, &response) == 0 &&
        (int64_t)response == 0);
  CHECK(service.producer_control == fake.memory + 0x200);
  CHECK(fake.prepared == VITAMIPS_AUDIO_CONTROL_BYTES);

  req.command = VITAMIPS_AUDIO_START;
  CHECK(vitamips_arm_audio_handle(&service, &req, &response) == 0 &&
        (int64_t)response == 0 && service.output_state == 1u);
  req.command = VITAMIPS_AUDIO_GET_STATE;
  CHECK(vitamips_arm_audio_handle(&service, &req, &response) == 0 &&
        response == 1u);
  req.command = VITAMIPS_AUDIO_GET_REST;
  CHECK(vitamips_arm_audio_handle(&service, &req, &response) == 0 &&
        response == 0u);
  req.command = VITAMIPS_AUDIO_STOP;
  CHECK(vitamips_arm_audio_handle(&service, &req, &response) == 0 &&
        (int64_t)response == 0 && service.output_state == 0u);

  req = request();
  req.args[1] = 65;
  CHECK(vitamips_arm_audio_handle(&service, &req, &response) == 0 &&
        (int64_t)response == -22);
  req = request();
  req.args[1] = VITAMIPS_AUDIO_MAX_FRAMES + 64u;
  CHECK(vitamips_arm_audio_handle(&service, &req, &response) == 0 &&
        (int64_t)response == -22);
  req = request();
  req.args[2] = VITAMIPS_AUDIO_MAX_VOLUME + 1u;
  CHECK(vitamips_arm_audio_handle(&service, &req, &response) == 0 &&
        (int64_t)response == -22);
  req = request();
  req.args[3] = 12345;
  CHECK(vitamips_arm_audio_handle(&service, &req, &response) == 0 &&
        (int64_t)response == -22);
  req = request();
  req.args[0] = 0x09000000;
  CHECK(vitamips_arm_audio_handle(&service, &req, &response) == 0 &&
        (int64_t)response == -22);
  req = request();
  req.command = 0x3e5u;
  CHECK(vitamips_arm_audio_handle(&service, &req, &response) == 0 &&
        (int64_t)response == -38);
  service.ops.output = 0;
  req = request();
  CHECK(vitamips_arm_audio_handle(&service, &req, &response) == 0 &&
        (int64_t)response == -38);

  puts("ok: Sony mode-5 audio output envelope and validation");
  return 0;
}
