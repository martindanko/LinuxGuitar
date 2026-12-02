#!/usr/bin/env bash
# Runs inside the debian:trixie container (see build.sh): builds the app for Debian 13, then the live image.
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends live-build cmake g++ make pkg-config ca-certificates \
    libsdl2-dev libasound2-dev libpulse-dev libdbus-1-dev libgl-dev zlib1g-dev > /dev/null

# ---- the app, built against Debian 13's libraries, installed under /usr in the image
mkdir -p /work
tar -C /src --exclude=./build --exclude=./data --exclude=./.git --exclude=./tools/liveusb/out -cf - . | tar -C /work -xf -
cmake -S /work -B /work/build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr > /dev/null
cmake --build /work/build -j"$(nproc)" --target guitarstudio
LB=/lb
mkdir -p "${LB}"
cp -a /src/tools/liveusb/config "${LB}/"
DESTDIR="${LB}/config/includes.chroot" cmake --install /work/build > /dev/null

# ---- the live image
cd "${LB}"
lb config \
    --distribution trixie \
    --archive-areas "main contrib non-free non-free-firmware" \
    --debian-installer none \
    --binary-images iso-hybrid \
    --bootloaders "grub-efi syslinux" \
    --memtest none \
    --iso-application "Guitar Studio" \
    --iso-volume "GUITARSTUDIO" \
    --bootappend-live "boot=live components quiet splash username=guitar hostname=guitarstudio locales=en_GB.UTF-8"
lb build
cp "${LB}"/live-image-*.hybrid.iso /out/guitarstudio-live.iso
chown "$(stat -c %u:%g /out)" /out/guitarstudio-live.iso
