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
      (volatile VitaMipsKermitRequest *)VITAMIPS_REQUEST_BASE;
  volatile VitaMipsShared *shared = vitamips_mips_shared();
  uint64_t response;
  int announced = 0;

  for (;;) {
    int result;
    clear_request(request);
    shared->mips_request[0]++;
    shared->last_error = 5;
    /* First preserve the proven monolithic path: EXTRA_2 maps to physical
       channel 0 in Sony's pspemu client.  Audio/channel 1 is a later,
       independent contract regression. */
    result = vitamips_kermit_request(15, VITAMIPS_RPC_PING, 0,
                                     request, &response);
    if (result == VITAMIPS_MIPS_OK && response == VITAMIPS_RPC_PING_REPLY) {
      shared->mips_heartbeat[0]++;
      if (!announced && shared->mips_heartbeat[0] >= 8u) {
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
