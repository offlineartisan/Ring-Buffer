# Target Sheet: AndersKaloer/Ring-Buffer

## 1. Repository & Upstream Policy

- **Upstream URL:** `https://github.com/AndersKaloer/Ring-Buffer`
- **Fork URL:** `https://github.com/offlineartisan/Ring-Buffer`
- **Base commit inspected:** `8de8fff55a0baee4fef2a1c6a82d258a27c3c0ba` (`upstream/master`)
- **PR base branch:** `master`
- **License & Copyleft Boundary:**
  - Root `LICENSE`: MIT License (`Copyright (c) 2014 Anders Kalør`).
  - `ringbuffer.h`, `ringbuffer.c`, `examples/simple.c`, `examples/tail.c`: MIT (no conflicting per-file headers; no optional copyleft flags or dependencies).
  - Permissive MIT — no copyleft restriction; `rattle-opt` remains local-only and strictly separated from upstream PR branches.
- **AI policy:** None stated in `README.md`, `CONTRIBUTING.md` (absent), or `.github/`.
- **Issue-first policy:** None stated.
- **CI / Workflows:** `.github/workflows/codeql.yml` runs `.github/workflows/codeql-buildscript.sh` (`cd examples && make`), compiling `examples/simple.c` + `../ringbuffer.c` with `gcc -Wall -g -O2 -std=c99`.
- **Formatter / style conventions:**
  - C99 (`-std=c99`), 2-space indentation, K&R braces, `if(cond)` / `for(...)` / `while(...)`, `/* ... */` comments, Doxygen doc comments in `ringbuffer.h`, no trailing whitespace (per PR #15).
  - Integer types: `ring_buffer_size_t` (`typedef size_t ring_buffer_size_t;`), `uint8_t` for boolean/status returns, `char` for byte elements.
  - Macros: `RING_BUFFER_MASK(rb)`, `RING_BUFFER_IS_POWER_OF_TWO(buffer_size)`, `RING_BUFFER_ASSERT(x)`.
  - `extern "C"` guard in `ringbuffer.h` (PR #8).
- **Compiler warning gates:** Upstream uses `-Wall -g -O2 -std=c99`; we enforce `-Wall -Wextra -Wpedantic -std=c99` under both GCC and Clang, plus `-fsanitize=address,undefined`.
- **Work in flight:** 0 open PRs on `AndersKaloer/Ring-Buffer`. Recent merged PRs: `#17` (getchar int fix in `examples/tail.c`), `#16` (`examples/tail.c`), `#15` (remove trailing spaces in `ringbuffer.c`), `#9` (per-instance `buffer_mask` via `ring_buffer_init`). No conflicts with `ringbuffer.c`.

## 2. Intended Execution Environments & Build Matrix

| Target / Preset | Hot-Path Backend | Compiler / Arch | Default FP Contraction | Stack Constraints | Verification Method |
|---|---|---|---|---|---|
| Linux x86-64 default (`examples/Makefile`) | C99 `ringbuffer.c` + libc `memcpy` | GCC 16.2.1 `-O2 -std=c99` / x86-64 | N/A (integer-only) | Embedded-friendly (< 256 B) | **run** (native, pinned CPU-0) |
| Linux x86-64 Clang | C99 `ringbuffer.c` + libc `memcpy` | Clang 23.1.5 `-O2 -std=c99` / x86-64 | N/A (integer-only) | Embedded-friendly (< 256 B) | **run** (native, pinned CPU-0) |
| Linux x86-64 Sanitizers | C99 `ringbuffer.c` | GCC 16.2.1 / Clang 23.1.5 `-fsanitize=address,undefined` | N/A | N/A | **run** (native) |
| ARM64 Linux (64-bit `size_t`) | C99 `ringbuffer.c` + musl `memcpy` | `zig cc -target aarch64-linux-musl -O3 -std=c99` | N/A | Embedded-friendly | **run** (`qemu-aarch64-static`, correctness only) |
| ARM32 Linux (32-bit `size_t` / `long`) | C99 `ringbuffer.c` + musl `memcpy` | `zig cc -target arm-linux-musleabi -O3 -std=c99` | N/A | Embedded-friendly | **run** (`qemu-arm-static`, correctness only) |
| ARM Cortex-M0 freestanding | C99 `ringbuffer.c` (`memcpy` external) | `zig cc -target thumb-freestanding-eabi -mcpu=cortex_m0 -Os -ffreestanding` | N/A | Tiny MCU SRAM | **compiled only** (`nm -u` symbol audit) |

## 3. Configuration Options

| Option | Default | Effect on output | Effect on speed or memory | Upstream tests that build it |
|---|---|---|---|---|
| `NDEBUG` | undefined (`assert` active in `ring_buffer_init`) | None for valid power-of-2 `buf_size` | Elides `RING_BUFFER_ASSERT` in `ring_buffer_init` | `examples/Makefile` builds without `-DNDEBUG` |
| `ring_buffer_size_t` | `size_t` (64-bit on x86-64/aarch64, 32-bit on arm32/thumb) | Index width / max buffer capacity | Register width | Default (`size_t`) |
| Compiler opt level | `-O2` (`examples/Makefile`) | None (exact integer/byte) | Inlining & `memcpy` lowering | `-O2` in `examples/Makefile` |

Default configuration (`-O2 -std=c99`, `NDEBUG` unset, `ring_buffer_size_t = size_t`) is tested and benchmarked first, followed by `-O3`, `-Os`, Clang, and 32-bit `size_t` (arm32).

## 4. Shipped-Build Impact Truth Table

| File / Symbol | Shipped Targets Executing It | Targets Bypassing It |
|---|---|---|
| `ringbuffer.c`: `ring_buffer_queue_arr` | All C/C++ callers of bulk array enqueue across all architectures | Single-byte callers (`ring_buffer_queue`) |
| `ringbuffer.c`: `ring_buffer_dequeue_arr` | All C/C++ callers of bulk array dequeue across all architectures | Single-byte callers (`ring_buffer_dequeue`) |
| `ringbuffer.c`: `ring_buffer_queue`, `ring_buffer_dequeue`, `ring_buffer_peek`, `ring_buffer_init` | Unmodified | N/A |

## 5. Numerical & Cross-Backend API Contract

- **Precision Regime:** **Regime A (Exact integer / byte-for-byte identity, 0 drift).**
- **Two References (`BACKPORT.md` §3):**
  1. **Previous implementation (compatibility oracle):** Unmodified upstream byte-at-a-time loops in `ring_buffer_queue_arr` and `ring_buffer_dequeue_arr` (`upstream/master` `8de8fff5`).
  2. **Independent reference (exact specification):** Mathematical modulo-`2^k` circular buffer semantics over exact integers:
     - `ring_buffer_queue_arr(rb, data, size)` with `buf_size = 2^k`, `mask = 2^k - 1`, `head_0, tail_0 < buf_size`:
       - Writes `data[i]` to `buffer[(head_0 + i) & mask]` for `i = 0 .. size - 1` (so when `size > buf_size`, the last `buf_size` bytes occupy `buffer[0..buf_size-1]` starting at `(head_0 + size) & mask` wrapping modulo `buf_size`).
       - `head_final = (head_0 + size) & mask`.
       - `free_0 = mask - ((head_0 - tail_0) & mask)`.
       - `tail_final = (head_final + 1) & mask` if `size > free_0`, else `tail_0`.
       - Notice: **every byte of the entire backing array `buffer[0..buf_size-1]` (including the sentinel slot), plus `head_index` and `tail_index`, is 100% byte-identical to the byte-at-a-time loop!**
     - `ring_buffer_dequeue_arr(rb, data, len)`:
       - `avail = (head_0 - tail_0) & mask`, `count = min(len, avail)`.
       - Copies `buffer[(tail_0 + i) & mask]` to `data[i]` for `i = 0 .. count - 1`.
       - `tail_final = (tail_0 + count) & mask`, `head_final = head_0`, returns `count`.
       - When `count == 0` (including `len == 0` with `data == NULL`), no memory is dereferenced and `0` is returned.
- **API preconditions preserved:**
  - `buf_size` is a power of two (`>= 1`), `head_index < buf_size`, `tail_index < buf_size`.
  - For bulk `memcpy`, caller input/output array `data` must not overlap `buffer->buffer`.
  - When `size == 0` / `len == 0`, `data` is never passed to `memcpy` (avoids C99 7.21.1p2 UB on `NULL`).

## 6. Stack Frame Budget

Baseline `gcc -Wall -Wextra -Wpedantic -O2/-O3 -std=c99 -fstack-usage -c ringbuffer.c`:

| Function | Baseline `-O2` | Baseline `-O3` | Hard Limit | Warn Threshold |
|---|---:|---:|---:|---:|
| `ring_buffer_init` | 16 B (static) | 16 B (static) | +32 KB | +8 KB |
| `ring_buffer_queue` | 8 B (static) | 8 B (static) | +32 KB | +8 KB |
| `ring_buffer_queue_arr` | 8 B (static) | 8 B (static) | +32 KB (embedded goal: <= 64 B) | +8 KB |
| `ring_buffer_dequeue` | 8 B (static) | 8 B (static) | +32 KB | +8 KB |
| `ring_buffer_dequeue_arr` | 8 B (static) | 8 B (static) | +32 KB (embedded goal: <= 64 B) | +8 KB |
| `ring_buffer_peek` | 8 B (static) | 8 B (static) | +32 KB | +8 KB |

## 7. Role of Rattle on Each Target

- **x86-64 Linux (`rattle-opt` branch only):** Proved `#![total]`, `proved = True`, 0-axiom Rattle crates (`//base:ringbuffer_base`, `//opt:ringbuffer_opt`) reusing `@rattle_dsp_proofs//dsp_core` (`bit_and_two_pow_sub_one`, `fdl_slot_idx`), proving byte-for-byte equivalence of 2-segment bulk copy (enqueue with overwrite-oldest & `size >= buf_size`, and dequeue) against the byte-at-a-time reference loop, exported via `libringbuffer_rattle.so` for direct C FFI parity and reference benchmarking.
- **ARM64 / ARM32 / Cortex-M0 / upstream PR (`perf/ringbuffer-bulk-memcpy` branch):** Pure C99 native-language backport in `ringbuffer.c` with zero Rattle dependencies. Rattle proofs cover the x86-64 Rattle kernels only, never the C patch.
