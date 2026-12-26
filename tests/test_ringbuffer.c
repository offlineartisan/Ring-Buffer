#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ringbuffer.h"

#define CHECK(cond)                                                          \
  do {                                                                       \
    if(!(cond)) {                                                            \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
      exit(1);                                                               \
    }                                                                        \
  } while(0)

/* Reference byte-at-a-time implementation matching single-byte API semantics. */
static void ref_queue_arr(ring_buffer_t *buffer, const char *data, ring_buffer_size_t size) {
  ring_buffer_size_t i;
  for(i = 0; i < size; i++) {
    ring_buffer_queue(buffer, data[i]);
  }
}

static ring_buffer_size_t ref_dequeue_arr(ring_buffer_t *buffer, char *data, ring_buffer_size_t len) {
  if(ring_buffer_is_empty(buffer)) {
    return 0;
  }
  ring_buffer_size_t cnt = 0;
  while((cnt < len) && ring_buffer_dequeue(buffer, data + cnt)) {
    cnt++;
  }
  return cnt;
}

static uint64_t xorshift64(uint64_t *state) {
  uint64_t x = *state;
  x ^= x << 13;
  x ^= x >> 7;
  x ^= x << 17;
  *state = x;
  return x;
}

static void assert_rb_equal(const ring_buffer_t *a, const ring_buffer_t *b, size_t cap) {
  CHECK(a->buffer_mask == b->buffer_mask);
  CHECK(a->head_index == b->head_index);
  CHECK(a->tail_index == b->tail_index);
  CHECK(memcmp(a->buffer, b->buffer, cap) == 0);
}

static void test_null_zero_length(void) {
  char buf[16];
  ring_buffer_t rb;
  memset(buf, 0x5A, sizeof(buf));
  ring_buffer_init(&rb, buf, sizeof(buf));

  /* Zero-length calls with NULL data must not dereference data or modify state. */
  ring_buffer_queue_arr(&rb, NULL, 0);
  CHECK(rb.head_index == 0);
  CHECK(rb.tail_index == 0);

  ring_buffer_queue(&rb, 'X');
  CHECK(ring_buffer_dequeue_arr(&rb, NULL, 0) == 0);
  CHECK(rb.head_index == 1);
  CHECK(rb.tail_index == 0);
}

static void test_exhaustive_small_caps(void) {
  char init_buf[16];
  char src[40];
  size_t i;
  for(i = 0; i < sizeof(init_buf); i++) {
    init_buf[i] = (char)(0xA0u ^ (i * 37u + 13u));
  }
  for(i = 0; i < sizeof(src); i++) {
    src[i] = (char)((i * 73u + 29u) & 0xFFu);
  }

  size_t caps[] = {1, 2, 4, 8, 16};
  size_t ci;
  for(ci = 0; ci < sizeof(caps) / sizeof(caps[0]); ci++) {
    size_t cap = caps[ci];
    size_t h, t, sz;
    for(h = 0; h < cap; h++) {
      for(t = 0; t < cap; t++) {
        for(sz = 0; sz <= 2 * cap + 3; sz++) {
          char b_opt[16], b_ref[16];
          ring_buffer_t rb_opt, rb_ref;

          /* Test ring_buffer_queue_arr across all (cap, head, tail, size) */
          memcpy(b_opt, init_buf, cap);
          memcpy(b_ref, init_buf, cap);
          ring_buffer_init(&rb_opt, b_opt, cap);
          ring_buffer_init(&rb_ref, b_ref, cap);
          rb_opt.head_index = rb_ref.head_index = h;
          rb_opt.tail_index = rb_ref.tail_index = t;

          ring_buffer_queue_arr(&rb_opt, src, sz);
          ref_queue_arr(&rb_ref, src, sz);
          assert_rb_equal(&rb_opt, &rb_ref, cap);

          /* Test ring_buffer_dequeue_arr across all (cap, head, tail, len) */
          char o_opt[48], o_ref[48];
          memset(o_opt, 0xCC, sz + 4);
          memset(o_ref, 0xCC, sz + 4);
          memcpy(b_opt, init_buf, cap);
          memcpy(b_ref, init_buf, cap);
          ring_buffer_init(&rb_opt, b_opt, cap);
          ring_buffer_init(&rb_ref, b_ref, cap);
          rb_opt.head_index = rb_ref.head_index = h;
          rb_opt.tail_index = rb_ref.tail_index = t;

          ring_buffer_size_t c_opt = ring_buffer_dequeue_arr(&rb_opt, o_opt, sz);
          ring_buffer_size_t c_ref = ref_dequeue_arr(&rb_ref, o_ref, sz);
          CHECK(c_opt == c_ref);
          assert_rb_equal(&rb_opt, &rb_ref, cap);
          CHECK(memcmp(o_opt, o_ref, sz + 4) == 0);
        }
      }
    }
  }
}

static void test_large_boundaries(void) {
  size_t caps[] = {64, 256, 1024, 4096};
  char init_buf[4096];
  char src[8200];
  size_t i;
  for(i = 0; i < sizeof(init_buf); i++) {
    init_buf[i] = (char)(0x3Cu ^ (i * 19u + 7u));
  }
  for(i = 0; i < sizeof(src); i++) {
    src[i] = (char)((i * 53u + 11u) & 0xFFu);
  }

  size_t ci;
  for(ci = 0; ci < sizeof(caps) / sizeof(caps[0]); ci++) {
    size_t cap = caps[ci];
    size_t mask = cap - 1;
    size_t pos[] = {0, 1, cap / 2, mask - 1, mask};
    size_t sizes[] = {
      0, 1, 2, 7, 15, 16, 31, 32,
      cap / 2, mask - 1, mask, cap, cap + 1, 2 * cap + 3
    };
    size_t hi, ti, si;
    char *b_opt = (char *)malloc(cap);
    char *b_ref = (char *)malloc(cap);
    char *o_opt = (char *)malloc(2 * cap + 16);
    char *o_ref = (char *)malloc(2 * cap + 16);
    CHECK(b_opt && b_ref && o_opt && o_ref);

    for(hi = 0; hi < sizeof(pos) / sizeof(pos[0]); hi++) {
      for(ti = 0; ti < sizeof(pos) / sizeof(pos[0]); ti++) {
        for(si = 0; si < sizeof(sizes) / sizeof(sizes[0]); si++) {
          size_t sz = sizes[si];
          ring_buffer_t rb_opt, rb_ref;

          memcpy(b_opt, init_buf, cap);
          memcpy(b_ref, init_buf, cap);
          ring_buffer_init(&rb_opt, b_opt, cap);
          ring_buffer_init(&rb_ref, b_ref, cap);
          rb_opt.head_index = rb_ref.head_index = pos[hi];
          rb_opt.tail_index = rb_ref.tail_index = pos[ti];

          ring_buffer_queue_arr(&rb_opt, src, sz);
          ref_queue_arr(&rb_ref, src, sz);
          assert_rb_equal(&rb_opt, &rb_ref, cap);

          memset(o_opt, 0x77, sz + 8);
          memset(o_ref, 0x77, sz + 8);
          memcpy(b_opt, init_buf, cap);
          memcpy(b_ref, init_buf, cap);
          ring_buffer_init(&rb_opt, b_opt, cap);
          ring_buffer_init(&rb_ref, b_ref, cap);
          rb_opt.head_index = rb_ref.head_index = pos[hi];
          rb_opt.tail_index = rb_ref.tail_index = pos[ti];

          ring_buffer_size_t c_opt = ring_buffer_dequeue_arr(&rb_opt, o_opt, sz);
          ring_buffer_size_t c_ref = ref_dequeue_arr(&rb_ref, o_ref, sz);
          CHECK(c_opt == c_ref);
          assert_rb_equal(&rb_opt, &rb_ref, cap);
          CHECK(memcmp(o_opt, o_ref, sz + 8) == 0);
        }
      }
    }

    free(b_opt);
    free(b_ref);
    free(o_opt);
    free(o_ref);
  }
}

static void test_stateful_fuzz(void) {
  uint64_t rng = 0x123456789ABCDEF0ULL;
  size_t caps[] = {2, 4, 8, 32, 256, 2048};
  size_t ci;

  for(ci = 0; ci < sizeof(caps) / sizeof(caps[0]); ci++) {
    size_t cap = caps[ci];
    char *b_opt = (char *)calloc(cap, 1);
    char *b_ref = (char *)calloc(cap, 1);
    char *in_buf = (char *)malloc(2 * cap + 16);
    char *o_opt = (char *)malloc(2 * cap + 16);
    char *o_ref = (char *)malloc(2 * cap + 16);
    CHECK(b_opt && b_ref && in_buf && o_opt && o_ref);

    ring_buffer_t rb_opt, rb_ref;
    ring_buffer_init(&rb_opt, b_opt, cap);
    ring_buffer_init(&rb_ref, b_ref, cap);

    int step;
    for(step = 0; step < 5000; step++) {
      uint64_t r = xorshift64(&rng);
      unsigned op = (unsigned)(r & 3u);
      size_t n = (size_t)((r >> 2) % (2 * cap + 5));

      if(op == 0 || op == 1) {
        size_t i;
        for(i = 0; i < n; i++) {
          in_buf[i] = (char)(xorshift64(&rng) & 0xFFu);
        }
        ring_buffer_queue_arr(&rb_opt, in_buf, n);
        ref_queue_arr(&rb_ref, in_buf, n);
      } else if(op == 2) {
        memset(o_opt, 0x5A, n + 4);
        memset(o_ref, 0x5A, n + 4);
        ring_buffer_size_t c_opt = ring_buffer_dequeue_arr(&rb_opt, o_opt, n);
        ring_buffer_size_t c_ref = ref_dequeue_arr(&rb_ref, o_ref, n);
        CHECK(c_opt == c_ref);
        CHECK(memcmp(o_opt, o_ref, n + 4) == 0);
      } else {
        /* Mix single-byte operations and peek with bulk operations */
        char c = (char)((r >> 16) & 0xFFu);
        ring_buffer_queue(&rb_opt, c);
        ring_buffer_queue(&rb_ref, c);
        if(ring_buffer_num_items(&rb_opt) > 0) {
          char p_opt = 0, p_ref = 0;
          ring_buffer_size_t idx = (ring_buffer_size_t)((r >> 24) % ring_buffer_num_items(&rb_opt));
          CHECK(ring_buffer_peek(&rb_opt, &p_opt, idx) == 1);
          CHECK(ring_buffer_peek(&rb_ref, &p_ref, idx) == 1);
          CHECK(p_opt == p_ref);
        }
      }
      assert_rb_equal(&rb_opt, &rb_ref, cap);
      CHECK(ring_buffer_num_items(&rb_opt) == ring_buffer_num_items(&rb_ref));
      CHECK(ring_buffer_is_empty(&rb_opt) == ring_buffer_is_empty(&rb_ref));
      CHECK(ring_buffer_is_full(&rb_opt) == ring_buffer_is_full(&rb_ref));
    }

    free(b_opt);
    free(b_ref);
    free(in_buf);
    free(o_opt);
    free(o_ref);
  }
}

int main(void) {
  test_null_zero_length();
  test_exhaustive_small_caps();
  test_large_boundaries();
  test_stateful_fuzz();
  printf("PASS: all ring buffer bulk queue/dequeue parity tests passed.\n");
  return 0;
}
