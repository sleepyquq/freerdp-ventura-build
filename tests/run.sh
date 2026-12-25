#!/usr/bin/env bash
# run.sh BUILD SOURCE [PREFIX]
# Builds and runs the tests of the patches in a FreeRDP build configured with BUILD_TESTING=ON.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
build="$1"
source="$2"
prefix="${3:-}"
work="$(mktemp -d "${TMPDIR:-/tmp}/freerdp-tests.XXXXXX")"
trap 'rm -rf "$work"' EXIT

echo "== Upstream and patch tests"
cmake --build "$build" --target TestFreeRDPCodec TestPrimitives TestSDLFrameExchange TestRdpgfxWorker > "$work/build.log" 2>&1 ||
    { grep -E 'error|FAILED' -A5 "$work/build.log" | head -60; exit 1; }
ctest --test-dir "$build" --output-on-failure --timeout 120 \
    -R '^(TestFreeRDPCodecH264|TestPrimitivesYUV|TestSDLFrameExchange|TestRdpgfxWorker)$'

flags=(-O2 -Wno-deprecated-declarations -I"$source/include" -I"$source/winpr/include"
    -I"$build/include" -I"$build/winpr/include" -L"$build/libfreerdp" -L"$build/winpr/libwinpr"
    -lfreerdp3 -lwinpr3 "-Wl,-rpath,$build/libfreerdp" "-Wl,-rpath,$build/winpr/libwinpr")
if [ -n "$prefix" ]; then flags+=("-Wl,-rpath,$prefix/lib"); fi

echo "== Exact AVC444 conversion"
"${CC:-cc}" "$here/avc444_exact.c" "${flags[@]}" -o "$work/exact"
"$work/exact"

echo "== AVC444 sequence"
"${CC:-cc}" "$here/avc444_sequence.c" "${flags[@]}" -o "$work/sequence"
"$work/sequence" encode "$work/clip" > "$work/encode.log" 2>&1 || { tail -20 "$work/encode.log"; exit 1; }
"$work/sequence" decode "$work/clip" > "$work/i420.txt"
if [ "$(uname -s)" = Darwin ]; then
    echo "== The same clip decoded to NV12"
    FREERDP_VT_NV12=1 "$work/sequence" decode "$work/clip" > "$work/nv12.txt"
    cmp <(grep '^layout' "$work/i420.txt") <(grep '^layout' "$work/nv12.txt")
fi
grep -c '^layout' "$work/i420.txt"
