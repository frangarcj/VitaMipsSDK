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

typedef struct VitaMipsArmGeService {
  VitaMipsArmGeMapOffset map_offset;
  VitaMipsArmGeInvalidate invalidate;
  /* Publishes ARM-written shared data (the event block) back to CDRAM. */
  VitaMipsArmGeInvalidate writeback;
  VitaMipsArmGeListBoundary begin_list;
  VitaMipsArmGeListBoundary end_list;
  VitaMipsGeDrawCallback draw;
  void *backend_context;
  VitaMipsGeState state;
  int32_t last_result;
  uint32_t last_word_count;
  uint32_t last_words_consumed;
  uint32_t last_primitive_count;
  uint32_t last_signal_count;
  uint8_t state_initialized;
} VitaMipsArmGeService;

int vitamips_arm_ge_handle(void *context,
                           const VitaMipsKermitRequest *request,
                           uint64_t *response);

#endif
