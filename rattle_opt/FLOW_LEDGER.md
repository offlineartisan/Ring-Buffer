# Flow Ledger: AndersKaloer/Ring-Buffer

## Session Metadata

- **Target repo:** `AndersKaloer/Ring-Buffer` (MIT license, permissive; `rattle-opt` kept local-only, never merged into upstream PR branch)
- **Upstream base commit:** `8de8fff55a0baee4fef2a1c6a82d258a27c3c0ba` (`upstream/master`)
- **Clean PR topic branch:** `perf/ringbuffer-bulk-memcpy` (`d52e2bebd81bd923392635c3fa4529a158ed5b4a`)
- **Host machine:** Linux x86_64 (`7.3.6-11-omarchy`), AMD Ryzen 9 7900X3D 12-Core Processor
- **Toolchains:** GCC 16.2.1 (`20260810`), Clang 23.1.5, Zig 0.17.1 (`aarch64-linux-musl`, `arm-linux-musleabi`), `qemu-aarch64-static`, `qemu-arm-static`, Bazel 8.4.2
- **Contract:** Regime A — Exact integer / byte-for-byte identity across the entire backing array `buffer[0..buf_size-1]` (including sentinel slot), `head_index`, `tail_index`, and returned count (`0` byte differences).

## Step 1: Project Rules, Oracle & Baseline

### Project Rules Audit (`rattlecage-pr` §1)
1. **Effective license:** MIT (`LICENSE` at repo root; no conflicting per-file headers; no copyleft flags). `rattle-opt` stays local-only and never leaks into PR branches.
2. **AI policy:** None stated in `README.md` or `.github/`.
3. **Issue-first / go-ahead rule:** None stated.
4. **Base branch & template:** `master`; no PR template present.
5. **Required tests / checks / hardware:** `.github/workflows/codeql.yml` runs `cd examples && make` (`gcc -Wall -g -O2 -std=c99`). No changelog or hardware-log requirement.
6. **Open / recently merged PRs:** 0 open PRs. Recent merges `#15`–`#17` touch `examples/tail.c`, `README.md`, and trailing whitespace in `ringbuffer.c`; no overlap or conflict.

### Jev Proof Match
- Scout dossier Jev match: `fam=waitfree_ring_schedule (0.99)`, `cov=1.46`, `head=2.51`, matching `//dsp_core: bit_and_two_pow_sub_one`, `//dsp_core: fdl_slot_idx`, `//dsp_core: fdl_advance_idx`, `//dsp_core: WaitFreeSlot`.
- Live re-run of `jev_proof_match.py` errored on an unrelated `dsp_core` symbol (`load_f64x4`); inspected `@rattle_dsp_proofs//dsp_core` directly per `rattlecage/SKILL.md` §2.2 and reused `fdl_slot`, `fdl_advance`, `fdl_slot_idx`, `fdl_slot_lt`, `fdl_advance_age_shift`, and `bit_and_two_pow_sub_one`.

### Frozen Oracle Digest
- Harness: `rattle_opt/harness/test_rattle_ffi.c` (36,252 checks: exhaustive sweep over `cap ∈ {1, 2, 4, 8, 16}` for all `(head, tail, size ≤ 2*cap+3)`, large boundary sweep over `cap ∈ {64, 256, 1024, 4096}`, and 12,000-step stateful PRNG fuzz across `cap ∈ {2, 4, 8, 32, 256, 2048}`).
- Frozen FNV-1a digest (unmodified `upstream/master` == independent reference == `rattle-base` == `rattle-opt` == `native-backport`): **`0xe8accbbf8a4ce89b`**, **0 byte differences**.

## Step 2 & 3: Proved Rattle Crates & Direct C FFI (`stage: rattle-base` & `rattle-opt`)

### Proved Crates
| Crate | Flags | Axioms | `dsp_core` Reuse | Status |
|---|---|---:|---|---|
| `@rattle_dsp_proofs//dsp_core:dsp_core_test` | `#![total]`, `proved = True` | 0 | Shared library | PASSED |
| `//base:ringbuffer_base_test` | `#![total]`, `proved = True` | 0 | `fdl_slot`, `fdl_advance`, `fdl_slot_idx`, `bit_and_two_pow_sub_one` | PASSED |
| `//opt:ringbuffer_opt_test` | `#![total]`, `proved = True` | 0 | `fdl_slot`, `fdl_advance`, `fdl_slot_lt`, `fdl_advance_age_shift`, `bit_and_two_pow_sub_one` | PASSED |
| `//:ringbuffer_bridge` + `//:libringbuffer_rattle.so` | `proved = True`, `o3 = True`, `whole_program = True` | 0 | Via `base` & `opt` | BUILT |

- **Duplication audit (`dup_scan.py --min 2 --extra rattle_opt`):** 0 duplicates.
- **Codegen audit (`objdump -d build/libringbuffer_rattle.so`):** `0` `ud2` traps in `ring_buffer_queue_arr_opt` / `ring_buffer_dequeue_arr_opt`.
- **Rattle planted-bug checks:**
  1. Corrupt overwrite-oldest tail advance `(new_head + 1) & mask` -> `new_head` in `ring_buffer_queue_arr_opt`: **REJECTED** by Rattle prover.
  2. Corrupt wrap tail advance `(tail + count) & mask` -> `(tail + first) & mask` in `ring_buffer_dequeue_arr_opt`: **REJECTED** by Rattle prover.

### Optimization Triage (`BACKPORT.md` §1)
- **Bucket A (backported to native C99 `ringbuffer.c`):**
  - Replace per-byte loops in `ring_buffer_queue_arr` and `ring_buffer_dequeue_arr` with 1–2 contiguous `memcpy` segments using `buf_size = mask + 1` and `& mask` index wraparound.
  - Closed-form overwrite-oldest tail update (`if (size > free_slots) tail = (new_head + 1) & mask`) and `size > buf_size` skip (`data += size - buf_size; copy_size = buf_size; write_idx = new_head`), preserving 100% byte-for-byte backing array identity.
  - Early `size == 0` / `count == 0` guard avoiding C99 7.21.1p2 `memcpy(ptr, NULL, 0)` UB.
- **Bucket B (Rattle-only):**
  - Machine-checked functional refinement / panic-freedom proof verdicts over x86-64 Linux Rattle kernels.

## Step 4: Native-Language Backport, Verification & Benchmarks

### Multi-Target Verification Matrix
| Target | Compiler / Flags | Method | Result |
|---|---|---|---|
| x86-64 Linux (default) | GCC 16.2.1 `-Wall -Wextra -Wpedantic -Werror -O2 -std=c99` | **run** | PASS (`tests/test_ringbuffer.c`, `examples/simple`, `examples/tail`) |
| x86-64 Linux (`-O3`, `-Os`) | GCC 16.2.1 `-Wall -Wextra -Wpedantic -Werror -O3/-Os -std=c99` | **run** | PASS |
| x86-64 Linux Clang | Clang 23.1.5 `-Wall -Wextra -Wpedantic -Werror -O2/-O3 -std=c99` | **run** | PASS |
| x86-64 Linux Sanitizers | GCC 16.2.1 & Clang 23.1.5 `-fsanitize=address,undefined -O1 -g` | **run** | PASS (0 ASan/UBSan findings) |
| x86-64 Linux Direct FFI Parity | GCC 16.2.1 `-O2 -std=c99` vs `libringbuffer_rattle.so` | **run** | PASS (36,252 checks, 0 byte diffs, `digest=0xe8accbbf8a4ce89b`) |
| ARM64 Linux (`aarch64`) | `zig cc -target aarch64-linux-musl -O3 -std=c99 -Wall -Wextra -Wpedantic -Werror` | **run** (`qemu-aarch64-static`, correctness only) | PASS |
| ARM32 Linux (`arm32`, 32-bit `size_t`) | `zig cc -target arm-linux-musleabi -O3 -std=c99 -Wall -Wextra -Wpedantic -Werror` | **run** (`qemu-arm-static`, correctness only) | PASS |
| Real ARM / macOS hardware | N/A (not linked in sub-agent run) | **not tested** | No ARM timing claims made |

### Native Planted-Bug Checks (`tests/test_ringbuffer.c`)
All 6 mutations went **RED** and were restored clean:
1. Queue wrap split corrupted (`second = 0`) -> RED
2. Overwrite-oldest tail advance corrupted (`tail = new_head`) -> RED
3. `size > buf_size` write index corrupted (`write_idx = head`) -> RED
4. Queue head advance corrupted (`head = (head + copy_size) & mask`) -> RED
5. Dequeue wrap split corrupted (`second = 0`) -> RED
6. Dequeue tail advance corrupted (`tail = (tail + first) & mask`) -> RED

### Complete Cost (`BACKPORT.md` §4)
- **Linked code size (`size` on minimal program calling `init` + `queue_arr` + `dequeue_arr`):**
  - `ringbuffer.o` (GCC 16.2.1 `-O2`): `877 B` -> `1,122 B` text (`+245 B`)
  - Minimal linked x86-64 (`-O2`): `2,522 B` -> `2,870 B` text (`+348 B`)
  - Minimal linked x86-64 (`-Os`): `2,304 B` -> `2,404 B` text (`+100 B`)
  - Minimal linked arm32 musl (`zig cc -Os`): `2,452 B` -> `2,544 B` text (`+92 B`)
- **Runtime helpers (`nm -u ringbuffer.o`):** adds only standard C `memcpy` (`U memcpy`); zero new libgcc helpers.
- **Stack frames (`gcc -O2/-O3 -std=c99 -fstack-usage`):**
  - `ring_buffer_queue_arr`: `8 B` -> `48 B` static (`+40 B`)
  - `ring_buffer_dequeue_arr`: `8 B` -> `64 B` static (`+56 B`)
  - All other functions unchanged (`8 B`–`16 B`); well below 8 KB warn / 32 KB hard limit.
- **Maintenance:** `ringbuffer.c` `+58 / -17` lines (net `+41` lines), zero new public macros/options, pure C99; `tests/test_ringbuffer.c` `266` lines.

### Pinned CPU-0 Multi-Arm Benchmarks (`taskset -c 0`, 25 rounds median after warm-up, cap = 4096 B)
Host: Linux x86_64, AMD Ryzen 9 7900X3D 12-Core Processor.

#### Default Configuration: GCC 16.2.1 `-O2 -std=c99` (matches `examples/Makefile`)
| Workload (cap = 4096 B) | `upstream-shipped` (ns) | `native-backport` (ns) | Speedup vs shipped | `rattle-base` FFI (ns) | `rattle-opt` FFI (ns) |
|---|---:|---:|---:|---:|---:|
| `queue_arr + dequeue_arr` N=1 | 2.5 | 7.2 | 0.34x (loss) | 25.5 | 24.0 |
| `queue_arr + dequeue_arr` N=4 | 5.9 | 6.6 | 0.89x (loss) | 25.2 | 24.6 |
| `queue_arr + dequeue_arr` N=8 | 10.9 | 6.6 | **1.65x** | 31.0 | 24.6 |
| `queue_arr + dequeue_arr` N=16 | 20.2 | 6.3 | **3.23x** | 45.2 | 24.4 |
| `queue_arr + dequeue_arr` N=64 | 79.9 | 12.7 | **6.29x** | 129.3 | 25.3 |
| `queue_arr + dequeue_arr` N=256 | 319.5 | 10.3 | **31.16x** | 470.6 | 27.5 |
| `queue_arr + dequeue_arr` N=1024 | 1290.9 | 22.3 | **57.77x** | 1842.2 | 39.2 |
| `queue_arr + dequeue_arr` N=2048 | 2573.0 | 37.0 | **69.51x** | 3776.3 | 52.8 |
| `queue_arr` overwrite N=4096 | 3170.2 | 47.3 | **66.97x** | 9214.7 | 73.2 |
| `queue_arr` overwrite N=8192 | 7061.7 | 31.5 | **224.15x** | 17057.4 | 73.9 |

#### Clang 23.1.5 `-O2 -std=c99`
| Workload (cap = 4096 B) | `upstream-shipped` (ns) | `native-backport` (ns) | Speedup vs shipped | `rattle-base` FFI (ns) | `rattle-opt` FFI (ns) |
|---|---:|---:|---:|---:|---:|
| `queue_arr + dequeue_arr` N=1 | 5.1 | 12.2 | 0.42x (loss) | 31.4 | 23.9 |
| `queue_arr + dequeue_arr` N=4 | 5.8 | 8.7 | 0.67x (loss) | 44.3 | 22.8 |
| `queue_arr + dequeue_arr` N=8 | 10.2 | 7.4 | **1.37x** | 46.5 | 36.3 |
| `queue_arr + dequeue_arr` N=16 | 34.5 | 7.8 | **4.41x** | 61.7 | 45.4 |
| `queue_arr + dequeue_arr` N=64 | 139.3 | 12.4 | **11.23x** | 193.6 | 43.1 |
| `queue_arr + dequeue_arr` N=256 | 561.3 | 15.0 | **37.32x** | 677.5 | 48.2 |
| `queue_arr + dequeue_arr` N=1024 | 2119.6 | 35.5 | **59.68x** | 2412.1 | 35.6 |
| `queue_arr + dequeue_arr` N=2048 | 2414.7 | 59.9 | **40.30x** | 4866.2 | 87.1 |
| `queue_arr` overwrite N=4096 | 5734.3 | 48.8 | **117.48x** | 8534.9 | 74.2 |
| `queue_arr` overwrite N=8192 | 10061.8 | 33.0 | **304.61x** | 14791.1 | 75.8 |

#### GCC 16.2.1 `-O3 -std=c99`
| Workload (cap = 4096 B) | `upstream-shipped` (ns) | `native-backport` (ns) | Speedup vs shipped | `rattle-base` FFI (ns) | `rattle-opt` FFI (ns) |
|---|---:|---:|---:|---:|---:|
| `queue_arr + dequeue_arr` N=1 | 4.9 | 10.8 | 0.45x (loss) | 35.5 | 41.8 |
| `queue_arr + dequeue_arr` N=4 | 10.2 | 11.4 | 0.90x (loss) | 44.9 | 41.1 |
| `queue_arr + dequeue_arr` N=8 | 18.5 | 11.3 | **1.63x** | 54.9 | 40.4 |
| `queue_arr + dequeue_arr` N=16 | 33.4 | 10.4 | **3.20x** | 69.4 | 41.5 |
| `queue_arr + dequeue_arr` N=64 | 92.7 | 9.6 | **9.63x** | 152.0 | 23.2 |
| `queue_arr + dequeue_arr` N=256 | 338.1 | 11.7 | **28.81x** | 503.3 | 26.6 |
| `queue_arr + dequeue_arr` N=1024 | 1290.2 | 25.5 | **50.57x** | 1910.3 | 39.7 |
| `queue_arr + dequeue_arr` N=2048 | 3724.8 | 57.5 | **64.74x** | 4330.0 | 52.9 |
| `queue_arr` overwrite N=4096 | 3360.1 | 40.0 | **84.03x** | 7191.6 | 39.5 |
| `queue_arr` overwrite N=8192 | 8374.7 | 50.3 | **166.38x** | 17676.7 | 39.5 |

**Gap & regression analysis:**
- On `N <= 4` (`N=1`: 2.5 -> 7.2 ns, `N=4`: 5.9 -> 6.6 ns on GCC `-O2`), `memcpy` call setup costs ~4–5 ns more than the byte loop. Single-byte callers already have `ring_buffer_queue` / `ring_buffer_dequeue` (unmodified); bulk transfers `N >= 8` win `1.65x` to `224x` on GCC `-O2` (`1.37x` to `304x` on Clang `-O2`).
- `native-backport` outperforms `rattle-opt` FFI on small/medium chunks because `native-backport` avoids the shared-library PLT + `#[inline(never)]` + slice validation overhead of `libringbuffer_rattle.so`; at `N=4096` (`-O3`), both converge (`40.0 ns` vs `39.5 ns`, 98.7% capture).
