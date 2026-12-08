#!/bin/bash
# Copy the gta4lwifi overlay (patches, device tree) into an ACK tree.
# usage: apply_overlay.sh <ack-dir> <overlay-dir>
set -euo pipefail
ACK=$(realpath "$1")
OVL=$(realpath "$2")

# 1) patches (git format-patch files, applied in order)
if compgen -G "$OVL/patches/*.patch" >/dev/null; then
  for p in "$OVL"/patches/*.patch; do
    echo "applying $(basename "$p")"
    git -C "$ACK" apply --whitespace=nowarn "$p"
  done
fi

# 2) device tree
DTS="$ACK/arch/arm64/boot/dts/qcom"
cp "$OVL"/dts/qcom/sm6115-samsung-gta4lwifi.dts "$DTS/"
grep -q "sm6115-samsung-gta4lwifi.dtb" "$DTS/Makefile" || \
  echo 'dtb-$(CONFIG_ARCH_QCOM) += sm6115-samsung-gta4lwifi.dtb' >> "$DTS/Makefile"

# 3) build the DTB with symbols so the bootloader can apply our dtbo
grep -q "DTC_FLAGS_sm6115-samsung-gta4lwifi" "$DTS/Makefile" || \
  echo 'DTC_FLAGS_sm6115-samsung-gta4lwifi := -@' >> "$DTS/Makefile"
echo "overlay applied to $ACK"
