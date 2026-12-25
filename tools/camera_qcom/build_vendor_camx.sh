#!/bin/bash
# Test vendor for the Qualcomm camera on kernel 6.12 (SM-T500): the KGSL vendor v4 with CamX in the place of the
# libcamera HAL. The v4 image is only read. libcamera's own directory and the 32-bit /lib stay as they are.
# Blobs: TheMuppets gta4l-common, lineage-23.2 (b3ad534), 64-bit only.
# usage: build_vendor_camx.sh <k612 dir> <work dir>
set -euo pipefail; export LC_ALL=C
K=$1; W=$2; C=$K/camera_qcom; SRC=$K/kgsl612/out/vendor_equinox_612_kgsl_v4.img; OUT=$C/out/vendor_equinox_612_camx_v1.img
H4=8a9882607fdc4d60865f7d927f85a37e7c457fe8bd5d73d9cba39005c97a948a
[ ! -e "$OUT" ] || { echo "$OUT exists"; exit 1; }
rm -rf "$W"; mkdir -p "$W/b" "$W/r" "$C/out"; V=$W/v.img
tar -C "$W/b" -xJf "$C/camx_blobs.tar.xz"; (cd "$W/b"; sha256sum --quiet -c "$C/camx.sha256"; [ "$(find . -type f | wc -l)" = "$(wc -l < "$C/camx.sha256")" ])
cp "$SRC" "$V"; chmod u+w "$V"; [ "$(sha256sum "$V" | cut -d' ' -f1)" = $H4 ]
D() { debugfs -R "$1" "$V" 2>/dev/null; }
D stats | grep -E '^Free (blocks|inodes)' | sed 's/^/v4 /'
printf 'u:object_r:vendor_file:s0\0' > "$W/ea"
[ -z "$(D 'stat /lib64/camera/components')" ]; [ -z "$(D 'stat /lib64/hw/com.qti.chi.override.so')" ]
{ echo "mkdir /lib64/camera/components"
  for f in "uid 0" "gid 2000" "mode 040755"; do echo "set_inode_field /lib64/camera/components $f"; done
  echo "ea_set -f $W/ea /lib64/camera/components security.selinux"
  echo "rm /lib64/hw/camera.qcom.so"
  (cd "$W/b"; find lib64 -type f | sort) | while read -r f; do
    echo "cd /$(dirname "$f")"; echo "write $W/b/$f $(basename "$f")"; echo "cd /"
    for x in "uid 0" "gid 0" "mode 0100644"; do echo "set_inode_field /$f $x"; done
    echo "ea_set -f $W/ea /$f security.selinux"
  done; } > "$W/cmd"
debugfs -w -f "$W/cmd" "$V" > "$W/log" 2>&1
# every file back from the image: content, owner, mode, label
(cd "$W/b"; find lib64 -type f | sort) | sed "s#.*#dump /& $W/r/&#" > "$W/rd"; (cd "$W/b"; find . -type d) | while read -r d; do mkdir -p "$W/r/$d"; done
debugfs -f "$W/rd" "$V" >/dev/null 2>&1; diff -r "$W/b" "$W/r" && echo "content = blobs"
{ echo "stat /lib64/camera/components"; (cd "$W/b"; find lib64 -type f | sort) | sed 's#^#stat /#'; } > "$W/st"
debugfs -f "$W/st" "$V" 2>/dev/null > "$W/st.out"
n=$(($(wc -l < "$C/camx.sha256") + 1))
[ "$(grep -c 'security.selinux (26) = "u:object_r:vendor_file:s0' "$W/st.out")" = $n ] && echo "labels ok: $n"
[ "$(grep -c 'Type: regular    Mode:  0644' "$W/st.out")" = $((n - 1)) ] && echo "modes ok"
e2fsck -fn "$V" | tail -1; D stats | grep -E '^Free (blocks|inodes)' | sed 's/^/camx /'
cp "$V" "$OUT"; cmp "$V" "$OUT"; sha256sum "$OUT"; stat -c '%s %n' "$SRC" "$OUT"
[ "$(sha256sum "$SRC" | cut -d' ' -f1)" = $H4 ] && echo "v4 untouched"
