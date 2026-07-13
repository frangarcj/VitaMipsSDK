#ifndef VITAMIPS_DISPLAY_MODEL_H
#define VITAMIPS_DISPLAY_MODEL_H

#include <stdint.h>

#include <vitamips/display.h>

/* Pure state machine shared by the MIPS implementation and host tests.  Sony
   uses sync 0 for the current record and sync 1 for the next-VBlank record. */
typedef struct VitaMipsDisplayModel {
  VitaMipsDisplayConfig active;
  VitaMipsDisplayConfig pending;
  int pending_valid;
} VitaMipsDisplayModel;

static inline int vitamips_display_vcount_reached(uint32_t now,
                                                   uint32_t target)
{
  return (int32_t)(now - target) >= 0;
}

static inline void
vitamips_display_model_set(VitaMipsDisplayModel *model,
                           const VitaMipsDisplayConfig *config)
{
  if (config->sync == 1u) {
    model->pending = *config;
    model->pending_valid = 1;
  } else {
    model->active = *config;
    model->pending_valid = 0;
  }
}

static inline int
vitamips_display_model_commit(VitaMipsDisplayModel *model, uint32_t vcount)
{
  if (!model->pending_valid ||
      !vitamips_display_vcount_reached(vcount,
                                       model->pending.activate_vcount))
    return 0;
  model->active = model->pending;
  model->pending_valid = 0;
  return 1;
}

static inline const VitaMipsDisplayConfig *
vitamips_display_model_get(const VitaMipsDisplayModel *model, unsigned sync)
{
  return sync == 1u && model->pending_valid ? &model->pending : &model->active;
}

#endif
