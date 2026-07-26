#include <vitamips/shader_cache.h>

#include <string.h>

/* Mirrors vitamips_ge_texture_content_hash() in ge_texture_codec.c
   (standard 64-bit FNV-1a). Duplicated locally rather than shared so this
   module stays a dependency-free, pure buffer-in/buffer-out format with
   no ties to the GE texture pipeline. */
static uint64_t shader_cache_fnv1a(const void *data, uint32_t size)
{
  const uint8_t *bytes = data;
  uint64_t hash = UINT64_C(14695981039346656037);
  uint32_t index;

  for (index = 0u; index < size; index++) {
    hash ^= bytes[index];
    hash *= UINT64_C(1099511628211);
  }
  return hash;
}

uint32_t vitamips_shader_cache_entry_size(uint32_t program_size)
{
  if (program_size > VITAMIPS_SHADER_CACHE_MAX_PROGRAM_SIZE)
    return 0u;
  return VITAMIPS_SHADER_CACHE_HEADER_SIZE + program_size;
}

int vitamips_shader_cache_serialize(void *buffer, uint32_t buffer_size,
                                    uint32_t abi_tag, const char *source,
                                    const void *program,
                                    uint32_t program_size)
{
  uint8_t *bytes = buffer;
  uint32_t entry_size;
  uint32_t magic = VITAMIPS_SHADER_CACHE_MAGIC;
  uint32_t version = VITAMIPS_SHADER_CACHE_FORMAT_VERSION;
  uint64_t source_hash;
  uint64_t checksum;

  if (!buffer || !source || (!program && program_size != 0u))
    return VITAMIPS_SHADER_CACHE_ERR_ARGS;
  entry_size = vitamips_shader_cache_entry_size(program_size);
  if (entry_size == 0u)
    return VITAMIPS_SHADER_CACHE_ERR_SIZE;
  if (buffer_size < entry_size)
    return VITAMIPS_SHADER_CACHE_ERR_BUFFER;

  source_hash = shader_cache_fnv1a(source, (uint32_t)strlen(source));
  checksum = shader_cache_fnv1a(program, program_size);

  memcpy(bytes + 0, &magic, sizeof(magic));
  memcpy(bytes + 4, &version, sizeof(version));
  memcpy(bytes + 8, &abi_tag, sizeof(abi_tag));
  memcpy(bytes + 12, &source_hash, sizeof(source_hash));
  memcpy(bytes + 20, &program_size, sizeof(program_size));
  memcpy(bytes + 24, &checksum, sizeof(checksum));
  if (program_size != 0u)
    memcpy(bytes + VITAMIPS_SHADER_CACHE_HEADER_SIZE, program, program_size);
  return (int)entry_size;
}

int vitamips_shader_cache_parse(const void *buffer, uint32_t buffer_size,
                                 uint32_t abi_tag, const char *source,
                                 const void **program_out,
                                 uint32_t *program_size_out)
{
  const uint8_t *bytes = buffer;
  uint32_t magic;
  uint32_t version;
  uint32_t stored_abi;
  uint64_t stored_source_hash;
  uint64_t stored_checksum;
  uint64_t expected;
  uint32_t program_size;
  uint32_t entry_size;

  if (!buffer || !source || !program_out || !program_size_out)
    return VITAMIPS_SHADER_CACHE_ERR_ARGS;
  if (buffer_size < VITAMIPS_SHADER_CACHE_HEADER_SIZE)
    return VITAMIPS_SHADER_CACHE_ERR_BUFFER;

  memcpy(&magic, bytes + 0, sizeof(magic));
  if (magic != VITAMIPS_SHADER_CACHE_MAGIC)
    return VITAMIPS_SHADER_CACHE_ERR_MAGIC;
  memcpy(&version, bytes + 4, sizeof(version));
  if (version != VITAMIPS_SHADER_CACHE_FORMAT_VERSION)
    return VITAMIPS_SHADER_CACHE_ERR_VERSION;
  memcpy(&stored_abi, bytes + 8, sizeof(stored_abi));
  if (stored_abi != abi_tag)
    return VITAMIPS_SHADER_CACHE_ERR_ABI;
  memcpy(&stored_source_hash, bytes + 12, sizeof(stored_source_hash));
  expected = shader_cache_fnv1a(source, (uint32_t)strlen(source));
  if (stored_source_hash != expected)
    return VITAMIPS_SHADER_CACHE_ERR_SOURCE_HASH;
  memcpy(&program_size, bytes + 20, sizeof(program_size));
  if (program_size > VITAMIPS_SHADER_CACHE_MAX_PROGRAM_SIZE)
    return VITAMIPS_SHADER_CACHE_ERR_SIZE;
  entry_size = VITAMIPS_SHADER_CACHE_HEADER_SIZE + program_size;
  if (buffer_size < entry_size)
    return VITAMIPS_SHADER_CACHE_ERR_BUFFER;
  memcpy(&stored_checksum, bytes + 24, sizeof(stored_checksum));
  expected = shader_cache_fnv1a(bytes + VITAMIPS_SHADER_CACHE_HEADER_SIZE,
                                program_size);
  if (stored_checksum != expected)
    return VITAMIPS_SHADER_CACHE_ERR_CHECKSUM;

  *program_out = bytes + VITAMIPS_SHADER_CACHE_HEADER_SIZE;
  *program_size_out = program_size;
  return VITAMIPS_SHADER_CACHE_OK;
}
