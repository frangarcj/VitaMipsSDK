#ifndef VITAMIPS_ARM_DISPATCHER_H
#define VITAMIPS_ARM_DISPATCHER_H

#include <stdint.h>
#include <vitamips/rpc.h>

#ifdef __cplusplus
extern "C" {
#endif

enum VitaMipsDispatchResult {
  VITAMIPS_DISPATCH_NEW = 0,
  VITAMIPS_DISPATCH_DUPLICATE,
  VITAMIPS_DISPATCH_EMPTY,
  VITAMIPS_DISPATCH_INVALID
};

typedef struct VitaMipsDispatchChannel {
  uint32_t completed;
  uint32_t last_sequence;
  uint64_t last_response;
} VitaMipsDispatchChannel;

typedef struct VitaMipsArmDispatcher {
  VitaMipsDispatchChannel route[VITAMIPS_NUM_MODES][VITAMIPS_NUM_CHANNELS];
} VitaMipsArmDispatcher;

void vitamips_arm_dispatcher_init(VitaMipsArmDispatcher *dispatcher);
enum VitaMipsDispatchResult vitamips_arm_dispatcher_accept(
    VitaMipsArmDispatcher *dispatcher, uint32_t mode, uint32_t channel,
    const VitaMipsKermitRequest *request, uint64_t *response);
void vitamips_arm_dispatcher_complete(VitaMipsArmDispatcher *dispatcher,
                                      uint32_t mode, uint32_t channel,
                                      uint64_t response);

#ifdef __cplusplus
}
#endif

#endif
