#!/usr/bin/env bash
# apply-patches.sh SOURCE [candidate|baseline]
# Applies the FreeRDP patches in order. The baseline is the deployed desktop snapshot plus the
# measurements, so that both variants report the same statistics.
set -euo pipefail
scripts="$(cd "$(dirname "$0")" && pwd)"
source="$1"
variant="${2:-candidate}"
case "$variant" in
    candidate) patches=("$scripts"/patches/freerdp/*.patch) ;;
    baseline) patches=("$scripts/patches/freerdp/10-perf-stats.patch") ;;
    *) echo "Unknown variant: $variant" >&2; exit 2 ;;
esac
for patch in "$scripts/frame-snapshot.patch" "${patches[@]}"; do
    echo "Applying $(basename "$patch")"
    git -C "$source" apply "$patch"
done
