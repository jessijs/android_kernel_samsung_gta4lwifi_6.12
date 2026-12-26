#!/bin/bash
# vendor v3 = v2 + UBWC on + the Bluetooth fix (build.prop, fstab.firmware, vendor_sepolicy.cil). The v2 image is only read.
# usage: build_vendor_v3.sh <dir with the images>
set -euo pipefail
T=$(cd "$(dirname "$0")" && pwd)
O=$1; SRC=$O/vendor_equinox_612_kgsl_v2.img; OUT=$O/vendor_equinox_612_kgsl_v3.img; W=~/kgslv3
[ ! -e "$OUT" ] || { echo "$OUT exists"; exit 1; }
rm -rf "$W"; mkdir -p "$W/n"; V=$W/v3.img
cp "$SRC" "$V"; [ "$(sha256sum "$V" | cut -d' ' -f1)" = d4aa56ba5e7a0e876014af9924068162d47e08970689e1fb98610299e06f1d44 ]
D() { debugfs -R "$1" "$V" 2>/dev/null; }
eval "$(sed -n '/^put() {/,/^}/p' "$T/build_vendor_kgsl.sh")"
D "dump /build.prop $W/n/bp"
sed 's/^vendor\.gralloc\.disable_ubwc=1$/vendor.gralloc.disable_ubwc=0/;/^ro\.vendor\.bluetooth\.wipower=false$/a ro.vendor.bluetooth.btconfigstore=false' "$W/n/bp" > "$W/n/bp.new"
diff "$W/n/bp" "$W/n/bp.new" || true; [ "$(diff "$W/n/bp" "$W/n/bp.new" | grep -c '^[<>]')" = 3 ]; put "$W/n/bp.new" /build.prop 0600 vendor_file
D "dump /etc/fstab.firmware $W/n/fs"; sed '/by-name\/bluetooth /s/uid=1002,/uid=0,/' "$W/n/fs" > "$W/n/fs.new"
diff "$W/n/fs" "$W/n/fs.new" || true; [ "$(diff "$W/n/fs" "$W/n/fs.new" | grep -c '^[<>]')" = 2 ]; put "$W/n/fs.new" /etc/fstab.firmware 0644 vendor_configs_file
D "dump /etc/selinux/vendor_sepolicy.cil $W/n/cil"; { cat "$W/n/cil"; cat <<'C'
; --- k612: hci_qca loads crbtfw21.tlv and crnv21.bin from the bluetooth partition ---
(allow kernel_202504 bt_firmware_file (dir (search)))
(allow kernel_202504 bt_firmware_file (file (getattr open read)))
C
} > "$W/n/cil.new"; [ "$(diff "$W/n/cil" "$W/n/cil.new" | grep -c '^[<>]')" = 3 ]; put "$W/n/cil.new" /etc/selinux/vendor_sepolicy.cil 0644 vendor_configs_file
e2fsck -fn "$V" | tail -1; D stats | grep -E '^Free (blocks|inodes)'
cp "$V" "$OUT"; sha256sum "$V" "$OUT"
# mounts the images: run compare_vendor.sh as root
