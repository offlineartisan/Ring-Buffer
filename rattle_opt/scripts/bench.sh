#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
RO="$ROOT/rattle_opt"
BUILD="$RO/build"
mkdir -p "$BUILD"
CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"

if [ ! -f "$BUILD/libringbuffer_rattle.so" ]; then
  (cd "$RO" && bazel build --disk_cache="$CACHE" //:libringbuffer_rattle.so)
  cp -f "$RO/bazel-bin/libringbuffer_rattle.so" "$BUILD/libringbuffer_rattle.so"
  chmod +w "$BUILD/libringbuffer_rattle.so"
fi

# Extract upstream baseline and native backport sources via git show (read-only)
git -C "$ROOT" show upstream/master:ringbuffer.c \
  | sed -e 's/ring_buffer_init/up_ring_buffer_init/g' \
        -e 's/ring_buffer_queue_arr/up_ring_buffer_queue_arr/g' \
        -e 's/ring_buffer_queue(/up_ring_buffer_queue(/g' \
        -e 's/ring_buffer_dequeue_arr/up_ring_buffer_dequeue_arr/g' \
        -e 's/ring_buffer_dequeue(/up_ring_buffer_dequeue(/g' \
        -e 's/ring_buffer_peek/up_ring_buffer_peek/g' \
        -e '/^extern inline /d' \
  > "$BUILD/up_ringbuffer.c"

git -C "$ROOT" show perf/ringbuffer-bulk-memcpy:ringbuffer.c > "$BUILD/cand_ringbuffer.c"

run_bench() {
  local label="$1"
  local cc="$2"
  local flags="$3"
  local out="$BUILD/bench_${label}"
  echo "=== $label ($cc $flags) on pinned CPU-0 ==="
  $cc $flags -I"$ROOT" -I"$RO/include" \
    "$RO/harness/bench_rattle_ffi.c" "$BUILD/cand_ringbuffer.c" "$BUILD/up_ringbuffer.c" \
    -L"$BUILD" -Wl,-rpath,"$BUILD" -lringbuffer_rattle \
    -o "$out"
  taskset -c 0 "$out"
  echo ""
}

run_bench "gcc_o2"   "gcc"   "-O2 -std=c99"
run_bench "clang_o2" "clang" "-O2 -std=c99"
run_bench "gcc_o3"   "gcc"   "-O3 -std=c99"
