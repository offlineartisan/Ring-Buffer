> **AI disclosure:** AI agents wrote this patch, its tests and this description, working under my direction.

Callers transferring multi-byte buffers with `ring_buffer_queue_arr` and `ring_buffer_dequeue_arr` get bulk `memcpy` throughput instead of per-byte loops. With GCC 16.2.1 (`-O2 -std=c99`, matching `examples/Makefile`) on x86-64 Linux, round-trip `queue_arr` + `dequeue_arr` drops from 79.9 ns to 12.7 ns at 64 bytes (6.29x) and from 1290.9 ns to 22.3 ns at 1024 bytes (57.77x).

## What users get

Benchmarks ran on a pinned CPU core (`taskset -c 0`) on Linux x86-64 (AMD Ryzen 9 7900X3D). Each row reports the median of 25 rounds after warm-up on a 4096-byte ring buffer with wrap-crossing initial offsets.

### Default configuration (`gcc -O2 -std=c99`, GCC 16.2.1)

| Workload (cap = 4096 B) | Before (ns) | After (ns) | Speedup |
|---|---:|---:|---:|
| `queue_arr + dequeue_arr`, N = 1 | 2.5 | 7.2 | 0.34x (slower) |
| `queue_arr + dequeue_arr`, N = 4 | 5.9 | 6.6 | 0.89x (slower) |
| `queue_arr + dequeue_arr`, N = 8 | 10.9 | 6.6 | 1.65x |
| `queue_arr + dequeue_arr`, N = 16 | 20.2 | 6.3 | 3.23x |
| `queue_arr + dequeue_arr`, N = 64 | 79.9 | 12.7 | 6.29x |
| `queue_arr + dequeue_arr`, N = 256 | 319.5 | 10.3 | 31.16x |
| `queue_arr + dequeue_arr`, N = 1024 | 1290.9 | 22.3 | 57.77x |
| `queue_arr + dequeue_arr`, N = 2048 | 2573.0 | 37.0 | 69.51x |
| `queue_arr` overwrite, N = 4096 | 3170.2 | 47.3 | 66.97x |
| `queue_arr` overwrite, N = 8192 | 7061.7 | 31.5 | 224.15x |

### Alternate compiler and flags

| Workload (cap = 4096 B) | Clang 23.1.5 `-O2` Before -> After | GCC 16.2.1 `-O3` Before -> After |
|---|---|---|
| `queue_arr + dequeue_arr`, N = 1 | 5.1 -> 12.2 ns (0.42x) | 4.9 -> 10.8 ns (0.45x) |
| `queue_arr + dequeue_arr`, N = 4 | 5.8 -> 8.7 ns (0.67x) | 10.2 -> 11.4 ns (0.90x) |
| `queue_arr + dequeue_arr`, N = 8 | 10.2 -> 7.4 ns (1.37x) | 18.5 -> 11.3 ns (1.63x) |
| `queue_arr + dequeue_arr`, N = 64 | 139.3 -> 12.4 ns (11.23x) | 92.7 -> 9.6 ns (9.63x) |
| `queue_arr + dequeue_arr`, N = 1024 | 2119.6 -> 35.5 ns (59.68x) | 1290.2 -> 25.5 ns (50.57x) |
| `queue_arr` overwrite, N = 8192 | 10061.8 -> 33.0 ns (304.61x) | 8374.7 -> 50.3 ns (166.38x) |

### Trade-offs and who sees no change

- **Small chunks (N <= 4):** `ring_buffer_queue_arr` and `ring_buffer_dequeue_arr` at 1 to 4 bytes pay about 1 to 5 ns of `memcpy` call setup overhead over the byte loop. Single-byte callers using `ring_buffer_queue` and `ring_buffer_dequeue` see no change.
- **Unchanged functions:** `ring_buffer_init`, `ring_buffer_queue`, `ring_buffer_dequeue`, `ring_buffer_peek`, `ring_buffer_is_empty`, `ring_buffer_is_full`, and `ring_buffer_num_items` stay untouched.
- **Complete cost:**
  - Linked text size (`size` on a minimal program calling `ring_buffer_init`, `ring_buffer_queue_arr`, and `ring_buffer_dequeue_arr`): x86-64 GCC `-O2` grows from 2522 B to 2870 B (+348 B), x86-64 GCC `-Os` grows from 2304 B to 2404 B (+100 B), and arm32 musl `zig cc -Os` grows from 2452 B to 2544 B (+92 B).
  - Runtime helpers (`nm -u ringbuffer.o`): adds only standard C `memcpy` (no libgcc helpers).
  - Stack frames (`gcc -O2 -std=c99 -fstack-usage`): `ring_buffer_queue_arr` grows from 8 B to 48 B static (+40 B), and `ring_buffer_dequeue_arr` grows from 8 B to 64 B static (+56 B).
  - Maintenance: +58 / -17 lines in `ringbuffer.c` and 266 lines of C99 tests in `tests/test_ringbuffer.c`.

## What changed

- `ringbuffer.c`:
  - Include `<string.h>` for `memcpy`.
  - Rewrite `ring_buffer_queue_arr` (called by `examples/simple.c` and bulk-write callers) to compute `buf_size = mask + 1`. When `size > free_slots`, it sets `tail_index = (new_head + 1) & mask`. When `size > buf_size`, it skips overwritten leading bytes and copies the last `buf_size` bytes in 1 or 2 `memcpy` calls. It returns early when `size == 0` so `memcpy` never receives a null pointer.
  - Rewrite `ring_buffer_dequeue_arr` (called by `examples/simple.c` and bulk-read callers) to copy `min(len, ring_buffer_num_items(buffer))` bytes in 1 or 2 `memcpy` calls and update `tail_index = (tail + count) & mask`. It returns early when `count == 0`.
- `tests/test_ringbuffer.c`:
  - Add a standalone C99 suite comparing `ring_buffer_queue_arr` and `ring_buffer_dequeue_arr` against the byte-at-a-time reference. It covers exhaustive small capacities (`1, 2, 4, 8, 16`), larger boundaries (`64, 256, 1024, 4096`), `NULL` zero-length calls, and 30,000 stateful fuzz steps.

## Testing

> **Parity scope:** "byte-for-byte identical" and similar wording here means our tests found no differences on x86-64 Linux (native) and ARM64/ARM32 Linux (QEMU user-mode emulation), with the compilers and flags we used. We have not tested other architectures.

Tests compared every byte of `buffer[0..buf_size-1]` (including the sentinel slot), `head_index`, `tail_index`, and output buffers (including untouched trailing bytes) against the previous byte-at-a-time code. They found 0 differences.

| Target / Configuration | Status | Verification |
|---|---|---|
| x86-64 Linux, GCC 16.2.1 `-O2/-O3/-Os -std=c99 -Wall -Wextra -Wpedantic -Werror` | **run** | `tests/test_ringbuffer.c`, `examples/simple`, `examples/tail` pass |
| x86-64 Linux, Clang 23.1.5 `-O2/-O3 -std=c99 -Wall -Wextra -Wpedantic -Werror` | **run** | `tests/test_ringbuffer.c` passes |
| x86-64 Linux, ASan + UBSan (GCC 16.2.1 and Clang 23.1.5) | **run** | `tests/test_ringbuffer.c` passes with 0 findings |
| ARM64 Linux (`zig cc -target aarch64-linux-musl -O3 -std=c99 -Wall -Wextra -Wpedantic -Werror`) | **run** | `tests/test_ringbuffer.c` passes under `qemu-aarch64-static` (correctness only) |
| ARM32 Linux (`zig cc -target arm-linux-musleabi -O3 -std=c99 -Wall -Wextra -Wpedantic -Werror`, 32-bit `size_t`) | **run** | `tests/test_ringbuffer.c` passes under `qemu-arm-static` (correctness only) |
| Real ARM / macOS / MCU hardware | **not tested** | No ARM timing claims made |

Commands to rerun locally:

```sh
gcc -Wall -Wextra -Wpedantic -Werror -O2 -std=c99 -I. ringbuffer.c tests/test_ringbuffer.c -o test_ringbuffer && ./test_ringbuffer
gcc -Wall -Wextra -Wpedantic -Werror -O1 -g -std=c99 -fsanitize=address,undefined -I. ringbuffer.c tests/test_ringbuffer.c -o test_san && ./test_san
make -C examples simple tail && ./examples/simple > /dev/null && printf 'JIHGFEDCBA9876543210' | ./examples/tail
```

## Proof

> **Proof scope:** the proofs cover our separate Rattle kernels, not this patch.

Separate `#![total]` Rattle kernels (`ring_buffer_queue_arr_opt` and `ring_buffer_dequeue_arr_opt`) prove that the 2-segment bulk copy (including overwrite-oldest and `size > cap` wraparound) matches the byte-at-a-time model (`ring_buffer_queue_arr_base` and `ring_buffer_dequeue_arr_base`) byte for byte with 0 axioms. Run:

```sh
bazel test @rattle_dsp_proofs//dsp_core:dsp_core_test //base/... //opt/...
```

The separate Rattle proof branch is kept locally and is not published as part of this PR.
