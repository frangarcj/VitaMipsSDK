#ifndef VITAMIPS_SERVICE_REGISTRY_H
#define VITAMIPS_SERVICE_REGISTRY_H

#include <stdint.h>

#include <vitamips/rpc.h>

/* Stable service identifiers shared by both sides of the wire. Append
   only; never renumber or reuse a value. */
enum VitaMipsServiceId {
  VITAMIPS_SERVICE_CONTROL = 1,
  VITAMIPS_SERVICE_LOG = 2,
  VITAMIPS_SERVICE_CLOCK = 3,
  VITAMIPS_SERVICE_DISPLAY = 4,
  VITAMIPS_SERVICE_INPUT = 5,
  VITAMIPS_SERVICE_MSFS = 6,
  VITAMIPS_SERVICE_AUDIO_OUT = 7,
  VITAMIPS_SERVICE_ME = 8,
  VITAMIPS_SERVICE_GE = 9,
  VITAMIPS_SERVICE_ECHO = 10,
  VITAMIPS_SERVICE_ID_LIMIT
};

/* Application-defined services own a reserved id range far above the
   built-in ids, so SDK growth and application services never collide.
   Both ranges are append-only. */
#define VITAMIPS_SERVICE_APP_BASE  0x1000u
#define VITAMIPS_SERVICE_APP_LIMIT 0x1100u

static inline int vitamips_service_id_valid(uint32_t service_id)
{
  return (service_id > 0u && service_id < VITAMIPS_SERVICE_ID_LIMIT) ||
         (service_id >= VITAMIPS_SERVICE_APP_BASE &&
          service_id < VITAMIPS_SERVICE_APP_LIMIT);
}

/* How a service moves its data. RPC is the Kermit request/response pair;
   RING is a shared-memory ring whose doorbell is an RPC; SNAPSHOT is a
   shared block republished by its producer with no doorbell at all. */
enum VitaMipsServiceTransport {
  VITAMIPS_TRANSPORT_RPC = 0,
  VITAMIPS_TRANSPORT_RING = 1,
  VITAMIPS_TRANSPORT_SNAPSHOT = 2
};

/* ABI versions pack (major << 16) | minor. A provider is compatible when
   its major equals the requested major and its minor is at least the
   requested minor. */
#define VITAMIPS_ABI_VERSION(major, minor) \
  ((uint32_t)(((uint32_t)(major) << 16) | ((uint32_t)(minor) & 0xffffu)))
#define VITAMIPS_ABI_MAJOR(version) ((uint32_t)(version) >> 16)
#define VITAMIPS_ABI_MINOR(version) ((uint32_t)(version) & 0xffffu)

static inline int vitamips_abi_compatible(uint32_t provider,
                                          uint32_t requested)
{
  return VITAMIPS_ABI_MAJOR(provider) == VITAMIPS_ABI_MAJOR(requested) &&
         VITAMIPS_ABI_MINOR(provider) >= VITAMIPS_ABI_MINOR(requested);
}

/* The control service owns negotiation on the fixed control plane. */
#define VITAMIPS_CONTROL_MODE    15u
#define VITAMIPS_CONTROL_CHANNEL 0u
#define VITAMIPS_RPC_NEGOTIATE   0xE100u
#define VITAMIPS_CONTROL_ABI     VITAMIPS_ABI_VERSION(1, 0)

typedef struct VitaMipsServiceDescriptor {
  uint32_t service_id;
  uint32_t abi_version;
  uint32_t capabilities;
  /* First 16-bit RPC command owned by the service on its mode/channel. */
  uint32_t command_base;
  /* CDRAM offset/size of the RING or SNAPSHOT region; 0 when the service
     is pure RPC or its shared state lives in the SRAM block. */
  uint32_t shared_offset;
  uint32_t shared_size;
  uint8_t transport;
  uint8_t mode;
  uint8_t channel;
  /* Nonzero when mode/channel were assigned at registration instead of
     being part of the frozen legacy map. */
  uint8_t dynamic;
} VitaMipsServiceDescriptor;

_Static_assert(sizeof(VitaMipsServiceDescriptor) == 28,
               "service descriptor wire layout");

enum VitaMipsNegotiateStatus {
  VITAMIPS_NEGOTIATE_OK = 0,
  VITAMIPS_NEGOTIATE_UNKNOWN_SERVICE = 1,
  VITAMIPS_NEGOTIATE_ABI_MISMATCH = 2,
  VITAMIPS_NEGOTIATE_MISSING_CAPABILITIES = 3,
  VITAMIPS_NEGOTIATE_BAD_REQUEST = 4
};

/* Negotiate request: args[0] = service id, args[1] = requested ABI,
   args[2] = required capability mask, args[3] = optional CDRAM offset of
   a VitaMipsServiceDescriptor the provider fills and writes back.
   The 64-bit response carries everything an RPC client strictly needs. */
static inline uint64_t vitamips_negotiate_pack(
    uint32_t status, const VitaMipsServiceDescriptor *descriptor)
{
  uint64_t value = status & 0xffu;
  if (status == VITAMIPS_NEGOTIATE_OK && descriptor)
    value |= ((uint64_t)(descriptor->mode & 0x0fu) << 8) |
             ((uint64_t)(descriptor->channel & 0x03u) << 12) |
             ((uint64_t)(descriptor->transport & 0x03u) << 14) |
             ((uint64_t)(descriptor->command_base & 0xffffu) << 16) |
             ((uint64_t)descriptor->abi_version << 32);
  return value;
}

static inline uint32_t vitamips_negotiate_status(uint64_t response)
{
  return (uint32_t)(response & 0xffu);
}

static inline uint32_t vitamips_negotiate_mode(uint64_t response)
{
  return (uint32_t)((response >> 8) & 0x0fu);
}

static inline uint32_t vitamips_negotiate_channel(uint64_t response)
{
  return (uint32_t)((response >> 12) & 0x03u);
}

static inline uint32_t vitamips_negotiate_transport(uint64_t response)
{
  return (uint32_t)((response >> 14) & 0x03u);
}

static inline uint32_t vitamips_negotiate_command_base(uint64_t response)
{
  return (uint32_t)((response >> 16) & 0xffffu);
}

static inline uint32_t vitamips_negotiate_abi(uint64_t response)
{
  return (uint32_t)(response >> 32);
}

#endif
