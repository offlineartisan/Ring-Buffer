#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ringbuffer.h"
#include "ringbuffer_rattle.h"

/* Independent exact mathematical reference (byte-at-a-time spec) */
static void ref_queue_arr(
    uint8_t *buf, size_t buf_size, size_t *head, size_t *tail,
    const uint8_t *data, size_t size)
{
    size_t mask = buf_size - 1;
    for (size_t i = 0; i < size; i++) {
        if (((*head - *tail) & mask) == mask) {
            *tail = (*tail + 1) & mask;
        }
        buf[*head] = data[i];
        *head = (*head + 1) & mask;
    }
}

static size_t ref_dequeue_arr(
    const uint8_t *buf, size_t buf_size, size_t head, size_t *tail,
    uint8_t *out, size_t len)
{
    size_t mask = buf_size - 1;
    size_t cnt = 0;
    while (cnt < len && *tail != head) {
        out[cnt++] = buf[*tail];
        *tail = (*tail + 1) & mask;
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

static uint64_t fnv1a_update(uint64_t h, const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) {
        h ^= (uint64_t)p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static uint64_t fnv1a_u64(uint64_t h, uint64_t v) {
    uint8_t b[8];
    for (int i = 0; i < 8; i++) b[i] = (uint8_t)((v >> (8 * i)) & 0xFFu);
    return fnv1a_update(h, b, 8);
}

static void check_queue_case(
    uint32_t log2_cap, size_t head0, size_t tail0,
    const uint8_t *init_buf, const uint8_t *data, size_t size,
    uint64_t *digest, uint64_t *checks)
{
    size_t cap = (size_t)1 << log2_cap;
    uint8_t *b_c    = (uint8_t *)malloc(cap);
    uint8_t *b_ref  = (uint8_t *)malloc(cap);
    uint8_t *b_base = (uint8_t *)malloc(cap);
    uint8_t *b_opt  = (uint8_t *)malloc(cap);
    assert(b_c && b_ref && b_base && b_opt);

    memcpy(b_c,    init_buf, cap);
    memcpy(b_ref,  init_buf, cap);
    memcpy(b_base, init_buf, cap);
    memcpy(b_opt,  init_buf, cap);

    ring_buffer_t rb;
    ring_buffer_init(&rb, (char *)b_c, cap);
    rb.head_index = head0;
    rb.tail_index = tail0;
    ring_buffer_queue_arr(&rb, (const char *)data, size);

    size_t h_ref = head0, t_ref = tail0;
    ref_queue_arr(b_ref, cap, &h_ref, &t_ref, data, size);

    size_t h_base = head0, t_base = tail0;
    ringbuffer_rattle_queue_arr_base(b_base, cap, log2_cap, &h_base, &t_base, data, size);

    size_t h_opt = head0, t_opt = tail0;
    ringbuffer_rattle_queue_arr_opt(b_opt, cap, log2_cap, &h_opt, &t_opt, data, size);

    if (rb.head_index != h_ref || rb.tail_index != t_ref || memcmp(b_c, b_ref, cap) != 0) {
        fprintf(stderr, "FAIL C vs ref queue: cap=%zu h0=%zu t0=%zu size=%zu\n", cap, head0, tail0, size);
        exit(1);
    }
    if (h_base != h_ref || t_base != t_ref || memcmp(b_base, b_ref, cap) != 0) {
        fprintf(stderr, "FAIL rattle-base vs ref queue: cap=%zu h0=%zu t0=%zu size=%zu\n", cap, head0, tail0, size);
        exit(1);
    }
    if (h_opt != h_ref || t_opt != t_ref || memcmp(b_opt, b_ref, cap) != 0) {
        fprintf(stderr, "FAIL rattle-opt vs ref queue: cap=%zu h0=%zu t0=%zu size=%zu\n", cap, head0, tail0, size);
        exit(1);
    }

    *digest = fnv1a_u64(*digest, rb.head_index);
    *digest = fnv1a_u64(*digest, rb.tail_index);
    *digest = fnv1a_update(*digest, b_c, cap);
    (*checks)++;

    free(b_c); free(b_ref); free(b_base); free(b_opt);
}

static void check_dequeue_case(
    uint32_t log2_cap, size_t head0, size_t tail0,
    const uint8_t *init_buf, size_t req_len,
    uint64_t *digest, uint64_t *checks)
{
    size_t cap = (size_t)1 << log2_cap;
    size_t alloc_len = req_len + 8;
    uint8_t *o_c    = (uint8_t *)malloc(alloc_len);
    uint8_t *o_ref  = (uint8_t *)malloc(alloc_len);
    uint8_t *o_base = (uint8_t *)malloc(alloc_len);
    uint8_t *o_opt  = (uint8_t *)malloc(alloc_len);
    assert(o_c && o_ref && o_base && o_opt);

    memset(o_c,    0xCC, alloc_len);
    memset(o_ref,  0xCC, alloc_len);
    memset(o_base, 0xCC, alloc_len);
    memset(o_opt,  0xCC, alloc_len);

    uint8_t *b_c = (uint8_t *)malloc(cap);
    assert(b_c);
    memcpy(b_c, init_buf, cap);

    ring_buffer_t rb;
    ring_buffer_init(&rb, (char *)b_c, cap);
    rb.head_index = head0;
    rb.tail_index = tail0;
    size_t c_c = ring_buffer_dequeue_arr(&rb, (char *)o_c, req_len);

    size_t t_ref = tail0;
    size_t c_ref = ref_dequeue_arr(init_buf, cap, head0, &t_ref, o_ref, req_len);

    size_t t_base = tail0;
    size_t c_base = ringbuffer_rattle_dequeue_arr_base(init_buf, cap, log2_cap, head0, &t_base, o_base, req_len);

    size_t t_opt = tail0;
    size_t c_opt = ringbuffer_rattle_dequeue_arr_opt(init_buf, cap, log2_cap, head0, &t_opt, o_opt, req_len);

    if (c_c != c_ref || rb.tail_index != t_ref || memcmp(o_c, o_ref, alloc_len) != 0) {
        fprintf(stderr, "FAIL C vs ref dequeue: cap=%zu h0=%zu t0=%zu req=%zu\n", cap, head0, tail0, req_len);
        exit(1);
    }
    if (c_base != c_ref || t_base != t_ref || memcmp(o_base, o_ref, alloc_len) != 0) {
        fprintf(stderr, "FAIL rattle-base vs ref dequeue: cap=%zu h0=%zu t0=%zu req=%zu\n", cap, head0, tail0, req_len);
        exit(1);
    }
    if (c_opt != c_ref || t_opt != t_ref || memcmp(o_opt, o_ref, alloc_len) != 0) {
        fprintf(stderr, "FAIL rattle-opt vs ref dequeue: cap=%zu h0=%zu t0=%zu req=%zu\n", cap, head0, tail0, req_len);
        exit(1);
    }

    *digest = fnv1a_u64(*digest, c_c);
    *digest = fnv1a_u64(*digest, rb.tail_index);
    *digest = fnv1a_update(*digest, o_c, alloc_len);
    (*checks)++;

    free(b_c); free(o_c); free(o_ref); free(o_base); free(o_opt);
}

int main(void) {
    uint64_t digest = 14695981039346656037ULL;
    uint64_t checks = 0;

    /* 1. Exhaustive sweep over small capacities cap in {1, 2, 4, 8, 16} */
    uint8_t init_buf[4096];
    uint8_t src_data[8200];
    for (size_t i = 0; i < sizeof(init_buf); i++) init_buf[i] = (uint8_t)(0xA0u ^ (i * 37u + 13u));
    for (size_t i = 0; i < sizeof(src_data); i++) src_data[i] = (uint8_t)((i * 73u + 29u) & 0xFFu);

    for (uint32_t k = 0; k <= 4; k++) {
        size_t cap = (size_t)1 << k;
        for (size_t h = 0; h < cap; h++) {
            for (size_t t = 0; t < cap; t++) {
                for (size_t sz = 0; sz <= 2 * cap + 3; sz++) {
                    check_queue_case(k, h, t, init_buf, src_data, sz, &digest, &checks);
                    check_dequeue_case(k, h, t, init_buf, sz, &digest, &checks);
                }
            }
        }
    }

    /* 2. Boundary checks on larger capacities (64, 256, 1024, 4096) */
    uint32_t large_ks[] = {6, 8, 10, 12};
    for (size_t ki = 0; ki < sizeof(large_ks) / sizeof(large_ks[0]); ki++) {
        uint32_t k = large_ks[ki];
        size_t cap = (size_t)1 << k;
        size_t mask = cap - 1;
        size_t heads[] = {0, 1, cap / 2, mask - 1, mask};
        size_t tails[] = {0, 1, cap / 2, mask - 1, mask};
        size_t sizes[] = {0, 1, 2, 7, 15, 16, 31, 32, cap / 2, mask - 1, mask, cap, cap + 1, 2 * cap + 3};
        for (size_t hi = 0; hi < 5; hi++) {
            for (size_t ti = 0; ti < 5; ti++) {
                for (size_t si = 0; si < sizeof(sizes) / sizeof(sizes[0]); si++) {
                    check_queue_case(k, heads[hi], tails[ti], init_buf, src_data, sizes[si], &digest, &checks);
                    check_dequeue_case(k, heads[hi], tails[ti], init_buf, sizes[si], &digest, &checks);
                }
            }
        }
    }

    /* 3. Deterministic stateful fuzz across 4 parallel ring buffers (C, ref, rattle-base, rattle-opt) */
    uint64_t rng = 0xDEADBEEFCAFEBABEULL;
    uint32_t fuzz_ks[] = {1, 2, 3, 5, 8, 11};
    for (size_t ki = 0; ki < sizeof(fuzz_ks) / sizeof(fuzz_ks[0]); ki++) {
        uint32_t k = fuzz_ks[ki];
        size_t cap = (size_t)1 << k;
        uint8_t *bc = (uint8_t *)calloc(cap, 1);
        uint8_t *br = (uint8_t *)calloc(cap, 1);
        uint8_t *bb = (uint8_t *)calloc(cap, 1);
        uint8_t *bo = (uint8_t *)calloc(cap, 1);
        ring_buffer_t rb;
        ring_buffer_init(&rb, (char *)bc, cap);
        size_t hr = 0, tr = 0, hb = 0, tb = 0, ho = 0, to = 0;

        uint8_t tmp_in[4096 + 64];
        uint8_t oc[4096 + 64], orf[4096 + 64], ob[4096 + 64], oo[4096 + 64];

        for (int step = 0; step < 2000; step++) {
            uint64_t r = xorshift64(&rng);
            size_t n = (size_t)(r % (cap * 2 + 5));
            if (n > sizeof(tmp_in)) n = sizeof(tmp_in);
            if ((r >> 32) & 1u) {
                for (size_t i = 0; i < n; i++) tmp_in[i] = (uint8_t)(xorshift64(&rng) & 0xFFu);
                ring_buffer_queue_arr(&rb, (const char *)tmp_in, n);
                ref_queue_arr(br, cap, &hr, &tr, tmp_in, n);
                ringbuffer_rattle_queue_arr_base(bb, cap, k, &hb, &tb, tmp_in, n);
                ringbuffer_rattle_queue_arr_opt(bo, cap, k, &ho, &to, tmp_in, n);
            } else {
                memset(oc,  0x5A, n + 4);
                memset(orf, 0x5A, n + 4);
                memset(ob,  0x5A, n + 4);
                memset(oo,  0x5A, n + 4);
                size_t cc = ring_buffer_dequeue_arr(&rb, (char *)oc, n);
                size_t cr = ref_dequeue_arr(br, cap, hr, &tr, orf, n);
                size_t cb = ringbuffer_rattle_dequeue_arr_base(bb, cap, k, hb, &tb, ob, n);
                size_t co = ringbuffer_rattle_dequeue_arr_opt(bo, cap, k, ho, &to, oo, n);
                assert(cc == cr && cb == cr && co == cr);
                assert(memcmp(oc, orf, n + 4) == 0);
                assert(memcmp(ob, orf, n + 4) == 0);
                assert(memcmp(oo, orf, n + 4) == 0);
                digest = fnv1a_u64(digest, cc);
                digest = fnv1a_update(digest, oc, cc);
            }
            assert(rb.head_index == hr && hb == hr && ho == hr);
            assert(rb.tail_index == tr && tb == tr && to == tr);
            assert(memcmp(bc, br, cap) == 0);
            assert(memcmp(bb, br, cap) == 0);
            assert(memcmp(bo, br, cap) == 0);
            checks++;
        }
        free(bc); free(br); free(bb); free(bo);
    }

    printf("PASS test_rattle_ffi: %llu checks, 0 byte differences, digest=0x%016llx\n",
           (unsigned long long)checks, (unsigned long long)digest);
    return 0;
}
