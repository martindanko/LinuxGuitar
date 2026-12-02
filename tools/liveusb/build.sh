#!/usr/bin/env bash
# Builds a bootable live USB image (Debian 13) that starts straight into Guitar Studio, full screen.
# Everything happens in a Debian container, so nothing is installed on this machine apart from Docker.
#   tools/liveusb/build.sh        -> tools/liveusb/out/guitarstudio-live.iso
# Write the .iso to a USB stick with balenaEtcher or Rufus (Windows), or: sudo dd if=... of=/dev/sdX bs=4M conv=fsync
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "${HERE}/../.." && pwd)"
mkdir -p "${HERE}/out"
docker run --rm --privileged \
    -v "${ROOT}:/src:ro" -v "${HERE}/out:/out" \
    debian:trixie bash /src/tools/liveusb/inside.sh
echo ">> Done: ${HERE}/out/guitarstudio-live.iso"
