#ifndef VITAMIPS_ARM_VITA_GE_GXM_H
#define VITAMIPS_ARM_VITA_GE_GXM_H

#include <vitamips/arm/vita/gxm.h>
#include <vitamips/arm/vita/platform.h>
#include <vitamips/ge.h>

typedef struct VitaMipsVitaGeGxm {
  VitaMipsVitaPlatform *platform;
  VitaMipsVitaGxm *gxm;
} VitaMipsVitaGeGxm;

void vitamips_vita_ge_gxm_init(VitaMipsVitaGeGxm *backend,
                                VitaMipsVitaPlatform *platform,
                                VitaMipsVitaGxm *gxm);
int vitamips_vita_ge_gxm_begin_list(void *context);
int vitamips_vita_ge_gxm_end_list(void *context);
int vitamips_vita_ge_gxm_suspend_list(void *context);
int vitamips_vita_ge_gxm_resume_list(void *context);
int vitamips_vita_ge_gxm_draw(void *context,
                              const VitaMipsGeState *state,
                              const VitaMipsGePrimitive *primitive);

#endif
