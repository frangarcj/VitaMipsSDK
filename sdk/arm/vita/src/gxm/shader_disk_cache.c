#include "shader_disk_cache.h"

#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <vitamips/shader_cache.h>

#define SHADER_CACHE_ROOT "ux0:data/VitaMips"
#define SHADER_CACHE_DIR SHADER_CACHE_ROOT "/shadercache"
/* Shaders precompiled into the VPK, so a fresh install needs no libshacccg. */
#define SHADER_CACHE_BUNDLE_DIR "app0:shadercache"
/* Read-buffer cap for a cache file: header plus generous headroom for any
   of the fixed GE/scanout shaders (the largest, the textured alpha-test
   fragment shader, compiles to well under this). A file that does not
   fit is treated as a miss rather than trusted with an unbounded
   allocation -- vitamips_shader_cache_parse() also independently bounds
   program_size, so a corrupt file cannot drive an oversized read either
   way. */
#define SHADER_CACHE_MAX_FILE_SIZE (64u * 1024u)

static void shader_cache_path(char *out, uint32_t out_size,
                              const char *name)
{
  sceClibSnprintf(out, out_size, "%s/%s.gxpc", SHADER_CACHE_DIR, name);
}

static void shader_bundle_path(char *out, uint32_t out_size, const char *name)
{
  sceClibSnprintf(out, out_size, "%s/%s.gxpc", SHADER_CACHE_BUNDLE_DIR, name);
}

/* Reads up to cap bytes of fd into buffer. Returns the byte count read on
   a clean EOF, or -1 if fd still has data left after cap bytes (file too
   large) or a read error occurred. */
static int shader_cache_read_capped(SceUID fd, uint8_t *buffer,
                                    uint32_t cap)
{
  uint32_t total = 0u;
  for (;;) {
    SceSSize chunk;
    if (total >= cap)
      return -1;
    chunk = sceIoRead(fd, buffer + total, cap - total);
    if (chunk < 0)
      return -1;
    if (chunk == 0)
      return (int)total;
    total += (uint32_t)chunk;
  }
}

static SceGxmProgram *shader_cache_load_file(const char *path, const char *name,
                                             const char *source)
{
  uint8_t buffer[SHADER_CACHE_MAX_FILE_SIZE];
  SceUID fd;
  int read_bytes;
  const void *program;
  uint32_t program_size;
  SceGxmProgram *copy;

  fd = sceIoOpen(path, SCE_O_RDONLY, 0);
  if (fd < 0)
    return NULL;
  read_bytes = shader_cache_read_capped(fd, buffer, sizeof(buffer));
  sceIoClose(fd);
  if (read_bytes < 0)
    return NULL;

  if (vitamips_shader_cache_parse(buffer, (uint32_t)read_bytes,
                                  VITAMIPS_VITA_SHADER_COMPILER_ABI, source,
                                  &program, &program_size) !=
      VITAMIPS_SHADER_CACHE_OK)
    return NULL;

  copy = malloc(program_size);
  if (!copy)
    return NULL;
  memcpy(copy, program, program_size);
  if (sceGxmProgramCheck(copy) < 0) {
    free(copy);
    return NULL;
  }
  sceClibPrintf("[VitaMips] shader cache hit: %s (%u bytes)\n", name,
                (unsigned)program_size);
  return copy;
}

SceGxmProgram *vitamips_vita_shader_disk_cache_load(const char *name,
                                                    const char *source)
{
  char path[96];
  SceGxmProgram *program;
  if (!name || !source)
    return NULL;
  /* Each file is checked against the source, so a stale one is only a miss. */
  shader_cache_path(path, sizeof(path), name);
  program = shader_cache_load_file(path, name, source);
  if (program)
    return program;
  shader_bundle_path(path, sizeof(path), name);
  return shader_cache_load_file(path, name, source);
}

int vitamips_vita_shader_disk_cache_list(const char *prefix,
                                         void (*found)(void *context, const char *name),
                                         void *context)
{
  static const char *const directories[2] = {SHADER_CACHE_BUNDLE_DIR, SHADER_CACHE_DIR};
  size_t prefix_length = strlen(prefix);
  int count = 0;
  uint32_t which;
  for (which = 0u; which < 2u; which++) {
    SceIoDirent entry;
    SceUID dir = sceIoDopen(directories[which]);
    if (dir < 0)
      continue;
    while (sceIoDread(dir, &entry) > 0) {
      char name[64];
      const char *dot = strrchr(entry.d_name, '.');
      size_t length = dot ? (size_t)(dot - entry.d_name) : 0u;
      if (!dot || strcmp(dot, ".gxpc") != 0 || length >= sizeof(name) ||
          strncmp(entry.d_name, prefix, prefix_length) != 0)
        continue;
      memcpy(name, entry.d_name, length);
      name[length] = '\0';
      found(context, name);
      count++;
    }
    sceIoDclose(dir);
  }
  return count;
}

void vitamips_vita_shader_disk_cache_store(const char *name,
                                           const char *source,
                                           const SceGxmProgram *program)
{
  char path[96];
  uint32_t program_size;
  uint32_t entry_size;
  uint8_t *buffer;
  SceUID fd;
  uint32_t written = 0u;
  int failed = 0;

  if (!name || !source || !program)
    return;
  program_size = sceGxmProgramGetSize(program);
  entry_size = vitamips_shader_cache_entry_size(program_size);
  if (entry_size == 0u || entry_size > SHADER_CACHE_MAX_FILE_SIZE)
    return;
  buffer = malloc(entry_size);
  if (!buffer)
    return;
  if (vitamips_shader_cache_serialize(
          buffer, entry_size, VITAMIPS_VITA_SHADER_COMPILER_ABI, source,
          program, program_size) < 0) {
    free(buffer);
    return;
  }

  /* Best-effort: a read-only card or full storage must not fail startup,
     the shader compiled fine this run regardless of whether it persists. */
  sceIoMkdir(SHADER_CACHE_ROOT, 0777);
  sceIoMkdir(SHADER_CACHE_DIR, 0777);
  shader_cache_path(path, sizeof(path), name);
  fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
  if (fd < 0) {
    sceClibPrintf("[VitaMips] shader cache store open failed: %s (%d)\n",
                  name, fd);
    free(buffer);
    return;
  }
  while (written < entry_size) {
    SceSSize chunk =
        sceIoWrite(fd, buffer + written, entry_size - written);
    if (chunk <= 0) {
      failed = 1;
      break;
    }
    written += (uint32_t)chunk;
  }
  sceIoClose(fd);
  free(buffer);
  if (failed)
    sceClibPrintf("[VitaMips] shader cache store write failed: %s\n",
                  name);
  else
    sceClibPrintf("[VitaMips] shader cache stored: %s (%u bytes)\n", name,
                  (unsigned)entry_size);
}
