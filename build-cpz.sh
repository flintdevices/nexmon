#!/bin/bash
# Builds the nexmon monitor-mode artifacts for the CardputerZero's onboard
# CYW43439 Wi-Fi chip (bcm43439a0, stock firmware downgraded to 7.95.49, the
# only build nexmon has a published patch for).
#
# Produces, in ./dist/:
#   cyfmac43439-sdio.49-nexmon.bin         patched firmware (monitor mode)
#   cyfmac43439-sdio.49-nexmon.clm_blob    matching CLM blob
#   nexutil                                 built with USE_VENDOR_CMD=1
#
# Requirements: must run on an aarch64 Debian/Raspberry Pi OS host (matches
# the CardputerZero's own userland) — nexutil is compiled with the host's
# native gcc/libnl, it is NOT cross-compiled. The firmware patch itself uses
# nexmon's bundled armv7l cross toolchain via armhf multiarch, which this
# script enables.
#
# Validated end-to-end on a real CardputerZero (Debian 13, kernel 6.18,
# 2026-12-08) — see flintdevices/flint, project memory
# "project-nexmon-cyw43439-spike-result".
set -euo pipefail

if [ "$(uname -m)" != "aarch64" ]; then
    echo "error: this script must run on an aarch64 host (matches the device's own userland)." >&2
    echo "       nexutil links against the host's native libnl; it is not cross-compiled." >&2
    exit 1
fi

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CHIP=bcm43439a0
FW_VER=7_95_49_2271bb6
OUT="$ROOT/dist"

echo "==> Installing build dependencies..."
sudo dpkg --add-architecture armhf
sudo apt-get update -qq
sudo apt-get install -y \
    git gawk qpdf flex bison libfl-dev xxd \
    libisl23:armhf libmpfr6:armhf libmpc3:armhf libc6:armhf libstdc++6:armhf \
    libnl-3-dev libnl-genl-3-dev pkg-config

# Older nexmon's bundled 32-bit ARM gcc 5.4 (cc1 is itself a 32-bit armhf
# binary) wants libisl.so.10 / libmpfr.so.4, names that newer Debian/
# Raspberry Pi OS ship under different version suffixes (same fix the
# upstream README documents for 64-bit hosts). Must search specifically
# under the armhf multiarch dir — a generic /usr/lib search can match the
# native aarch64 copy first and symlink in the wrong directory, where the
# 32-bit cc1 will never look.
ARMHF_LIBDIR=/usr/lib/arm-linux-gnueabihf
ISL=$(find "$ARMHF_LIBDIR" -iname "libisl.so.2*" | head -1)
MPFR=$(find "$ARMHF_LIBDIR" -iname "libmpfr.so.6*" ! -iname "*.so.6.*" | head -1)
if [ -n "$ISL" ] && [ ! -e "$ARMHF_LIBDIR/libisl.so.10" ]; then
    sudo ln -sf "$ISL" "$ARMHF_LIBDIR/libisl.so.10"
fi
if [ -n "$MPFR" ] && [ ! -e "$ARMHF_LIBDIR/libmpfr.so.4" ]; then
    sudo ln -sf "$MPFR" "$ARMHF_LIBDIR/libmpfr.so.4"
fi

echo "==> Building buildtools + extracting base firmware (source setup_env.sh)..."
cd "$ROOT"
# shellcheck disable=SC1091
source setup_env.sh
make buildtools firmwares

echo "==> Compiling the monitor-mode patch for $CHIP/$FW_VER..."
make -C "patches/$CHIP/$FW_VER/nexmon" clean
make -C "patches/$CHIP/$FW_VER/nexmon"

echo "==> Building nexutil (USE_VENDOR_CMD=1 — required against a STOCK,
    unpatched mainline brcmfmac.ko; the default USE_NETLINK build only
    works with a nexmon-patched kernel module, which we deliberately do
    not ship: see ADR in flintdevices/flint)..."
make -C utilities/nexutil clean
make -C utilities/nexutil USE_VENDOR_CMD=1

echo "==> Collecting artifacts into $OUT..."
mkdir -p "$OUT"
cp "patches/$CHIP/$FW_VER/nexmon/43439A0.bin" "$OUT/cyfmac43439-sdio.49-nexmon.bin"
cp "firmwares/$CHIP/$FW_VER/clm.bin" "$OUT/cyfmac43439-sdio.49-nexmon.clm_blob"
cp utilities/nexutil/nexutil "$OUT/nexutil"

echo "==> Done:"
sha256sum "$OUT"/*
