#!/usr/bin/env bash
# run.sh BUILD SOURCE [PREFIX]
# Builds and runs the tests of the patches. BUILD is a FreeRDP build of SOURCE configured with
# BUILD_TESTING and BUILD_TESTING_INTERNAL, PREFIX has the libraries it uses. The remaining tests
# also run after a failure, so that one run shows everything that is wrong.
set -uo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
build="$1"
source="$2"
prefix="${3:-}"
work="$(mktemp -d "${TMPDIR:-/tmp}/freerdp-tests.XXXXXX")"
trap 'rm -rf "$work"' EXIT
failed=""

check() {
    local name="$1"
    shift
    echo "== $name"
    if "$@"; then
        echo "-- passed: $name"
    else
        echo "-- FAILED: $name"
        failed="$failed  $name"$'\n'
    fi
}

upstream() {
    ctest --test-dir "$build" --output-on-failure --timeout 120 -R "^($1)\$"
}

# The decoder tests come first, those of the encoder last. The client only decodes the desktop, and a
# virtual machine may lack a working encoder: a failure there is shown but does not stop the build.
# On GitHub's Intel runner, FreeRDP 3.35.0 without the patches fails testEncodeAvc444v2Widths.
h264() {
    # its camera test reads the decoded picture as I420
    FREERDP_VT_NV12=0 upstream TestFreeRDPCodecH264 > "$work/h264.log" 2>&1 && return 0
    cat "$work/h264.log"
    grep -E '^\[test[A-Za-z0-9]+\]' "$work/h264.log" | grep -vE ' skipping$| took ' > "$work/h264.txt"
    if [ -s "$work/h264.txt" ] && ! grep -qvE '^\[test(Encode|CameraEncode)' "$work/h264.txt"; then
        echo "Only an encoder test failed: $(tail -1 "$work/h264.txt")"
        return 0
    fi
    return 1
}

# Decodes the clip and compares every frame with FreeRDP 3.35.0 without the patches
sequence() {
    env "$@" "$work/sequence" decode "$here/avc444_clip.bin" > "$work/sequence.log" 2>&1
    grep '^layout' "$work/sequence.log" > "$work/frames.txt"
    if ! diff "$here/avc444_expected.txt" "$work/frames.txt" > "$work/frames.diff"; then
        echo "$(grep -c '^>' "$work/frames.diff") of $(wc -l < "$here/avc444_expected.txt") frames differ"
        head -6 "$work/frames.diff"
        grep -v '^layout' "$work/sequence.log" | tail -15
        return 1
    fi
    echo "$(wc -l < "$work/frames.txt") frames are identical"
}

echo "== Build the tests"
targets=(TestFreeRDPCodec TestPrimitives TestSDLFrameExchange TestRdpgfxWorker)
if [ "$(uname -s)" = Darwin ]; then targets+=(TestSDLClipMac); fi
cmake --build "$build" --target "${targets[@]}" > "$work/build.log" 2>&1 ||
    { grep -E 'error|FAILED' -A5 "$work/build.log" | head -60; exit 1; }
flags=(-O2 -Wno-deprecated-declarations -I"$source/include" -I"$source/winpr/include"
    -I"$build/include" -I"$build/winpr/include" -L"$build/libfreerdp" -L"$build/winpr/libwinpr"
    -lfreerdp3 -lwinpr3 "-Wl,-rpath,$build/libfreerdp" "-Wl,-rpath,$build/winpr/libwinpr")
if [ -n "$prefix" ]; then
    flags+=("-Wl,-rpath,$prefix/lib")
    export DYLD_FALLBACK_LIBRARY_PATH="$prefix/lib"
fi
for name in exact sequence regions memory; do
    "${CC:-cc}" "$here/avc444_$name.c" "${flags[@]}" -o "$work/$name" || exit 1
done

check "Frames handed to the UI, pictures decoded on their own thread" upstream 'TestSDLFrameExchange|TestRdpgfxWorker'
check "Upstream conversion tests" upstream TestPrimitivesYUV
check "Upstream H.264 tests" h264
check "Conversion compared with the generic C code" "$work/exact"
check "Updates cut into pieces" "$work/regions"
check "Decoded clip compared with the unpatched version" sequence
check "Memory while decoding for a long time" "$work/memory" "$here/avc444_large.bin" 2304 1440 3
if [ "$(uname -s)" = Darwin ]; then
    check "Screenshots and files on the clipboard" upstream TestSDLClipMac
    check "The same clip decoded to I420" sequence FREERDP_VT_NV12=0
    check "Memory while decoding to I420" env FREERDP_VT_NV12=0 "$work/memory" "$here/avc444_large.bin" 2304 1440 3
fi

if [ -n "$failed" ]; then
    printf 'Failed:\n%s' "$failed"
    exit 1
fi
echo "All tests passed"
