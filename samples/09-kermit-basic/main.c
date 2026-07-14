#include <stdint.h>

#include <vitamips/mips/runtime.h>
#include <vitamips/log.h>
#include <vitamips/rpc.h>

static void clear_request(volatile VitaMipsKermitRequest *request)
{
  volatile uint32_t *word = (volatile uint32_t *)request;
  uint32_t i;
  for (i = 0; i < sizeof(*request) / sizeof(*word); i++)
    word[i] = 0;
}

int main(void)
{
  volatile VitaMipsKermitRequest *request =
      (volatile VitaMipsKermitRequest *)(VITAMIPS_REQUEST_BASE +
                                         VITAMIPS_REQUEST_STRIDE);
  volatile VitaMipsShared *shared = vitamips_mips_shared();
  uint64_t response;
  int announced = 0;

  for (;;) {
    int result;
    clear_request(request);
    shared->mips_request[1]++;
    shared->last_error = 5;
    result = vitamips_kermit_request(5, VITAMIPS_RPC_PING, 1,
                                     request, &response);
    if (result == VITAMIPS_MIPS_OK && response == VITAMIPS_RPC_PING_REPLY) {
      shared->mips_heartbeat[1]++;
      if (!announced) {
        static const char pass[] = "Kermit ping PASS\n";
        vitamips_log_write(&shared->log, pass, sizeof(pass) - 1u);
        announced = 1;
      }
    } else {
      shared->last_error = result;
    }
    {
      volatile uint32_t delay;
      for (delay = 0; delay < 500000u; delay++)
        __asm__ volatile ("nop");
    }
  }
}
