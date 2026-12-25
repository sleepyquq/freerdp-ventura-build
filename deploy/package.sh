#!/bin/bash
# Build a distributable bundle independently of any local profile.
set -euo pipefail
[[ $# == 4 ]] || { echo "Usage: package.sh client.tar.gz NativeRDP awdl-event output-dir" >&2; exit 2; }
repo=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$4"
output=$(cd "$4" && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
bundle="$stage/NativeRDP-Ventura"
mkdir -p "$bundle/awdl"
cp "$1" "$bundle/FreeRDP-3.35.0-macos13-x86_64.tar.gz"
install -m 0755 "$2" "$bundle/NativeRDP"
install -m 0755 "$3" "$bundle/awdl-event"
install -m 0755 "$repo/scripts/rdp" "$bundle/rdp"
install -m 0755 "$repo/deploy/install.sh" "$bundle/install.sh"
cp "$repo/deploy/Info.plist" "$repo/deploy/profiles.example.plist" "$repo/deploy/README.md" "$bundle/"
cp "$repo/LICENSE" "$bundle/"
for item in README.md check.sh local.nativerdp.awdl.sh local.nativerdp.awdl.health.sh local.nativerdp.awdl.plist local.nativerdp.awdl.health.plist; do
    cp "$repo/awdl/$item" "$bundle/awdl/"
done
(cd "$bundle" && shasum -a 256 FreeRDP*.tar.gz NativeRDP awdl-event rdp install.sh Info.plist profiles.example.plist README.md LICENSE awdl/* > SHA256SUMS)
tar -czf "$output/NativeRDP-Ventura.tar.gz" -C "$stage" NativeRDP-Ventura
(cd "$output" && shasum -a 256 NativeRDP-Ventura.tar.gz > NativeRDP-Ventura.tar.gz.sha256)
