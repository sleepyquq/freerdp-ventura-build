#!/bin/bash
# Runs on the Mac that will use the package, with its own H.264 decoder. Takes about 20 seconds and
# needs no connection. Every picture has to equal the output of FreeRDP 3.35.0 without the patches.
set -uo pipefail
cd "$(dirname "$0")" || exit 1
result=0
for nv12 in 0 1; do
    output="$(FREERDP_VT_NV12=$nv12 ./avc444_sequence decode avc444_clip.bin 2>&1)"
    echo "$output" | grep -o 'VideoToolbox H.264 decoder: .*' | sort -u
    if echo "$output" | grep '^layout' | cmp -s - avc444_expected.txt; then
        echo "FREERDP_VT_NV12=$nv12: all pictures are identical"
    else
        echo "FREERDP_VT_NV12=$nv12: pictures DIFFER"
        result=1
    fi
done
echo "Merge and conversion of a full 2304x1440 update, by how it is cut up:"
./avc444_regions time || result=1
for nv12 in 0 1; do
    FREERDP_VT_NV12=$nv12 ./avc444_memory avc444_large.bin 2304 1440 3 | grep pictures || result=1
done
exit $result
