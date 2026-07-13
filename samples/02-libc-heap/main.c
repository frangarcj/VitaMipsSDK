#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include <vitamips/mips/runtime.h>
#include <vitamips/mips/time.h>

static unsigned failures;

static void wait_log_drain(void)
{
  volatile VitaMipsLogRing *log = &vitamips_mips_shared()->log;
  while (log->tail != log->head) { }
}

static void report(const char *name, int passed, int line)
{
  if (passed)
    printf("PASS %-18s\n", name);
  else {
    printf("FAIL %-18s line=%d errno=%d\n", name, line, errno);
    failures++;
  }
  wait_log_drain();
}

#define CHECK(name, expression) report(name, !!(expression), __LINE__)

int main(int argc, char **argv)
{
  volatile VitaMipsShared *shared = vitamips_mips_shared();
  unsigned char *memory;
  unsigned char *zeroed;
  char text[96];
  char *end;
  struct stat status;
  struct timeval wall;
  struct timespec monotonic;
  uint64_t before;
  uint64_t after;
  size_t i;
  volatile unsigned spin;
  (void)argc;
  (void)argv;

  while (!shared->arm_ready) { }
  puts("VitaMipsSDK 02-libc-heap");
  wait_log_drain();

  memory = (unsigned char *)malloc(64);
  CHECK("malloc", memory != NULL && ((uintptr_t)memory & 7u) == 0);
  if (memory) {
    for (i = 0; i < 64; i++)
      memory[i] = (unsigned char)(i ^ 0x5a);
  }

  zeroed = (unsigned char *)calloc(32, 1);
  CHECK("calloc", zeroed != NULL);
  if (zeroed) {
    for (i = 0; i < 32 && zeroed[i] == 0; i++) { }
    CHECK("calloc-zero", i == 32);
  }

  memory = (unsigned char *)realloc(memory, 96);
  CHECK("realloc", memory != NULL);
  if (memory) {
    for (i = 0; i < 64 && memory[i] == (unsigned char)(i ^ 0x5a); i++) { }
    CHECK("realloc-preserve", i == 64);
  }

  CHECK("snprintf", snprintf(text, sizeof(text), "%s:%d:%08x",
                              "format", -7, 0x2au) == 18 &&
                    strcmp(text, "format:-7:0000002a") == 0);
  errno = 0;
  CHECK("strtol", strtol("  -0x2a!", &end, 0) == -42 && *end == '!');

  errno = 0;
  CHECK("errno-ENOSYS", close(-1) == -1 && errno == ENOSYS);
  memset(&status, 0, sizeof(status));
  CHECK("fstat-stdout", fstat(1, &status) == 0 && S_ISCHR(status.st_mode));
  CHECK("isatty", isatty(1) == 1);

  before = vitamips_time_monotonic_us();
  after = before;
  for (spin = 0; spin < 10000000u && after == before; spin++)
    after = vitamips_time_monotonic_us();
  CHECK("monotonic-native", after > before);
  CHECK("gettimeofday", gettimeofday(&wall, NULL) == 0);
  CHECK("rtc-unix-epoch", wall.tv_sec > 1577836800);
  CHECK("clock_gettime", clock_gettime(CLOCK_MONOTONIC, &monotonic) == 0);

  free(memory);
  free(zeroed);
  printf("RESULT %s failures=%u elapsed_us=%llu\n",
         failures ? "FAIL" : "PASS", failures,
         (unsigned long long)after);
  wait_log_drain();
  return failures ? 1 : 0;
}
