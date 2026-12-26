#!/bin/bash
# vendor v4 = v3 + libcamera with patches 0031-0033 (commit 1d9bc04, CI run 51841605812). The v3 image is only read.
# Only the files that differ are replaced. The CI package has no hi556.yaml and s5k4h7.yaml: the ones of v3 stay.
# The .sign goes with libcamera.so, which carries the public key of its own build.
# usage: build_vendor_v4.sh <dir with the images> <unpacked vendor/lib64/camera of the CI artifact>
set -euo pipefail
T=$(cd "$(dirname "$0")" && pwd)
O=$1; C=$2; SRC=$O/vendor_equinox_612_kgsl_v3.img; OUT=$O/vendor_equinox_612_kgsl_v4.img; W=~/kgslv4
[ ! -e "$OUT" ] || { echo "$OUT exists"; exit 1; }
rm -rf "$W"; mkdir -p "$W/n"; V=$W/v4.img; H3=c62cb97a2295e51a537285714c58ce846fd2aa70e6250da5c8214657685b37ad
cp "$SRC" "$V"; [ "$(sha256sum "$V" | cut -d' ' -f1)" = $H3 ]
D() { debugfs -R "$1" "$V" 2>/dev/null; }
eval "$(sed -n '/^put() {/,/^}/p' "$T/build_vendor_kgsl.sh")"
echo "0c22911e1d5b9f68f8c9957a422fb09e2c10a4966fc8d9b6cd9045fe99d57685  $C/lib/libcamera.so" | sha256sum -c -
echo "f6e344fa7d7afee1c1c3c631a6d0298445066e47dafb124122b15c28a68be50d  $C/lib/libcamera-hal.so" | sha256sum -c -
P=/lib64/camera/lib
put "$C/lib/libcamera.so" $P/libcamera.so 0644 vendor_file
put "$C/lib/libcamera-hal.so" $P/libcamera-hal.so 0644 vendor_file
put "$C/lib/libcamera/ipa/ipa_softisp.so.sign" $P/libcamera/ipa/ipa_softisp.so.sign 0644 vendor_file
put "$C/lib/libcamera-hal.so" /lib64/hw/camera.qcom.so 0644 vendor_file
# every other file of the package must already be the one of v3
(cd "$C"; find . -type f ! -path './include/*' ! -name '*.a' ! -name '*.pc' | sort) | while read -r f; do D "dump /lib64/camera/${f#./} $W/n/chk"; cmp "$C/$f" "$W/n/chk"; done; echo "package = image"
e2fsck -fn "$V" | tail -1; D stats | grep -E '^Free (blocks|inodes)'
cp "$V" "$OUT"; sha256sum "$V" "$OUT"
# mounts the images: run compare_vendor.sh as root
