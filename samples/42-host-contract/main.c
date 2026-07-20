#include <pspdisplay.h>
#include <pspuser.h>

#include <stdint.h>
#include <stdio.h>

#include <vitamips/echo.h>
#include <vitamips/mips/service.h>
#include <vitamips/service_registry.h>

#include "counter_protocol.h"

PSP_MODULE_INFO("VitaMipsHostContract", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* MIPS side of the host-contract sample: discover an application-defined
   ARM service through the control plane, exactly as it discovers the SDK's
   own echo template, and verify both behave. */
int main(void)
{
  VitaMipsServiceDescriptor counter;
  VitaMipsServiceDescriptor echo;
  VitaMipsServiceDescriptor unknown;
  uint64_t expected_total = 0;
  int counter_result;
  int echo_result;
  int reject_result;
  int adds_ok = 0;
  int stat_ok = 0;
  int echo_ok = 0;
  int index;
  int pass;

  printf("VitaMips host contract test\n");
  counter_result = vitamips_service_negotiate(
      SAMPLE_COUNTER_SERVICE_ID, SAMPLE_COUNTER_ABI,
      SAMPLE_COUNTER_CAP_TOTAL, &counter);
  if (counter_result == 0) {
    for (index = 0; index < 8; index++) {
      uint64_t args[1];
      uint64_t response = 0;
      args[0] = (uint64_t)(index + 1) * 3u;
      expected_total += args[0];
      if (vitamips_service_rpc(&counter, SAMPLE_COUNTER_COMMAND_ADD, args,
                               1u, &response) == 0 &&
          response == expected_total)
        adds_ok++;
    }
    {
      uint64_t response = 0;
      if (vitamips_service_rpc(&counter, SAMPLE_COUNTER_COMMAND_STAT, 0, 0,
                               &response) == 0 &&
          response == (((uint64_t)8u << 32) |
                       (expected_total & 0xffffffffu)))
        stat_ok = 1;
    }
  }

  /* A standard SDK service coexists with the application service on its
     own negotiated route. */
  echo_result = vitamips_service_negotiate(
      VITAMIPS_SERVICE_ECHO, VITAMIPS_ECHO_ABI, VITAMIPS_ECHO_CAP_MIX,
      &echo);
  if (echo_result == 0) {
    uint64_t args[3] = { 0x1122334455667788ull, 0x0101010101010101ull,
                         0xfedcba9876543210ull };
    uint64_t response = 0;
    if (vitamips_service_rpc(&echo, VITAMIPS_ECHO_COMMAND_MIX, args, 3u,
                             &response) == 0 &&
        response == vitamips_echo_expected(args[0], args[1], args[2]))
      echo_ok = 1;
  }

  /* An unregistered application id must be rejected with a status. */
  reject_result = vitamips_service_negotiate(
      SAMPLE_COUNTER_SERVICE_ID + 7u, SAMPLE_COUNTER_ABI, 0, &unknown);

  pass = counter_result == 0 &&
         counter.service_id == SAMPLE_COUNTER_SERVICE_ID &&
         counter.command_base == SAMPLE_COUNTER_COMMAND_BASE &&
         counter.capabilities == SAMPLE_COUNTER_CAP_TOTAL &&
         counter.transport == VITAMIPS_TRANSPORT_RPC &&
         counter.dynamic == 1 &&
         adds_ok == 8 && stat_ok && echo_ok &&
         reject_result == (int)VITAMIPS_NEGOTIATE_UNKNOWN_SERVICE;
  printf("host contract counter mode=%u channel=%u base=%x adds=%d/8 "
         "stat=%d echo=%d reject=%d %s\n",
         (unsigned)counter.mode, (unsigned)counter.channel,
         (unsigned)counter.command_base, adds_ok, stat_ok, echo_ok,
         reject_result, pass ? "PASS" : "FAIL");
  for (;;)
    sceDisplayWaitVblankStart();
  return 0;
}
