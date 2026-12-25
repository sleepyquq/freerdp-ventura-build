#!/usr/bin/env bash
set -euo pipefail
upstream="$(cd "$1" && pwd)"
dist="$2"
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

"$client" /buildconfig > "$stage/buildconfig.txt" 2>&1
grep -Ei 'WITH_RDPEUDP=(ON|TRUE|1)' "$stage/buildconfig.txt"
grep -Ei 'WITH_APPLE_VIDEOTOOLBOX=(ON|TRUE|1)' "$stage/buildconfig.txt"
"$client" /help > "$stage/help.txt" 2>&1 || true
grep -q 'scale-desktop' "$stage/help.txt"
grep -q 'multitransport' "$stage/help.txt"
grep -q 'rdpecam' "$stage/help.txt"
cp "$cache" "$stage/cmake-cache.txt"

mkdir -p "$stage/licenses"
for source in "$upstream" "$upstream/build-macos/src/"*; do
    test -d "$source" || continue
    name="$(basename "$source")"
    mkdir -p "$stage/licenses/$name"
    find "$source" -maxdepth 1 -type f \( -iname 'LICENSE*' -o -iname 'COPYING*' -o -iname 'NOTICE*' \) -exec cp {} "$stage/licenses/$name/" \;
    if git -C "$source" rev-parse HEAD >/dev/null 2>&1; then
        printf '%s %s %s\n' "$name" "$(git -C "$source" remote get-url origin)" "$(git -C "$source" rev-parse HEAD)" >> "$stage/source-revisions.txt"
    fi
done
cat > "$stage/README.txt" <<EOF
FreeRDP 3.35.0 SDL3 for Intel macOS 13+
Build settings: UDP multitransport and Apple VideoToolbox enabled.
Client executable: FreeRDP.app/Contents/MacOS/$(basename "$client")
Example: ./FreeRDP.app/Contents/MacOS/$(basename "$client") /v:HOST /f /size:2304x1440 /scale-desktop:160 /scale-device:100 /multitransport:udp
Use the native HiDPI display mode before starting. Actual Windows DPI and decoder/transport require a live session check.
EOF
cp scripts/native-rdp "$stage/native-rdp"
chmod +x "$stage/native-rdp"
tar -czf "$dist/FreeRDP-3.35.0-macos13-x86_64.tar.gz" -C "$stage" .
(cd "$dist" && shasum -a 256 FreeRDP-3.35.0-macos13-x86_64.tar.gz > SHA256SUMS)
mv "$stage/buildconfig.txt" "$dist/buildconfig.txt"
mv "$stage/help.txt" "$dist/help.txt"
mv "$stage/source-revisions.txt" "$dist/source-revisions.txt"
