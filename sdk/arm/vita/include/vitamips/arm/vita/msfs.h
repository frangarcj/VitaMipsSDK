#ifndef VITAMIPS_ARM_VITA_MSFS_H
#define VITAMIPS_ARM_VITA_MSFS_H

#include <psp2/types.h>

#include <vitamips/arm/services/msfs.h>
#include <vitamips/arm/vita/platform.h>

#define VITAMIPS_VITA_MSFS_MAX_HANDLES 32u

typedef struct VitaMipsVitaMsfsHandle {
  SceUID fd;
  int used;
  int directory;
} VitaMipsVitaMsfsHandle;

typedef struct VitaMipsVitaMsfs {
  VitaMipsVitaPlatform *platform;
  const char *root;
  int active;
  VitaMipsVitaMsfsHandle handles[VITAMIPS_VITA_MSFS_MAX_HANDLES];
  VitaMipsArmMsfsService service;
} VitaMipsVitaMsfs;

int vitamips_vita_msfs_init(VitaMipsVitaMsfs *msfs,
                            VitaMipsVitaPlatform *platform,
                            const char *root);
int vitamips_vita_msfs_init_with_policy(
    VitaMipsVitaMsfs *msfs, VitaMipsVitaPlatform *platform, const char *root,
    VitaMipsArmMsfsPathPolicy policy);
void vitamips_vita_msfs_finish(VitaMipsVitaMsfs *msfs);

#endif
