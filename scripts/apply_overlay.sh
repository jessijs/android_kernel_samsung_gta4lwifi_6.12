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
# Rename soc@0 -> soc, mmc@4744000 -> sdhci@4744000 and usb@4e00000 -> dwc3@4e00000
# so sysfs exposes /sys/devices/platform/soc/4744000.sdhci and UDC 4e00000.dwc3
# matching the ABL cmdline, ROM fstab and vendor init.target.rc
sed -i 's/\bsoc: soc@0 {/soc: soc {/; s/\bsdhc_1: mmc@4744000 {/sdhc_1: sdhci@4744000 {/; s/\busb_dwc3: usb@4e00000 {/usb_dwc3: dwc3@4e00000 {/' "$DTS/sm6115.dtsi"
grep -q 'soc: soc {' "$DTS/sm6115.dtsi"
grep -q 'sdhc_1: sdhci@4744000 {' "$DTS/sm6115.dtsi"
grep -q 'usb_dwc3: dwc3@4e00000 {' "$DTS/sm6115.dtsi"

# Two device trees: the normal one, and -camx, the same tablet with the cameras
# on the Qualcomm Spectra driver. Both are built with symbols (-@) so the
# bootloader can apply our dtbo.
for dtb in sm6115-samsung-gta4lwifi sm6115-samsung-gta4lwifi-camx; do
  cp "$OVL/dts/qcom/$dtb.dts" "$DTS/"
  grep -q "+= $dtb\.dtb" "$DTS/Makefile" || \
    echo "dtb-\$(CONFIG_ARCH_QCOM) += $dtb.dtb" >> "$DTS/Makefile"
  grep -q "^DTC_FLAGS_$dtb " "$DTS/Makefile" || \
    echo "DTC_FLAGS_$dtb := -@" >> "$DTS/Makefile"
done
echo "overlay applied to $ACK"
