#ifndef VITAMIPS_MIPS_SERVICE_H
#define VITAMIPS_MIPS_SERVICE_H

#include <stdint.h>

#include <vitamips/service_registry.h>

/* Discover a provider service through the control plane. On success the
   descriptor holds the negotiated mode/channel/command_base plus the
   provider ABI and capabilities. Returns 0 on success, a negative
   transport error, or the positive VitaMipsNegotiateStatus rejection. */
int vitamips_service_negotiate(uint32_t service_id, uint32_t abi_version,
                               uint32_t capabilities,
                               VitaMipsServiceDescriptor *descriptor);

/* Issue one RPC on a negotiated service: command_base + command_offset on
   the descriptor's mode/channel. args may be NULL when arg_count is 0. */
int vitamips_service_rpc(const VitaMipsServiceDescriptor *descriptor,
                         uint32_t command_offset, const uint64_t *args,
                         uint32_t arg_count, uint64_t *response);

#endif
