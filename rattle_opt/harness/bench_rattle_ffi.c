#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ringbuffer.h"
#include "ringbuffer_rattle.h"

extern void up_ring_buffer_init(ring_buffer_t *buffer, char *buf, size_t buf_size);
extern void up_ring_buffer_queue_arr(ring_buffer_t *buffer, const char *data, ring_buffer_size_t size);
extern ring_buffer_size_t up_ring_buffer_dequeue_arr(ring_buffer_t *buffer, char *data, ring_buffer_size_t len);

static volatile uint64_t g_sink = 0;

static uint64_t now_ns(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
  return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static int cmp_double(const void *a, const void *b) {
  double da = *(const double *)a;
  double db = *(const double *)b;
  return (da > db) - (da < db);
}

#define ROUNDS 25
#define LOG2_CAP 12u
#define CAP (1u << LOG2_CAP)

static double bench_roundtrip(int arm, size_t chunk, size_t iters) {
  char rb_mem[CAP];
  char in_buf[8192];
  char out_buf[8192];
  for (size_t i = 0; i < sizeof(in_buf); i++) in_buf[i] = (char)(i * 31u + 7u);
  memset(rb_mem, 0, sizeof(rb_mem));
  memset(out_buf, 0, sizeof(out_buf));

  double samples[ROUNDS];
  for (int r = -3; r < ROUNDS; r++) {
    ring_buffer_t rb;
    if (arm == 0) up_ring_buffer_init(&rb, rb_mem, CAP);
    else ring_buffer_init(&rb, rb_mem, CAP);
    size_t h = 17, t = 17;
    rb.head_index = 17;
    rb.tail_index = 17;

    uint64_t t0 = now_ns();
    uint64_t acc = 0;
    for (size_t it = 0; it < iters; it++) {
      if (arm == 0) {
        up_ring_buffer_queue_arr(&rb, in_buf, chunk);
        size_t got = up_ring_buffer_dequeue_arr(&rb, out_buf, chunk);
        acc += (uint64_t)(unsigned char)out_buf[0] + got;
      } else if (arm == 1) {
        ring_buffer_queue_arr(&rb, in_buf, chunk);
        size_t got = ring_buffer_dequeue_arr(&rb, out_buf, chunk);
        acc += (uint64_t)(unsigned char)out_buf[0] + got;
      } else if (arm == 2) {
        ringbuffer_rattle_queue_arr_base((uint8_t *)rb_mem, CAP, LOG2_CAP, &h, &t, (const uint8_t *)in_buf, chunk);
        size_t got = ringbuffer_rattle_dequeue_arr_base((const uint8_t *)rb_mem, CAP, LOG2_CAP, h, &t, (uint8_t *)out_buf, chunk);
        acc += (uint64_t)(unsigned char)out_buf[0] + got;
      } else {
        ringbuffer_rattle_queue_arr_opt((uint8_t *)rb_mem, CAP, LOG2_CAP, &h, &t, (const uint8_t *)in_buf, chunk);
        size_t got = ringbuffer_rattle_dequeue_arr_opt((const uint8_t *)rb_mem, CAP, LOG2_CAP, h, &t, (uint8_t *)out_buf, chunk);
        acc += (uint64_t)(unsigned char)out_buf[0] + got;
      }
    }
    uint64_t t1 = now_ns();
    g_sink ^= acc;
    if (r >= 0) {
      samples[r] = (double)(t1 - t0) / (double)iters;
    }
  }
  qsort(samples, ROUNDS, sizeof(double), cmp_double);
  return samples[ROUNDS / 2];
}

static double bench_overwrite_queue(int arm, size_t chunk, size_t iters) {
  char rb_mem[CAP];
  char in_buf[8192];
  for (size_t i = 0; i < sizeof(in_buf); i++) in_buf[i] = (char)(i * 17u + 3u);
  memset(rb_mem, 0, sizeof(rb_mem));

  double samples[ROUNDS];
  for (int r = -3; r < ROUNDS; r++) {
    ring_buffer_t rb;
    if (arm == 0) up_ring_buffer_init(&rb, rb_mem, CAP);
    else ring_buffer_init(&rb, rb_mem, CAP);
    size_t h = 13, t = 0;
    rb.head_index = 13;
    rb.tail_index = 0;

    uint64_t t0 = now_ns();
    for (size_t it = 0; it < iters; it++) {
      if (arm == 0) {
        up_ring_buffer_queue_arr(&rb, in_buf, chunk);
      } else if (arm == 1) {
        ring_buffer_queue_arr(&rb, in_buf, chunk);
      } else if (arm == 2) {
        ringbuffer_rattle_queue_arr_base((uint8_t *)rb_mem, CAP, LOG2_CAP, &h, &t, (const uint8_t *)in_buf, chunk);
      } else {
        ringbuffer_rattle_queue_arr_opt((uint8_t *)rb_mem, CAP, LOG2_CAP, &h, &t, (const uint8_t *)in_buf, chunk);
      }
    }
    uint64_t t1 = now_ns();
    g_sink ^= (uint64_t)(unsigned char)rb_mem[0] + rb.head_index + h;
    if (r >= 0) {
      samples[r] = (double)(t1 - t0) / (double)iters;
    }
  }
  qsort(samples, ROUNDS, sizeof(double), cmp_double);
  return samples[ROUNDS / 2];
}

int main(void) {
  size_t rt_chunks[] = {1, 4, 8, 16, 64, 256, 1024, 2048};
  printf("Workload (cap=4096)          | upstream(ns) | native(ns) | speedup | r-base(ns) | r-opt(ns) | capture\n");
  printf("-----------------------------+--------------+------------+---------+------------+-----------+--------\n");
  for (size_t i = 0; i < sizeof(rt_chunks) / sizeof(rt_chunks[0]); i++) {
    size_t n = rt_chunks[i];
    size_t iters = (n <= 64) ? 20000 : (n <= 256 ? 10000 : 4000);
    double t_up  = bench_roundtrip(0, n, iters);
    double t_nat = bench_roundtrip(1, n, iters);
    double t_rb  = bench_roundtrip(2, n, iters);
    double t_ro  = bench_roundtrip(3, n, iters);
    printf("queue+dequeue N=%-4zu         | %12.1f | %10.1f | %6.2fx | %10.1f | %9.1f | %6.1f%%\n",
           n, t_up, t_nat, t_up / t_nat, t_rb, t_ro, (t_ro / t_nat) * 100.0);
  }
  size_t ov_chunks[] = {4096, 8192};
  for (size_t i = 0; i < sizeof(ov_chunks) / sizeof(ov_chunks[0]); i++) {
    size_t n = ov_chunks[i];
    size_t iters = 2000;
    double t_up  = bench_overwrite_queue(0, n, iters);
    double t_nat = bench_overwrite_queue(1, n, iters);
    double t_rb  = bench_overwrite_queue(2, n, iters);
    double t_ro  = bench_overwrite_queue(3, n, iters);
    printf("queue overwrite N=%-4zu       | %12.1f | %10.1f | %6.2fx | %10.1f | %9.1f | %6.1f%%\n",
           n, t_up, t_nat, t_up / t_nat, t_rb, t_ro, (t_ro / t_nat) * 100.0);
  }
  return 0;
}
