#ifndef RINGBUFFER_RATTLE_H
#define RINGBUFFER_RATTLE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Proved byte-at-a-time ring buffer bulk enqueue (reference Rattle kernel).
 *
 * Preconditions:
 * - buf_ptr != NULL, head != NULL, tail != NULL
 * - data_ptr != NULL when data_len > 0 (and non-aliasing with buf_ptr)
 * - log2_cap < 63, buf_len == (size_t)1 << log2_cap
 * - *head < buf_len, *tail < buf_len
 */
void ringbuffer_rattle_queue_arr_base(
    uint8_t *buf_ptr,
    size_t buf_len,
    uint32_t log2_cap,
    size_t *head,
    size_t *tail,
    const uint8_t *data_ptr,
    size_t data_len);

/**
 * Proved 2-segment bulk copy ring buffer enqueue (optimized Rattle kernel).
 * Proved byte-for-byte identical to ringbuffer_rattle_queue_arr_base across
 * all data_len, including overwrite-oldest and data_len >= buf_len.
 *
 * Preconditions: identical to ringbuffer_rattle_queue_arr_base.
 */
void ringbuffer_rattle_queue_arr_opt(
    uint8_t *buf_ptr,
    size_t buf_len,
    uint32_t log2_cap,
    size_t *head,
    size_t *tail,
    const uint8_t *data_ptr,
    size_t data_len);

/**
 * Proved byte-at-a-time ring buffer bulk dequeue (reference Rattle kernel).
 *
 * Preconditions:
 * - buf_ptr != NULL, tail != NULL
 * - out_ptr != NULL when out_len > 0 (and non-aliasing with buf_ptr)
 * - log2_cap < 63, buf_len == (size_t)1 << log2_cap
 * - head < buf_len, *tail < buf_len
 * Returns number of bytes dequeued; updates *tail.
 */
size_t ringbuffer_rattle_dequeue_arr_base(
    const uint8_t *buf_ptr,
    size_t buf_len,
    uint32_t log2_cap,
    size_t head,
    size_t *tail,
    uint8_t *out_ptr,
    size_t out_len);

/**
 * Proved 2-segment bulk copy ring buffer dequeue (optimized Rattle kernel).
 * Proved byte-for-byte identical to ringbuffer_rattle_dequeue_arr_base.
 *
 * Preconditions: identical to ringbuffer_rattle_dequeue_arr_base.
 */
size_t ringbuffer_rattle_dequeue_arr_opt(
    const uint8_t *buf_ptr,
    size_t buf_len,
    uint32_t log2_cap,
    size_t head,
    size_t *tail,
    uint8_t *out_ptr,
    size_t out_len);

#ifdef __cplusplus
}
#endif

#endif /* RINGBUFFER_RATTLE_H */
