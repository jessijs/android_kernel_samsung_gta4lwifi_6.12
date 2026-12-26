#!/bin/bash
# Vendor camx v2 for the Qualcomm camera on kernel 6.12 (SM-T500): camx v1 plus libllvm-qcom.so (OpenCL compiler, needed by
# com.qti.node.gpu), minus the files of the old libcamera HAL. The v1 image is only read. /lib, the sensor files of
# other batches and every other label stay as they are.
# usage: build_vendor_camx_v2.sh <k612 dir> <work dir, new>
set -euo pipefail; export LC_ALL=C
K=$1; W=$2; SRC=$K/camera_qcom/out/vendor_equinox_612_camx_v1.img; OUT=$K/camera_qcom/out/vendor_equinox_612_camx_v2.img
LLVM=$K/lineage24/vendor_gfx_bak/lib64/libllvm-qcom.so
H1=00cec8d5a0a1299ad8d74d7ed5da6e233590ffa684f73691f01b2e5319b27eaa
HL=6c5b8b2a63750dca3b014e8c9015b79d3482c920aa05b96c13c078fbdbd5f646
[ ! -e "$OUT" ] || { echo "$OUT exists"; exit 1; }
mkdir "$W"; V=$W/v.img; Q=/lib64/libllvm-qcom.so
cp "$SRC" "$V"; chmod u+w "$V"; cp "$LLVM" "$W/llvm"
[ "$(sha256sum < "$V" | cut -d' ' -f1)" = $H1 ]; [ "$(sha256sum < "$W/llvm" | cut -d' ' -f1)" = $HL ]
D() { debugfs -R "$1" "$V" 2>/dev/null; }
free() { D stats | grep -E '^ *Free (blocks|inodes)' | sed "s/^ */$1 /"; }
free v1
cat > "$W/files" <<'L'
bin/cam
bin/libcamera-bug-report
bin/yuvconvert
etc/libcamera/camera_hal.yaml
hw/gralloc.cros_shim.so
lib/libc++_shared.so
lib/libcamera-base.so
lib/libcamera-hal.so
lib/libcamera.so
lib/libcamera/ipa/ipa_softisp.so
lib/libcamera/ipa/ipa_softisp.so.sign
lib/libyuv_shared.so
libexec/libcamera/softisp_ipa_proxy
share/libcamera/ipa/softisp/hi556.yaml
share/libcamera/ipa/softisp/s5k4h7.yaml
share/libcamera/ipa/softisp/uncalibrated.yaml
L
# the list must be exactly what those directories hold
mkdir "$W/old"; for d in bin etc hw lib libexec share; do D "rdump /lib64/camera/$d $W/old"; done
(cd "$W/old"; find . -type f | sed 's#^\./##' | sort) | diff - <(sort "$W/files") && echo "list = image: $(wc -l < "$W/files") files"
[ -z "$(D "stat $Q")" ]
T=@$((0x6b1f8ed6))   # mtime of libOpenCL.so and libCB.so
printf 'u:object_r:same_process_hal_file:s0\0' > "$W/ea"
{ sed 's#^#rm /lib64/camera/#' "$W/files"
  (cd "$W/old"; find . -mindepth 1 -depth -type d | sed 's#^\./#rmdir /lib64/camera/#')
  echo "cd /lib64"; echo "write $W/llvm libllvm-qcom.so"; echo "cd /"
  for x in "uid 0" "gid 0" "mode 0100644" "atime $T" "mtime $T" "ctime $T"; do echo "set_inode_field $Q $x"; done
  echo "ea_set -f $W/ea $Q security.selinux"; } > "$W/cmd"
debugfs -w -f "$W/cmd" "$V" > "$W/log" 2>&1
grep -vE '^debugfs|^Allocated inode' "$W/log" || true
D "dump $Q $W/back"; cmp "$W/llvm" "$W/back" && echo "content ok"
D "stat $Q" | grep -E 'Mode|User|mtime|selinux'
e2fsck -fn "$V" | tail -1; free v2
cp "$V" "$OUT"; cmp "$V" "$OUT"; sha256sum "$OUT"; stat -c '%s %n' "$SRC" "$OUT"
[ "$(sha256sum < "$SRC" | cut -d' ' -f1)" = $H1 ] && echo "v1 untouched"
