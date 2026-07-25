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
int vitamips_kermit_request(uint32_t mode, uint32_t command, uint32_t channel,
                            volatile VitaMipsKermitRequest *request,
                            uint64_t *response);
/* Async split of vitamips_kermit_request: begin raises the request and
   returns without waiting (the channel stays busy and `request`/`response`
   must stay untouched); finish blocks until the response lands and releases
   the channel. Exactly one finish per successful begin. */
int vitamips_kermit_request_begin(uint32_t mode, uint32_t command,
                                  uint32_t channel,
                                  volatile VitaMipsKermitRequest *request,
                                  uint64_t *response);
int vitamips_kermit_request_finish(uint32_t channel);
/* Nonzero once the begun request's response landed (finish won't block). */
int vitamips_kermit_request_poll(uint32_t channel);
/* Called when a synchronous request finds its channel busy: the async
   owner drains its in-flight request so the caller can proceed. */
void vitamips_kermit_set_drain_hook(void (*hook)(void));

#ifdef __cplusplus
}
#endif

#endif
