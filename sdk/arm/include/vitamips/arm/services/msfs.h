#ifndef VITAMIPS_ARM_SERVICES_MSFS_H
#define VITAMIPS_ARM_SERVICES_MSFS_H

#include <stddef.h>
#include <stdint.h>

#include <vitamips/rpc.h>
#include <vitamips/msfs.h>

typedef enum VitaMipsArmMsfsPathPolicy {
  VITAMIPS_ARM_MSFS_CONFINED = 0,
  VITAMIPS_ARM_MSFS_TRUSTED_NATIVE = 1
} VitaMipsArmMsfsPathPolicy;

typedef struct VitaMipsArmMsfsOps {
  int (*init)(void *context, VitaMipsMsfsDeviceArg *arg);
  int (*exit)(void *context, VitaMipsMsfsDeviceArg *arg);
  int (*open)(void *context, const char *relative_path,
              uint32_t flags, uint32_t mode);
  int (*close)(void *context, int handle);
  int (*read)(void *context, int handle, void *buffer, uint32_t size);
  int (*write)(void *context, int handle, const void *buffer, uint32_t size);
  int64_t (*lseek)(void *context, int handle, int64_t offset, int whence);
  int (*mkdir)(void *context, const char *path, uint32_t mode);
  int (*rmdir)(void *context, const char *path);
  int (*rename)(void *context, const char *old_path, const char *new_path);
  int (*remove)(void *context, const char *path);
  int (*getstat)(void *context, const char *path, VitaMipsMsfsStat *stat);
  int (*dopen)(void *context, const char *path);
  int (*dclose)(void *context, int handle);
  int (*dread)(void *context, int handle, VitaMipsMsfsDirent *dirent);
  int (*chstat)(void *context, const char *path,
                const VitaMipsMsfsStat *stat, uint32_t bits);
  int (*chdir)(void *context, const char *path);
  int (*devctl)(void *context, const char *device, uint32_t command,
                const void *input, uint32_t input_size,
                void *output, uint32_t output_size);
  int (*ioctl)(void *context, int handle, uint32_t command,
               const void *input, uint32_t input_size,
               void *output, uint32_t output_size);
} VitaMipsArmMsfsOps;

typedef struct VitaMipsArmMsfsService {
  void *(*map_mips)(void *context, uint32_t address, uint32_t size);
  void (*prepare_input)(void *context, void *address, uint32_t size);
  void (*publish_output)(void *context, void *address, uint32_t size);
  VitaMipsArmMsfsPathPolicy path_policy;
  int requires_init;
  int initialized;
  VitaMipsArmMsfsOps ops;
  void *backend_context;
} VitaMipsArmMsfsService;

int vitamips_arm_msfs_normalize_path(const char *path, size_t capacity,
                                     const char **relative_path);
int vitamips_arm_msfs_resolve_path(const char *path, size_t capacity,
                                   VitaMipsArmMsfsPathPolicy policy,
                                   const char **backend_path);
int vitamips_arm_msfs_handle(void *context,
                             const VitaMipsKermitRequest *request,
                             uint64_t *response);

#endif
