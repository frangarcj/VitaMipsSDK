#ifndef VITAMIPS_ARM_SERVICES_GE_H
#define VITAMIPS_ARM_SERVICES_GE_H

#include <stdint.h>

#include <vitamips/arm/service.h>
#include <vitamips/ge.h>

typedef void *(*VitaMipsArmGeMapOffset)(void *context, uint32_t offset,
                                       uint32_t size);
typedef void (*VitaMipsArmGeInvalidate)(void *context, void *address,
                                        uint32_t size);
typedef int (*VitaMipsArmGeListBoundary)(void *context);

/* One per queue id: the guest side hands out 64, and all of them can stall. */
#define VITAMIPS_ARM_GE_MAX_CONTEXTS 64u

/* Execution state of one stalled display list. The register file is shared
   by design (GE registers persist across lists); only flow position is
   per queue. */
typedef struct VitaMipsArmGeListContext {
  uint32_t list_offset;
  uint32_t resume_pc;
  uint8_t active;
} VitaMipsArmGeListContext;

typedef struct VitaMipsArmGeService {
  VitaMipsArmGeMapOffset map_offset;
  VitaMipsArmGeInvalidate invalidate;
  /* Publishes ARM-written shared data (the event block) back to CDRAM. */
  VitaMipsArmGeInvalidate writeback;
  VitaMipsArmGeListBoundary begin_list;
  VitaMipsArmGeListBoundary end_list;
  /* Stall boundary of an incomplete list: close the backend scene without
     presenting, and reopen it without resetting per-list resources. Either
     may be NULL; end_list/begin_list are used as fallback. */
  VitaMipsArmGeListBoundary suspend_list;
  VitaMipsArmGeListBoundary resume_list;
  /* Blocks until the backend GPU has retired every ended scene; serves
     VITAMIPS_GE_SUBMIT_GPU_WAIT. NULL means decoding is completion. */
  VitaMipsArmGeListBoundary wait_idle;
  /* Fence of the latest ended backend scene, published with each span's
     events. NULL means decoding is completion. */
  uint32_t (*last_fence)(void *backend_context);
  VitaMipsGeDrawCallback draw;
  void *backend_context;
  VitaMipsGeState state;
  VitaMipsArmGeListContext contexts[VITAMIPS_ARM_GE_MAX_CONTEXTS];
  int32_t last_result;
  uint32_t last_word_count;
  uint32_t last_words_consumed;
  uint32_t last_primitive_count;
  uint32_t last_signal_count;
  uint32_t continuation_count;
  uint8_t state_initialized;
} VitaMipsArmGeService;

int vitamips_arm_ge_handle(void *context,
                           const VitaMipsKermitRequest *request,
                           uint64_t *response);

#endif
