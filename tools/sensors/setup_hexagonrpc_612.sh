#!/system/bin/sh
# Phase 8A: root dir served to the ADSP sensorspd by hexagonrpcd.
# Everything lives in /data/vendor (no new inodes in /vendor).
B=/data/vendor/firmware_612/hexagonrpc
R=$B/root
mkdir -p $R/sensors
cp /data/local/tmp/hexagonrpcd $B/hexagonrpcd
cp /data/local/tmp/start_sensors.sh $B/start_sensors.sh
chmod 0755 $B/hexagonrpcd $B/start_sensors.sh
ln -sfn /vendor/etc/acdbdata $R/acdb
ln -sfn /vendor/dsp $R/dsp
ln -sfn /vendor/etc/sensors/config $R/sensors/config
ln -sfn /mnt/vendor/persist/sensors/registry/registry $R/sensors/registry
ln -sfn /mnt/vendor/persist/sensors/registry/sns_reg_version $R/sensors/sns_reg_version
ln -sfn /vendor/etc/sensors/sns_reg_config $R/sensors/sns_reg.conf
# soc0: real upstream values + the downstream-only names the sensorspd asks for
# (SMEM: hardware_platform 11 = QRD, subtype 0, platform_version 65536)
S=$B/soc0
mkdir -p $S
for f in family machine revision serial_number soc_id; do cat /sys/devices/soc0/$f > $S/$f; done
echo QRD > $S/hw_platform
echo QRD > $S/platform_subtype
echo 0 > $S/platform_subtype_id
echo 65536 > $S/platform_version
# hexagonrpcd serves <root>/socinfo as the DSP's /sys/devices/soc0
ln -sfn $S $R/socinfo
chcon -R u:object_r:vendor_data_file:s0 $B 2>/dev/null
ls -lR $B
