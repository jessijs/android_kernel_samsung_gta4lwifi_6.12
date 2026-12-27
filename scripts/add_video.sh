#!/bin/bash
# Put the Qualcomm msm_vidc video driver into an ACK tree. The source is the
# lahaina 5.4 driver as ported to 6.12 in Aurora-Kernel (techpack/video, GPL).
# usage: add_video.sh <ack-dir> <overlay-dir> <aurora-commit> [aurora-url]
set -euo pipefail
ACK=$(realpath "$1")
OVL=$(realpath "$2")
REF=$3
URL=${4:-https://github.com/eversonsouzz/Aurora-Kernel}
SUB=drivers/media/platform/qcom
DST="$ACK/$SUB/vidc"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

# only this directory of the kernel tree is downloaded
git init -q "$TMP"
git -C "$TMP" config remote.origin.url "$URL"
git -C "$TMP" config remote.origin.promisor true
git -C "$TMP" config remote.origin.partialclonefilter blob:none
git -C "$TMP" sparse-checkout set --no-cone /techpack/video/
git -C "$TMP" fetch -q --depth=1 --filter=blob:none origin "$REF"
git -C "$TMP" checkout -q FETCH_HEAD
echo "Aurora-Kernel $(git -C "$TMP" log -1 --format='%h %s')"

rm -rf "$DST"
cp -r "$TMP/techpack/video" "$DST"
# "git apply" outside of the repository, so that the paths are those of the
# driver and not of the kernel
for p in "$OVL"/video/patches/*.patch; do
  echo "applying $(basename "$p")"
  (cd "$DST" && GIT_CEILING_DIRECTORIES="$(dirname "$DST")" GIT_DIR=/dev/null \
    git apply --whitespace=nowarn "$p")
done
cp "$OVL/video/Kconfig" "$DST/Kconfig"

grep -q "$SUB/vidc/Kconfig" "$ACK/$SUB/Kconfig" || \
  printf 'source "%s/vidc/Kconfig"\n' "$SUB" >> "$ACK/$SUB/Kconfig"
grep -q ' vidc/' "$ACK/$SUB/Makefile" || \
  echo 'obj-$(CONFIG_MSM_VIDC_BENGAL) += vidc/' >> "$ACK/$SUB/Makefile"
echo "msm_vidc added to $DST"
