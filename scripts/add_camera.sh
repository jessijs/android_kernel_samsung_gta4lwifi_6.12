#!/bin/bash
# Put the Qualcomm Spectra camera driver (qualcomm-linux/camera-driver) into an
# ACK tree.
# usage: add_camera.sh <ack-dir> <overlay-dir> <camera-commit> [camera-url]
set -euo pipefail
ACK=$(realpath "$1")
OVL=$(realpath "$2")
REF=$3
URL=${4:-https://github.com/qualcomm-linux/camera-driver}
SUB=drivers/media/platform/qcom
DST="$ACK/$SUB/spectra"

rm -rf "$DST"
git init -q "$DST"
git -C "$DST" fetch -q --depth=1 "$URL" "$REF"
git -C "$DST" checkout -q FETCH_HEAD
echo "camera-driver $(git -C "$DST" log -1 --format='%h %s')"
for p in "$OVL"/camera/patches/*.patch; do
  echo "applying $(basename "$p")"
  git -C "$DST" apply --whitespace=nowarn "$p"
done
# built with the kernel (Kbuild), not as an external module; camera_kt is the
# QCM6490 driver
rm -rf "$DST/.git" "$DST/.github" "$DST/Makefile" "$DST/camera_kt"
cp "$OVL/camera/Kconfig" "$DST/Kconfig"
# the external Makefile writes this one with the build date in it
cat > "$DST/cam_generated_h" <<EOF
#define CAMERA_COMPILE_TIME "$REF"
#define CAMERA_COMPILE_HOST "gta4lwifi"
#define CAMERA_CC_VERSION "clang"
EOF
mkdir -p "$ACK/include/dt-bindings/camera"
cp "$DST/common/dt-bindings/msm-camera.h" "$ACK/include/dt-bindings/camera/"

grep -q "$SUB/spectra/Kconfig" "$ACK/$SUB/Kconfig" || \
  printf 'source "%s/spectra/Kconfig"\n' "$SUB" >> "$ACK/$SUB/Kconfig"
grep -q 'spectra/' "$ACK/$SUB/Makefile" || \
  echo 'obj-$(CONFIG_QCOM_SPECTRA_CAMERA) += spectra/' >> "$ACK/$SUB/Makefile"
echo "camera-driver added to $DST"
