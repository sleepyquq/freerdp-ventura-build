#!/usr/bin/env bash
set -euo pipefail
upstream="$(cd "$1" && pwd)"
dist="$2"
variant="${3:-candidate}"
archive="FreeRDP-3.35.0-macos13-x86_64-$variant.tar.gz"
cache="$upstream/build-macos/build/freerdp/CMakeCache.txt"
app="$upstream/build-macos/install/MacFreeRDP.app"
test -f "$cache"
for setting in WITH_RDPEUDP WITH_APPLE_VIDEOTOOLBOX WITH_CLIENT_SDL3; do
    grep -E "^$setting:BOOL=ON$" "$cache"
done
grep -E '^CMAKE_OSX_DEPLOYMENT_TARGET:[^=]+=13(\.0)?$' "$cache"
client="$(find "$app/Contents/MacOS" -maxdepth 1 -type f -name 'sdl*freerdp*' -print -quit)"
test -n "$client"
test "$(lipo -archs "$client")" = x86_64
mkdir -p "$dist"
dist="$(cd "$dist" && pwd)"
stage="$(mktemp -d "${TMPDIR:-/tmp}/freerdp-package.XXXXXX")"
trap 'rm -rf "$stage"' EXIT
cp -R "$app" "$stage/FreeRDP.app"
client="$stage/FreeRDP.app/Contents/MacOS/$(basename "$client")"

# Validate every shipped Mach-O, not just the main executable.
while IFS= read -r -d '' item; do
    if ! file -b "$item" | grep -q 'Mach-O'; then continue; fi
    test "$(lipo -archs "$item")" = x86_64
    minos="$(otool -l "$item" | awk '/cmd LC_BUILD_VERSION/{build=1} build && $1=="minos" && !seen{print $2;seen=1} /cmd LC_VERSION_MIN_MACOSX/{legacy=1} legacy && $1=="version" && !seen{print $2;seen=1}')"
    test -n "$minos"
    python3 - "$minos" "$item" <<'PY'
import sys
version = tuple(int(n) for n in sys.argv[1].split("."))
if version + (0,) * (3 - len(version)) > (13, 0, 0):
    raise SystemExit(f"Minimum OS too new: {sys.argv[2]} {sys.argv[1]}")
PY
    if otool -L "$item" | tail -n +2 | grep -E '^[[:space:]]+/(opt|usr/local|Users)/'; then
        echo "Unexpected host dependency: $item" >&2
        exit 1
    fi
    codesign --force --sign - "$item"
done < <(find "$stage/FreeRDP.app/Contents" -type f -print0)

plist="$stage/FreeRDP.app/Contents/Info.plist"
plutil -create xml1 "$plist"
plutil -insert CFBundleIdentifier -string org.localbuild.freerdp.ventura "$plist"
plutil -insert CFBundleExecutable -string "$(basename "$client")" "$plist"
plutil -insert CFBundlePackageType -string APPL "$plist"
plutil -insert CFBundleName -string FreeRDP "$plist"
plutil -insert CFBundleVersion -string 3.35.0 "$plist"
plutil -insert NSCameraUsageDescription -string "Redirect your camera to the remote desktop when enabled." "$plist"
plutil -insert NSMicrophoneUsageDescription -string "Redirect your microphone to the remote desktop when enabled." "$plist"
codesign --force --sign - "$stage/FreeRDP.app"
codesign --verify --strict "$stage/FreeRDP.app"

# Checks for the Mac that will use this, against the libraries shipped here
frameworks="$stage/FreeRDP.app/Contents/Frameworks"
build="$upstream/build-macos/build/freerdp"
mkdir "$stage/verify"
for name in sequence regions memory; do
    cc -O2 -arch x86_64 -mmacosx-version-min=13.0 -Wno-deprecated-declarations "tests/avc444_$name.c" \
        -I"$upstream/include" -I"$upstream/winpr/include" -I"$build/include" -I"$build/winpr/include" \
        "$(ls "$frameworks"/libfreerdp3*.dylib | head -1)" "$(ls "$frameworks"/libwinpr3*.dylib | head -1)" \
        -Wl,-rpath,@loader_path/../FreeRDP.app/Contents/Frameworks -o "$stage/verify/avc444_$name"
    codesign --force --sign - "$stage/verify/avc444_$name"
done
cp tests/avc444_clip.bin tests/avc444_large.bin tests/avc444_expected.txt tests/verify-mac.sh "$stage/verify/"
bash "$stage/verify/verify-mac.sh"

"$client" /buildconfig > "$stage/buildconfig.txt" 2>&1
grep -Ei 'WITH_RDPEUDP=(ON|TRUE|1)' "$stage/buildconfig.txt"
grep -Ei 'WITH_APPLE_VIDEOTOOLBOX=(ON|TRUE|1)' "$stage/buildconfig.txt"
"$client" /help > "$stage/help.txt" 2>&1 || true
grep -q 'scale-desktop' "$stage/help.txt"
grep -q 'multitransport' "$stage/help.txt"
grep -q 'rdpecam' "$stage/help.txt"
cp "$cache" "$stage/cmake-cache.txt"

# Those of the dependencies were collected when they were built
bash scripts/collect-notices.sh "$stage" "$upstream"
cp -R "$upstream/build-macos/notices/licenses/." "$stage/licenses/"
cat "$upstream/build-macos/notices/source-revisions.txt" >> "$stage/source-revisions.txt"
cat > "$stage/README.txt" <<EOF
FreeRDP 3.35.0 SDL3 for Intel macOS 13+, $variant build
FreeRDP and SDL are modified: source-revisions.txt has the original revisions, the patches are in
https://github.com/${GITHUB_REPOSITORY:-sleepyquq/freerdp-ventura-build} at ${GITHUB_SHA:-an unknown commit}.
Build settings: UDP multitransport and Apple VideoToolbox enabled.
Client executable: FreeRDP.app/Contents/MacOS/$(basename "$client")
Example: ./FreeRDP.app/Contents/MacOS/$(basename "$client") /v:HOST /f /size:2304x1440 /scale-desktop:160 /scale-device:100 /multitransport:udp
Use the native HiDPI display mode before starting. Actual Windows DPI and decoder/transport require a live session check.
EOF
cp scripts/native-rdp "$stage/native-rdp"
chmod +x "$stage/native-rdp"
tar -czf "$dist/$archive" -C "$stage" .
(cd "$dist" && shasum -a 256 "$archive" > SHA256SUMS)
mv "$stage/buildconfig.txt" "$dist/buildconfig.txt"
mv "$stage/help.txt" "$dist/help.txt"
mv "$stage/source-revisions.txt" "$dist/source-revisions.txt"
