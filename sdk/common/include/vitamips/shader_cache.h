#ifndef VITAMIPS_SHADER_CACHE_H
#define VITAMIPS_SHADER_CACHE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Portable, file-I/O-free serialization for a single on-disk shader cache
   entry: a precompiled SceGxmProgram blob keyed by the Cg source it was
   compiled from and the compiler/ABI that compiled it. See
   ARCHITECTURE_PERFORMANCE_REVIEW.md P3: vitaShaRK/SceShaccCg compiles the
   same fixed GE/scanout shaders on every start; there is no offline Cg
   compiler in this toolchain to ship precompiled GXP instead, so a
   versioned disk cache of the runtime-compiled output is the reproducible
   fallback. This module only serializes/validates buffers in memory -- the
   Vita-side gxm layer owns sceIoOpen/Read/Write and the cache file path.

   Wire layout (32-byte header, little-endian native on both the x86_64
   host test build and the Vita ARM target -- no byte-swapping is
   performed since both are little-endian):

     offset  size  field
     0       4     magic             VITAMIPS_SHADER_CACHE_MAGIC
     4       4     format_version    VITAMIPS_SHADER_CACHE_FORMAT_VERSION
     8       4     abi_tag           caller-supplied compiler/ABI id
     12      8     source_hash       FNV-1a-64 over the Cg source text
     20      4     program_size      byte length of the program blob
     24      8     checksum          FNV-1a-64 over the program blob
     32      N     program bytes     raw SceGxmProgram blob, N=program_size

   A caller validates a candidate cache entry by supplying the Cg source
   it would otherwise compile and the ABI tag of the compiler it would
   otherwise invoke; vitamips_shader_cache_parse() rejects the entry the
   moment any of magic, format version, ABI tag, source hash, declared
   size or payload checksum fails to match, so a stale, foreign or
   corrupted file is never handed back as if it were a valid compiled
   program. */

#define VITAMIPS_SHADER_CACHE_MAGIC 0x53484356u /* "VCHS", little-endian */
#define VITAMIPS_SHADER_CACHE_FORMAT_VERSION 1u
#define VITAMIPS_SHADER_CACHE_HEADER_SIZE 32u

/* Sanity bound on program_size, independent of any particular caller's
   storage limit: guards vitamips_shader_cache_entry_size()/parse() against
   a corrupted or hostile program_size field driving an absurd size
   computation before any real buffer bound is checked. 16 MiB is far
   larger than any fixed GE/scanout shader will ever produce. */
#define VITAMIPS_SHADER_CACHE_MAX_PROGRAM_SIZE (16u * 1024u * 1024u)

enum {
  VITAMIPS_SHADER_CACHE_OK = 0,
  VITAMIPS_SHADER_CACHE_ERR_ARGS = -1,
  /* Destination/source buffer is too small for the entry it must hold,
     including a buffer that is shorter than the program_size a parsed
     header claims (a truncated file). */
  VITAMIPS_SHADER_CACHE_ERR_BUFFER = -2,
  VITAMIPS_SHADER_CACHE_ERR_MAGIC = -3,
  VITAMIPS_SHADER_CACHE_ERR_VERSION = -4,
  VITAMIPS_SHADER_CACHE_ERR_ABI = -5,
  VITAMIPS_SHADER_CACHE_ERR_SOURCE_HASH = -6,
  VITAMIPS_SHADER_CACHE_ERR_SIZE = -7,
  VITAMIPS_SHADER_CACHE_ERR_CHECKSUM = -8
};

/* Total serialized size for a program of program_size bytes
   (VITAMIPS_SHADER_CACHE_HEADER_SIZE + program_size), or 0 if program_size
   exceeds VITAMIPS_SHADER_CACHE_MAX_PROGRAM_SIZE. */
uint32_t vitamips_shader_cache_entry_size(uint32_t program_size);

/* Serializes one cache entry into buffer (capacity buffer_size). source is
   the NUL-terminated Cg source string the program was compiled from; its
   FNV-1a-64 hash becomes part of the cache key together with abi_tag.
   Returns the number of bytes written
   (== vitamips_shader_cache_entry_size(program_size)) on success, or a
   negative VITAMIPS_SHADER_CACHE_ERR_* code. Does not allocate, free or
   touch any file. */
int vitamips_shader_cache_serialize(void *buffer, uint32_t buffer_size,
                                    uint32_t abi_tag, const char *source,
                                    const void *program,
                                    uint32_t program_size);

/* Validates buffer (as produced by vitamips_shader_cache_serialize, e.g.
   read back from disk) against abi_tag and source. On a valid match,
   points *program_out at the program bytes inside buffer and
   *program_size_out at their length, and returns
   VITAMIPS_SHADER_CACHE_OK. buffer is not copied or freed by this module
   -- it must outlive *program_out. On any mismatch returns the negative
   VITAMIPS_SHADER_CACHE_ERR_* code for the first check that failed, in
   this order: buffer too short for a header, magic, format version, ABI
   tag, source hash, declared program size (bounds and, together with the
   header, against buffer_size), payload checksum. */
int vitamips_shader_cache_parse(const void *buffer, uint32_t buffer_size,
                                 uint32_t abi_tag, const char *source,
                                 const void **program_out,
                                 uint32_t *program_size_out);

#ifdef __cplusplus
}
#endif

#endif
