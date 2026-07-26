#ifndef VITAMIPS_MIPS_RUNTIME_H
#define VITAMIPS_MIPS_RUNTIME_H

#include <stdint.h>
#include <vitamips/rpc.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VITAMIPS_MIPS_DEFAULT_TIMEOUT 10000000u

enum VitaMipsMipsError {
  VITAMIPS_MIPS_OK = 0,
  VITAMIPS_MIPS_ERR_ARGUMENT = -1,
  VITAMIPS_MIPS_ERR_TIMEOUT = -2,
  /* A nested request on a channel whose response is still in flight. */
  VITAMIPS_MIPS_ERR_BUSY = -3
};

typedef void (*VitaMipsVirtualInterruptHandler)(void);

typedef struct VitaMipsMipsConfig {
  volatile VitaMipsShared *shared;
  uint32_t timeout_spins;
} VitaMipsMipsConfig;

/* Called once by the VitaMips CRT before constructors and main(). Applications
   linked with sdk/mips/crt/start.S must not initialize the runtime again. */
int vitamips_mips_init(const VitaMipsMipsConfig *config);
void vitamips_mips_exit(int status) __attribute__((noreturn));
volatile VitaMipsShared *vitamips_mips_shared(void);
void vitamips_cache_writeback_all(void);
void vitamips_cache_writeback_range(const void *address, uint32_t size);
void vitamips_cache_writeback_invalidate_range(const void *address,
                                               uint32_t size);
void vitamips_cache_invalidate_instruction_all(void);
int vitamips_register_virtual_interrupt(
    uint32_t code, VitaMipsVirtualInterruptHandler handler);
int vitamips_raise_virtual_interrupt(uint32_t code);
/* `request` is the caller's private staging storage (stack or module-local,
   never a shared/fixed hardware address): the runtime copies it into the
   channel's own stable slot at VITAMIPS_REQUEST_BASE +
   channel * VITAMIPS_REQUEST_STRIDE before wiring hardware to it, draining
   any in-flight owner on that channel first. `request` is not touched again
   after this call returns. */
int vitamips_kermit_request(uint32_t mode, uint32_t command, uint32_t channel,
                            volatile VitaMipsKermitRequest *request,
                            uint64_t *response);
/* Async split of vitamips_kermit_request: begin publishes the request into
   the channel's stable slot and returns without waiting (the channel stays
   owned; the published slot, not `request`, must stay untouched); finish
   blocks until the response lands and releases the channel. Exactly one
   finish per successful begin. */
int vitamips_kermit_request_begin(uint32_t mode, uint32_t command,
                                  uint32_t channel,
                                  volatile VitaMipsKermitRequest *request,
                                  uint64_t *response);
int vitamips_kermit_request_finish(uint32_t channel);
/* Nonzero once the begun request's response landed (finish won't block). */
int vitamips_kermit_request_poll(uint32_t channel);
/* Called when a publish finds its channel still owned by an in-flight async
   request: the owner drains it (observes the response, releases the
   channel) so the new request can proceed. One hook per channel, since more
   than one module can share a physical channel. */
void vitamips_kermit_set_drain_hook(uint32_t channel, void (*hook)(void));

#ifdef __cplusplus
}
#endif

#endif
