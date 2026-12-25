#!/bin/sh
# Run from the awdl directory on macOS. No root access or interface changes.
set -eu
export LC_ALL=C PATH=/usr/bin:/bin:/usr/sbin:/sbin
job=local.nativerdp.awdl
for label in "$job" "$job.health"; do
    /bin/sh -n "$label.sh"
    plutil -lint "$label.plist"
    [ "$(plutil -extract Label raw "$label.plist")" = "$label" ]
    [ "$(plutil -extract ProgramArguments.0 raw "$label.plist")" = /bin/sh ]
    [ "$(plutil -extract ProgramArguments.1 raw "$label.plist")" = "/Library/PrivilegedHelperTools/$label.sh" ]
done
# Health only attempts a reload for this exact script/plist pair.
for ext in sh plist; do
    hash=$(shasum -a 256 "$job.$ext")
    hash=${hash%% *}
    [ "${#hash}" = 64 ]
    case $ext in
        sh) field='$helper' ;;
        plist) field='$plist' ;;
    esac
    grep -Fq "$hash  $field" "$job.health.sh" || {
        echo "Health check digest mismatch for $job.$ext" >&2
        exit 1
    }
done
if [ "$#" -gt 0 ]; then
    codesign --verify --strict "$1"
    "$1" --probe
fi
echo "AWDL checks passed"
