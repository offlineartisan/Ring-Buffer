#include <string.h>
#include "ringbuffer.h"

/**
 * @file
 * Implementation of ring buffer functions.
 */

void ring_buffer_init(ring_buffer_t *buffer, char *buf, size_t buf_size) {
  RING_BUFFER_ASSERT(RING_BUFFER_IS_POWER_OF_TWO(buf_size) == 1);
  buffer->buffer = buf;
  buffer->buffer_mask = buf_size - 1;
  buffer->tail_index = 0;
  buffer->head_index = 0;
}

void ring_buffer_queue(ring_buffer_t *buffer, char data) {
  /* Is buffer full? */
  if(ring_buffer_is_full(buffer)) {
    /* Is going to overwrite the oldest byte */
    /* Increase tail index */
    buffer->tail_index = ((buffer->tail_index + 1) & RING_BUFFER_MASK(buffer));
  }

  /* Place data in buffer */
  buffer->buffer[buffer->head_index] = data;
  buffer->head_index = ((buffer->head_index + 1) & RING_BUFFER_MASK(buffer));
}

void ring_buffer_queue_arr(ring_buffer_t *buffer, const char *data, ring_buffer_size_t size) {
  if(size == 0) {
    return;
  }

  ring_buffer_size_t mask = RING_BUFFER_MASK(buffer);
  ring_buffer_size_t buf_size = mask + 1;
  ring_buffer_size_t head = buffer->head_index;
  ring_buffer_size_t free_slots = mask - ring_buffer_num_items(buffer);
  ring_buffer_size_t new_head = (head + size) & mask;

  if(size > free_slots) {
    /* Overwriting oldest bytes leaves the buffer full */
    buffer->tail_index = (new_head + 1) & mask;
  }

  ring_buffer_size_t copy_size = size;
  ring_buffer_size_t write_idx = head;
  if(size > buf_size) {
    /* Only the last buf_size bytes remain in the backing array */
    data += size - buf_size;
    copy_size = buf_size;
    write_idx = new_head;
  }

  ring_buffer_size_t first = buf_size - write_idx;
  if(copy_size < first) {
    first = copy_size;
  }
  memcpy(buffer->buffer + write_idx, data, first);
  ring_buffer_size_t second = copy_size - first;
  if(second > 0) {
    memcpy(buffer->buffer, data + first, second);
  }

  buffer->head_index = new_head;
}

uint8_t ring_buffer_dequeue(ring_buffer_t *buffer, char *data) {
  if(ring_buffer_is_empty(buffer)) {
    /* No items */
    return 0;
  }

  *data = buffer->buffer[buffer->tail_index];
  buffer->tail_index = ((buffer->tail_index + 1) & RING_BUFFER_MASK(buffer));
  return 1;
}

ring_buffer_size_t ring_buffer_dequeue_arr(ring_buffer_t *buffer, char *data, ring_buffer_size_t len) {
  ring_buffer_size_t avail = ring_buffer_num_items(buffer);
  ring_buffer_size_t count = (len < avail) ? len : avail;
  if(count == 0) {
    /* No items */
    return 0;
  }

  ring_buffer_size_t mask = RING_BUFFER_MASK(buffer);
  ring_buffer_size_t buf_size = mask + 1;
  ring_buffer_size_t tail = buffer->tail_index;
  ring_buffer_size_t first = buf_size - tail;
  if(count < first) {
    first = count;
  }
  memcpy(data, buffer->buffer + tail, first);
  ring_buffer_size_t second = count - first;
  if(second > 0) {
    memcpy(data + first, buffer->buffer, second);
  }

  buffer->tail_index = (tail + count) & mask;
  return count;
}

uint8_t ring_buffer_peek(ring_buffer_t *buffer, char *data, ring_buffer_size_t index) {
  if(index >= ring_buffer_num_items(buffer)) {
    /* No items at index */
    return 0;
  }

  /* Add index to pointer */
  ring_buffer_size_t data_index = ((buffer->tail_index + index) & RING_BUFFER_MASK(buffer));
  *data = buffer->buffer[data_index];
  return 1;
}

extern inline uint8_t ring_buffer_is_empty(ring_buffer_t *buffer);
extern inline uint8_t ring_buffer_is_full(ring_buffer_t *buffer);
extern inline ring_buffer_size_t ring_buffer_num_items(ring_buffer_t *buffer);

