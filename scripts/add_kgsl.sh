#!/bin/bash
# Put the Qualcomm KGSL driver (qualcomm-linux/kgsl) into an ACK tree.
# usage: add_kgsl.sh <ack-dir> <overlay-dir> <kgsl-commit> [kgsl-url]
set -euo pipefail
ACK=$(realpath "$1")
OVL=$(realpath "$2")
REF=$3
URL=${4:-https://github.com/qualcomm-linux/kgsl}
DST="$ACK/drivers/gpu/kgsl"

rm -rf "$DST"
git init -q "$DST"
git -C "$DST" fetch -q --depth=1 "$URL" "$REF"
git -C "$DST" checkout -q FETCH_HEAD
echo "kgsl $(git -C "$DST" log -1 --format='%h %s')"
for p in "$OVL"/kgsl/patches/*.patch; do
  echo "applying $(basename "$p")"
  git -C "$DST" apply --whitespace=nowarn "$p"
done
# built with the kernel (Kbuild), not as an external module
rm -rf "$DST/.git" "$DST/Makefile" "$DST/Android.mk" "$DST/Android.bp" "$DST/BUILD.bazel"
cp "$OVL/kgsl/Kconfig" "$DST/Kconfig"

grep -q 'drivers/gpu/kgsl/Kconfig' "$ACK/drivers/video/Kconfig" || \
  sed -i 's|^source "drivers/gpu/drm/Kconfig"$|&\n\nsource "drivers/gpu/kgsl/Kconfig"|' "$ACK/drivers/video/Kconfig"
grep -q 'drivers/gpu/kgsl/Kconfig' "$ACK/drivers/video/Kconfig"
grep -q 'kgsl/' "$ACK/drivers/gpu/Makefile" || \
  echo 'obj-$(CONFIG_QCOM_KGSL)		+= kgsl/' >> "$ACK/drivers/gpu/Makefile"
echo "kgsl added to $DST"
