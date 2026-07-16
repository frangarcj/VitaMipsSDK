#include <stdint.h>
#include <stdio.h>

#include <vitamips/mips/mmu.h>

static unsigned int checks;
static unsigned int failures;

#define CHECK(expr) do { \
  checks++; \
  if (!(expr)) { \
    failures++; \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
  } \
} while (0)

int main(void)
{
  CHECK(vitamips_memory_protection_address_valid(0x08000000u));
  CHECK(vitamips_memory_protection_address_valid(0x087fffffu));
  CHECK(!vitamips_memory_protection_address_valid(0x07ffffffu));
  CHECK(!vitamips_memory_protection_address_valid(0x08800000u));
  CHECK(vitamips_memory_protection_block(0x08000000u) == 0u);
  CHECK(vitamips_memory_protection_block(0x08040000u) == 1u);
  CHECK(vitamips_memory_protection_block(0x087fffffu) == 31u);
  CHECK(vitamips_memory_protection_replace(0xccccccccu, 1u, 0xfu) ==
        0xccccccfcu);
  CHECK(vitamips_memory_protection_replace(0xffffffffu, 9u, 0xcu) ==
        0xffffffcfu);
  CHECK(vitamips_memory_protection_replace(0u, 31u, 0xfu) == 0xf0000000u);

  printf("mips memory: %u checks, %u failures\n", checks, failures);
  return failures != 0u;
}
