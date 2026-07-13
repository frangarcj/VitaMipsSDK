#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/log.h>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (0)

int main(void)
{
  VitaMipsLogRing ring;
  char output[VITAMIPS_LOG_CAPACITY + 1];
  char input[VITAMIPS_LOG_CAPACITY];
  size_t i;

  memset(&ring, 0xa5, sizeof(ring));
  vitamips_log_init(&ring);
  CHECK(ring.head == 0 && ring.tail == 0 && ring.dropped == 0);
  CHECK(vitamips_log_write(&ring, "Hello", 5) == 5);
  CHECK(vitamips_log_read(&ring, output, 2) == 2);
  CHECK(memcmp(output, "He", 2) == 0);
  CHECK(vitamips_log_read(&ring, output, sizeof(output)) == 3);
  CHECK(memcmp(output, "llo", 3) == 0);

  for (i = 0; i < sizeof(input); i++)
    input[i] = (char)i;
  CHECK(vitamips_log_write(&ring, input, sizeof(input)) == sizeof(input));
  CHECK(vitamips_log_write(&ring, "drop", 4) == 0);
  CHECK(ring.dropped == 4);
  CHECK(vitamips_log_read(&ring, output, sizeof(output)) == sizeof(input));
  CHECK(memcmp(output, input, sizeof(input)) == 0);

  /* Exercise modulo addressing and uint32_t counter wrap. */
  ring.head = UINT32_MAX - 3u;
  ring.tail = UINT32_MAX - 3u;
  ring.dropped = 0;
  CHECK(vitamips_log_write(&ring, "wrap-around", 11) == 11);
  CHECK(vitamips_log_read(&ring, output, sizeof(output)) == 11);
  CHECK(memcmp(output, "wrap-around", 11) == 0);
  CHECK(ring.head == 7u && ring.tail == 7u);

  /* Long-running producer/consumer alternation must preserve byte order. */
  vitamips_log_init(&ring);
  for (i = 0; i < 10000; i++) {
    char byte = (char)i;
    CHECK(vitamips_log_write(&ring, &byte, 1) == 1);
    CHECK(vitamips_log_read(&ring, output, 1) == 1);
    CHECK(output[0] == byte);
  }
  CHECK(ring.dropped == 0);

  puts("ok: MIPS-to-ARM log ring");
  return 0;
}
