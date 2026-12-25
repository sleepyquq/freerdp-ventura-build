#!/usr/bin/env bash
# collect-notices.sh DEST SOURCE...
# Adds the licence files and the revision of each source to DEST.
set -euo pipefail
dest="$1"
shift
for source in "$@"; do
    test -d "$source" || continue
    name="$(basename "$source")"
    mkdir -p "$dest/licenses/$name"
    find "$source" -maxdepth 1 -type f \( -iname 'LICENSE*' -o -iname 'COPYING*' -o -iname 'NOTICE*' \) -exec cp {} "$dest/licenses/$name/" \;
    if git -C "$source" rev-parse HEAD >/dev/null 2>&1; then
        printf '%s %s %s\n' "$name" "$(git -C "$source" remote get-url origin)" "$(git -C "$source" rev-parse HEAD)" >> "$dest/source-revisions.txt"
    fi
done
