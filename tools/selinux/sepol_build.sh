#!/system/bin/sh
# Rebuild /odm/etc/selinux/precompiled_sepolicy like init does (Android 17,
# vendor policy 202604). $1 = vendor_sepolicy.cil to use, $2 = output file.
V=${1:-/vendor/etc/selinux/vendor_sepolicy.cil}
O=${2:-/data/local/tmp/sepol_test}
S=/system/etc/selinux
/system/bin/secilc $S/plat_sepolicy.cil -m -M true -G -N -c 30 \
  $S/mapping/202604.cil -o $O -f /sys/fs/selinux/null \
  $S/plat_sepolicy_genfs_202604.cil \
  /system_ext/etc/selinux/system_ext_sepolicy.cil /system_ext/etc/selinux/mapping/202604.cil \
  /product/etc/selinux/product_sepolicy.cil /product/etc/selinux/mapping/202604.cil \
  /vendor/etc/selinux/plat_pub_versioned.cil $V \
  /odm/etc/selinux/odm_sepolicy.cil
echo "secilc rc=$?"
sha256sum $O /odm/etc/selinux/precompiled_sepolicy
