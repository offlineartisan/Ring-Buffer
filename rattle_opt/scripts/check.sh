#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
RO="$ROOT/rattle_opt"
BUILD="$RO/build"
CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"
RATTLE_DSP="${RATTLE_DSP:-${RATTLE_DSP:-$HOME/rattle}}"
EXPECTED_DIGEST="digest=0xe8accbbf8a4ce89b"

mkdir -p "$BUILD"

echo "=== [1/7] Bazel Rattle proofs & shared library ==="
(cd "$RO" && \
  bazel test --override_module=rattle="${RATTLE_DSP:-$HOME/rattle}/rattle" --override_module=rattle_dsp_proofs="${RATTLE_DSP:-$HOME/rattle}/proofs" --disk_cache="$CACHE" --nocache_test_results \
    @rattle_dsp_proofs//dsp_core:dsp_core_test //base/... //opt/... && \
  bazel build --override_module=rattle="${RATTLE_DSP:-$HOME/rattle}/rattle" --override_module=rattle_dsp_proofs="${RATTLE_DSP:-$HOME/rattle}/proofs" --disk_cache="$CACHE" //:ringbuffer_bridge //:libringbuffer_rattle.so)
cp -f "$RO/bazel-bin/libringbuffer_rattle.so" "$BUILD/libringbuffer_rattle.so"
chmod +w "$BUILD/libringbuffer_rattle.so"

echo "=== [2/7] Zero-axiom, zero-duplicate & codegen audit ==="
if grep -rnE '^\s*axiom\b|proved\s*=\s*False|\bunproved\b' "$RO/base" "$RO/opt" "$RO/src" "$RO/proofs" 2>/dev/null; then
  echo "FAIL: axiom or unproved construct found!"
  exit 1
fi
echo "0 axioms / 0 unproved OK"

DUP_OUT="$(python3 "$RATTLE_DSP/docs/dsp/tools/dup_scan.py" --min 2 --extra "$RO")"
echo "$DUP_OUT"
if echo "$DUP_OUT" | grep -q "ringbuffer"; then
  echo "FAIL: duplicate found in dup_scan.py!"
  exit 1
fi

UD2_CNT="$(objdump -d "$BUILD/libringbuffer_rattle.so" | awk '/<.*ring_buffer_.*_arr_opt.*>:/,/^$/' | grep -c '\bud2\b' || true)"
test "$UD2_CNT" -eq 0
echo "ud2 count in opt kernels: $UD2_CNT (OK)"

echo "=== [3/7] Direct C FFI parity (upstream vs native backport vs rattle-base vs rattle-opt) ==="
git -C "$ROOT" show upstream/master:ringbuffer.c > "$BUILD/up_orig.c"
git -C "$ROOT" show perf/ringbuffer-bulk-memcpy:ringbuffer.c > "$BUILD/cand_ringbuffer.c"
git -C "$ROOT" show perf/ringbuffer-bulk-memcpy:tests/test_ringbuffer.c > "$BUILD/cand_test.c"

gcc -O2 -std=c99 -Wall -Wextra -Wpedantic -Werror -I"$ROOT" -I"$RO/include" \
  "$RO/harness/test_rattle_ffi.c" "$BUILD/up_orig.c" \
  -L"$BUILD" -Wl,-rpath,"$BUILD" -lringbuffer_rattle -o "$BUILD/test_ffi_up"
UP_OUT="$("$BUILD/test_ffi_up")"
echo "upstream: $UP_OUT"
echo "$UP_OUT" | grep -q "$EXPECTED_DIGEST"

gcc -O2 -std=c99 -Wall -Wextra -Wpedantic -Werror -I"$ROOT" -I"$RO/include" \
  "$RO/harness/test_rattle_ffi.c" "$BUILD/cand_ringbuffer.c" \
  -L"$BUILD" -Wl,-rpath,"$BUILD" -lringbuffer_rattle -o "$BUILD/test_ffi_cand"
CAND_OUT="$("$BUILD/test_ffi_cand")"
echo "backport: $CAND_OUT"
echo "$CAND_OUT" | grep -q "$EXPECTED_DIGEST"

echo "=== [4/7] Native C99 unit tests & examples (GCC, Clang, ASan+UBSan) ==="
gcc -Wall -Wextra -Wpedantic -Werror -O2 -std=c99 -I"$ROOT" "$BUILD/cand_ringbuffer.c" "$BUILD/cand_test.c" -o "$BUILD/test_gcc_o2"
"$BUILD/test_gcc_o2"
gcc -Wall -Wextra -Wpedantic -Werror -O3 -std=c99 -I"$ROOT" "$BUILD/cand_ringbuffer.c" "$BUILD/cand_test.c" -o "$BUILD/test_gcc_o3"
"$BUILD/test_gcc_o3"
clang -Wall -Wextra -Wpedantic -Werror -O2 -std=c99 -I"$ROOT" "$BUILD/cand_ringbuffer.c" "$BUILD/cand_test.c" -o "$BUILD/test_clang_o2"
"$BUILD/test_clang_o2"
gcc -Wall -Wextra -Wpedantic -Werror -O1 -g -std=c99 -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$ROOT" "$BUILD/cand_ringbuffer.c" "$BUILD/cand_test.c" -o "$BUILD/test_gcc_san"
"$BUILD/test_gcc_san"
clang -Wall -Wextra -Wpedantic -Werror -O1 -g -std=c99 -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$ROOT" "$BUILD/cand_ringbuffer.c" "$BUILD/cand_test.c" -o "$BUILD/test_clang_san"
"$BUILD/test_clang_san"

gcc -Wall -Wextra -O2 -std=c99 -I"$ROOT" "$BUILD/cand_ringbuffer.c" "$ROOT/examples/simple.c" -o "$BUILD/simple"
gcc -Wall -Wextra -O2 -std=c99 -I"$ROOT" "$BUILD/cand_ringbuffer.c" "$ROOT/examples/tail.c" -o "$BUILD/tail"
"$BUILD/simple" > /dev/null
test "$(printf 'JIHGFEDCBA9876543210' | "$BUILD/tail")" = "EDCBA9876543210"
echo "Examples OK"

echo "=== [5/7] Stack frame budget check (-fstack-usage) ==="
gcc -O2 -std=c99 -I"$ROOT" -fstack-usage -c "$BUILD/cand_ringbuffer.c" -o "$BUILD/cand_o2.o"
cat "$BUILD/cand_o2.su"
awk '{ if ($2 > 8192) { print "FAIL: stack frame > 8KB: " $0; exit 1 } }' "$BUILD/cand_o2.su"

echo "=== [6/7] Cross-arch emulation (aarch64 & arm32 via zig cc + qemu) ==="
zig cc -target aarch64-linux-musl -O3 -std=c99 -Wall -Wextra -Wpedantic -Werror \
  -I"$ROOT" "$BUILD/cand_ringbuffer.c" "$BUILD/cand_test.c" -o "$BUILD/test_aarch64"
qemu-aarch64-static "$BUILD/test_aarch64"
zig cc -target arm-linux-musleabi -O3 -std=c99 -Wall -Wextra -Wpedantic -Werror \
  -I"$ROOT" "$BUILD/cand_ringbuffer.c" "$BUILD/cand_test.c" -o "$BUILD/test_arm32"
qemu-arm-static "$BUILD/test_arm32"

echo "=== [7/7] Zero-leakage audit on perf/ringbuffer-bulk-memcpy ==="
if git -C "$ROOT" ls-tree -r --name-only perf/ringbuffer-bulk-memcpy | grep -qiE 'rattle_opt|\.rt$|\.antt$|bazel'; then
  echo "FAIL: rattle leakage detected on perf/ringbuffer-bulk-memcpy!"
  exit 1
fi
echo "Zero-leakage check OK"

(cd "$RO" && bazel shutdown)
echo "ALL CHECKS PASSED (exit 0)."
