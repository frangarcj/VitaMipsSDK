#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <vitamips/power_protocol.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

int main(void)
{
  VitaMipsPowerDescriptor descriptor;
  size_t i;

  vitamips_power_descriptor_init(&descriptor, 0x886024c0u, 0u);
  CHECK(sizeof(descriptor) == 0x80u);
  CHECK(offsetof(VitaMipsPowerDescriptor, callback) == 0x30u);
  CHECK(offsetof(VitaMipsPowerDescriptor, callback_argument) == 0x34u);
  CHECK(descriptor.size == 0x80u);
  CHECK(descriptor.flags == 0x06060110u);
  CHECK(descriptor.callback == 0x886024c0u);
  CHECK(descriptor.callback_argument == 0u);
  for (i = 0; i < sizeof(descriptor.reserved_08) /
                      sizeof(descriptor.reserved_08[0]); i++)
    CHECK(descriptor.reserved_08[i] == 0u);
  for (i = 0; i < sizeof(descriptor.reserved_38) /
                      sizeof(descriptor.reserved_38[0]); i++)
    CHECK(descriptor.reserved_38[i] == 0u);

  /* Independent hashlib vector for descriptor|1=0x88601235 and two fuse
     words. This catches endianness changes as well as either missing SHA. */
  CHECK(vitamips_power_descriptor_encode(0x88601235u, 0x11223344u,
                                         0x55667788u) == 0x74a8a0f9u);

  puts("ok: pcff kermit_power cold-resume descriptor");
  return 0;
}
