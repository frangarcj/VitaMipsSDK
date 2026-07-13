#ifndef VITAMIPS_LOG_H
#define VITAMIPS_LOG_H

#include <stddef.h>
#include <stdint.h>

/* Must divide 2^32 so modulo addressing remains continuous when the monotonic
   head/tail counters wrap. */
#define VITAMIPS_LOG_CAPACITY 64u

/* Single-producer (MIPS), single-consumer (ARM) lossy byte ring. Both sides
   access it through uncached CDRAM mappings. Indices are monotonic uint32_t
   counters, so wrapping is well-defined. */
typedef struct VitaMipsLogRing {
  volatile uint32_t head;
  volatile uint32_t tail;
  volatile uint32_t dropped;
  volatile char data[VITAMIPS_LOG_CAPACITY];
} VitaMipsLogRing;

static inline void vitamips_log_barrier(void)
{
#if defined(__GNUC__) || defined(__clang__)
  __sync_synchronize();
#endif
}

static inline void vitamips_log_init(volatile VitaMipsLogRing *ring)
{
  ring->head = 0;
  ring->tail = 0;
  ring->dropped = 0;
  vitamips_log_barrier();
}

static inline size_t vitamips_log_write(volatile VitaMipsLogRing *ring,
                                        const char *data, size_t size)
{
  uint32_t head = ring->head;
  uint32_t tail = ring->tail;
  size_t written = 0;
  while (written < size && head - tail < VITAMIPS_LOG_CAPACITY) {
    ring->data[head % VITAMIPS_LOG_CAPACITY] = data[written++];
    head++;
  }
  if (written != 0) {
    vitamips_log_barrier();
    ring->head = head;
  }
  if (written < size)
    ring->dropped += (uint32_t)(size - written);
  return written;
}

static inline size_t vitamips_log_read(volatile VitaMipsLogRing *ring,
                                       char *data, size_t capacity)
{
  uint32_t tail = ring->tail;
  uint32_t head = ring->head;
  size_t read = 0;
  vitamips_log_barrier();
  while (read < capacity && tail != head) {
    data[read++] = ring->data[tail % VITAMIPS_LOG_CAPACITY];
    tail++;
  }
  if (read != 0) {
    vitamips_log_barrier();
    ring->tail = tail;
  }
  return read;
}

#endif
