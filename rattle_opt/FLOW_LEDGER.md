# Flow Ledger: AndersKaloer/Ring-Buffer

## Session Metadata

- **Target repo:** `AndersKaloer/Ring-Buffer` (MIT license, permissive; `rattle-opt` kept local-only, never merged into upstream PR branch)
- **Upstream base commit:** `8de8fff55a0baee4fef2a1c6a82d258a27c3c0ba` (`upstream/master`)
- **Host machine:** Linux x86_64 (`7.3.6-11-omarchy`), AMD Ryzen 9 7900X3D 12-Core Processor
- **Toolchains:** GCC 16.2.1 (`20260810`), Clang 23.1.5, Zig 0.17.1 (`aarch64-linux-musl`, `arm-linux-musleabi`, `thumb-freestanding-eabi`), `qemu-aarch64-static`, `qemu-arm-static`, Bazel 8.4.2
- **Contract:** Regime A — Exact integer / byte-for-byte identity across `buffer[0..buf_size-1]`, `head_index`, `tail_index`, and returned count (`0` byte differences).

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
- Live re-run of `jev_proof_match.py` errored with `failed to locate body for pub fn load_f64x4 in /home/offlineartisan/rattle/proofs/dsp_core/src/lib.rt`; inspected `@rattle_dsp_proofs//dsp_core` directly per `rattlecage/SKILL.md` §2.2.

### Baseline Oracle & Measurements
*(Populated during Steps 2–4 below.)*
