#ifndef VITAMIPS_ARM_VITA_GE_GXM_H
#define VITAMIPS_ARM_VITA_GE_GXM_H

#include <vitamips/arm/vita/gxm.h>
#include <vitamips/arm/vita/platform.h>
#include <vitamips/ge.h>

typedef struct VitaMipsVitaGeGxm {
  VitaMipsVitaPlatform *platform;
  VitaMipsVitaGxm *gxm;
  /* Total chunks decoded/drawn by vitamips_vita_ge_gxm_draw() across every
     PSP primitive, including the single trivial chunk emitted for
     primitives that never needed splitting. Compare against how many draw
     calls the workload issues to see how often large primitives (>
     VITAMIPS_GE_MAX_PRIMITIVE_VERTICES) are actually being chunked. */
  uint32_t chunk_count;
} VitaMipsVitaGeGxm;

void vitamips_vita_ge_gxm_init(VitaMipsVitaGeGxm *backend,
                                VitaMipsVitaPlatform *platform,
                                VitaMipsVitaGxm *gxm);
/* See VitaMipsVitaGeGxm::chunk_count. */
uint32_t vitamips_vita_ge_gxm_chunk_count(const VitaMipsVitaGeGxm *backend);
int vitamips_vita_ge_gxm_begin_list(void *context);
int vitamips_vita_ge_gxm_end_list(void *context);
int vitamips_vita_ge_gxm_suspend_list(void *context);
int vitamips_vita_ge_gxm_resume_list(void *context);
int vitamips_vita_ge_gxm_wait_idle(void *context);
uint32_t vitamips_vita_ge_gxm_last_fence(void *context);
/* Host tick: publish the latest retired GE fence to the MIPS. */
void vitamips_vita_ge_gxm_publish_retired(VitaMipsVitaGeGxm *backend);
int vitamips_vita_ge_gxm_draw(void *context,
                              const VitaMipsGeState *state,
                              const VitaMipsGePrimitive *primitive);

#endif
