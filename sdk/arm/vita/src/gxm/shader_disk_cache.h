#ifndef VITAMIPS_ARM_VITA_GXM_SHADER_DISK_CACHE_H
#define VITAMIPS_ARM_VITA_GXM_SHADER_DISK_CACHE_H

#include <psp2/gxm.h>

/* On-disk cache of vitaShaRK-compiled GXP programs for the fixed GE and
   scanout shaders (ARCHITECTURE_PERFORMANCE_REVIEW.md P3). There is no
   offline Cg compiler in this toolchain to ship precompiled GXP instead
   (the checked-in runner/vita/shaders/clear_{v,f}.gxp were produced
   externally), so caching the runtime-compiled output across starts is
   the reproducible fallback: a warm cache skips SceShaccCg entirely, a
   cold or invalidated one recompiles exactly as before and refreshes the
   cache file. Wire format is sdk/common/include/vitamips/shader_cache.h;
   this layer only owns the file path and sceIo calls.

   Bump when a vitaShaRK/SceShaccCg update could change the compiled GXP
   bytes for identical Cg source (e.g. bundling a new
   libshacccg.suprx/vitaShaRK release) -- shark exposes no queryable
   compiler version, so this is a manually maintained tag. Do NOT bump
   for Cg source text edits (already covered by the entry's source hash)
   or for shader_cache.h wire-format changes (covered by
   VITAMIPS_SHADER_CACHE_FORMAT_VERSION); bumping here only forces every
   existing on-disk cache entry to miss and recompile once. */
#define VITAMIPS_VITA_SHADER_COMPILER_ABI 1u

/* Loads and validates
   ux0:data/VitaMips/shadercache/<name>.gxpc against source and
   VITAMIPS_VITA_SHADER_COMPILER_ABI. On a valid hit, returns a malloc'd
   copy of the SceGxmProgram blob that has already passed
   sceGxmProgramCheck() -- freed exactly like a fresh
   shark_compile_shader_extended() result (plain free()), so the existing
   ge_init_rollback()/scanout_init_rollback() teardown in ge.c/scanout.c
   works unmodified regardless of whether a program came from the cache
   or from a live compile. Returns NULL on a miss, a validation failure,
   or any I/O error -- the caller falls back to compiling with vitaShaRK. */
SceGxmProgram *vitamips_vita_shader_disk_cache_load(const char *name,
                                                    const char *source);

/* Best-effort persists a freshly compiled program to
   ux0:data/VitaMips/shadercache/<name>.gxpc (creating the directory if
   needed) so a future start can skip vitaShaRK for this shader. Failure
   (read-only card, full storage, ...) is logged and otherwise ignored --
   it must never fail startup; the shader already compiled this run keeps
   working regardless. */
void vitamips_vita_shader_disk_cache_store(const char *name,
                                           const char *source,
                                           const SceGxmProgram *program);

/* Calls found with the name of every cached or bundled shader starting with prefix. */
int vitamips_vita_shader_disk_cache_list(const char *prefix,
                                         void (*found)(void *context, const char *name),
                                         void *context);

#endif
