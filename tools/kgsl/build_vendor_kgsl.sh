#!/bin/bash
# Test vendor for the KGSL prototype (kernel 6.12, SM-T500): the Equinox 6.12
# vendor with the Adreno blobs and the QTI gralloc in the place of Mesa and minigbm.
# The source image is only read; Mesa's libraries stay in the image, unused.
# usage: build_vendor_kgsl.sh <k612 dir> <Beta 4 ROM/vendor dir> <work dir> <composer>
#   composer: android.hardware.composer.hwc3-service.drm built with drm_hwcomposer/patches 0001-0005
set -euo pipefail
K=$1; T=$2; W=$3; HWC=$4
SRC=$K/equinox612/out/vendor_equinox_612_v1.img; B=$K/lineage24/vendor_gfx_bak
V=$W/vendor_equinox_612_kgsl_v2.img
mkdir -p "$W/n"; cp "$SRC" "$V"; chmod u+w "$V"
[ "$(sha256sum "$V" | cut -c1-8)" = dd7b9bfd ]
D() { debugfs -R "$1" "$V" 2>/dev/null; }

# put <local file> </path> <mode> <selinux type> [gid]: new file or replacement, owner root
put() {
  local d b; d=$(dirname "$2"); b=$(basename "$2")
  printf 'u:object_r:%s:s0\0' "$4" > "$W/n/ea"
  { [ -z "$(D "stat $2")" ] || echo "rm $2"
    printf 'cd %s\nwrite %s %s\ncd /\n' "$d" "$1" "$b"
    printf 'set_inode_field %s mode 010%s\nset_inode_field %s uid 0\nset_inode_field %s gid %s\n' "$2" "$3" "$2" "$2" "${5:-0}"
    printf 'ea_set -f %s %s security.selinux\n' "$W/n/ea" "$2"; } > "$W/n/cmd"
  debugfs -w -f "$W/n/cmd" "$V" >/dev/null 2>&1
  D "dump $2 $W/n/chk"; cmp "$1" "$W/n/chk"; D "ea_get $2 security.selinux" | grep -q ":$4:s0"
  echo "put $2 $3 $4"
}
del() { debugfs -w -R "rm $1" "$V" >/dev/null 2>&1; [ -z "$(D "stat $1")" ]; echo "del $1"; }

SP=same_process_hal_file; CF=vendor_configs_file
# 1) Adreno userspace of the Beta 4 vendor (V@0502, made for this GPU); libgsl and libadreno_utils are already the same files
for f in libgsl.so libadreno_utils.so; do D "dump /lib64/$f $W/n/chk"; cmp "$W/n/chk" "$T/lib64/$f"; done
for f in libEGL_adreno.so libGLESv1_CM_adreno.so libGLESv2_adreno.so eglSubDriverAndroid.so; do put "$T/lib64/egl/$f" /lib64/egl/$f 0644 $SP; done
put "$T/lib64/hw/vulkan.adreno.so" /lib64/hw/vulkan.adreno.so 0644 $SP
put "$T/lib64/libllvm-glnext.so" /lib64/libllvm-glnext.so 0644 $SP
put "$T/lib64/libadreno_app_profiles.so" /lib64/libadreno_app_profiles.so 0644 $SP
# 2) QTI gralloc (Lineage build that matches the libgralloc* of this vendor) instead of minigbm
for v in 3.0 4.0; do put "$B/lib64/android.hardware.graphics.mapper@$v-impl-qti-display.so" /lib64/hw/android.hardware.graphics.mapper@$v-impl-qti-display.so 0644 $SP; done
put "$B/init/vendor.qti.hardware.display.allocator-service.rc" /etc/init/vendor.qti.hardware.display.allocator-service.rc 0644 $CF
put "$B/manifest/vendor.qti.hardware.display.allocator-service.xml" /etc/vintf/manifest/vendor.qti.hardware.display.allocator-service.xml 0644 $CF
put "$B/manifest/android.hardware.graphics.mapper-impl-qti-display.xml" /etc/vintf/manifest/android.hardware.graphics.mapper-impl-qti-display.xml 0644 $CF
del /lib64/hw/android.hardware.graphics.mapper@4.0-impl.so
del /etc/init/android.hardware.graphics.allocator@4.0-service.minigbm_msm.rc
del /etc/vintf/manifest/android.hardware.graphics.allocator@4.0.xml
del /etc/vintf/manifest/android.hardware.graphics.mapper@4.0.xml
# 3) composer with the client target fix and support for the UBWC buffers of the QTI gralloc
put "$HWC" /bin/hw/android.hardware.composer.hwc3-service.drm 0755 hal_graphics_composer_default_exec 2000
# 4) props: Adreno EGL/Vulkan, UBWC off for the first test, HWUI on OpenGL as in the 4.19 vendor
D "dump /build.prop $W/n/bp"; T0=$(D "ea_get /build.prop security.selinux" | sed -n 's/.*u:object_r:\([a-z_]*\):s0.*/\1/p'); M0=$(D "stat /build.prop" | sed -n 's/.*Mode: *\([0-7]*\).*/\1/p' | head -1)
sed 's/^ro\.hardware\.egl=mesa$/ro.hardware.egl=adreno/;s/^ro\.hardware\.vulkan=freedreno$/ro.hardware.vulkan=adreno/;s/^vendor\.gralloc\.disable_ubwc=0$/vendor.gralloc.disable_ubwc=1/;s/^debug\.hwui\.renderer=skiavk$/debug.hwui.renderer=skiagl/' "$W/n/bp" > "$W/n/bp.new"
[ "$(diff "$W/n/bp" "$W/n/bp.new" | grep -c '^>')" = 4 ]; put "$W/n/bp.new" /build.prop "$M0" "$T0"
# 5) SELinux: the QTI gralloc and libgsl open /dev/ion (labelled tee_device here) and read the kgsl sysfs
D "dump /etc/selinux/vendor_sepolicy.cil $W/n/cil"; cp "$W/n/cil" "$W/n/cil.new"
cat >> "$W/n/cil.new" <<'C'
; --- k612 KGSL prototype: Adreno blobs + QTI gralloc ---
(typeattribute k612_ion_clients)
(typeattributeset k612_ion_clients (surfaceflinger_202504 bootanim_202504 system_server_202504 appdomain mediaserver_202504 mediacodec mediaswcodec_202504 cameraserver_202504 hal_graphics_allocator_default hal_graphics_composer_default hal_camera_default))
(allow k612_ion_clients tee_device_202504 (chr_file (getattr ioctl map open read)))
(allow k612_ion_clients gpu_device_202504 (chr_file (getattr ioctl map open read write)))
(allow k612_ion_clients vendor_sysfs_kgsl (dir (getattr open read search)))
(allow k612_ion_clients vendor_sysfs_kgsl (file (getattr open read)))
(allow k612_ion_clients vendor_sysfs_kgsl (lnk_file (getattr read)))
(allow k612_ion_clients vendor_sysfs_kgsl_gpu_model (file (getattr open read)))
C
put "$W/n/cil.new" /etc/selinux/vendor_sepolicy.cil 0644 "$(D "ea_get /etc/selinux/vendor_sepolicy.cil security.selinux" | sed -n 's/.*u:object_r:\([a-z_]*\):s0.*/\1/p')"

e2fsck -fn "$V" | tail -1
D stats | grep -E '^Free (blocks|inodes)'
sha256sum "$V"
