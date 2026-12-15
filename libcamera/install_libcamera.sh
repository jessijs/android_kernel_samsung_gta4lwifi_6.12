D=/data/vendor/libcamera
stop vendor.camera.provider
P=$(pidof android.hardware.camera.provider-service.samsung); [ -n "$P" ] && kill $P
umount /vendor/lib64/hw/camera.qcom.so 2>/dev/null
umount /vendor/lib64/camera 2>/dev/null
rm -rf /data/local/tmp/lcv_x; mkdir -p /data/local/tmp/lcv_x
tar -xzf /data/local/tmp/lcv.tar.gz -C /data/local/tmp/lcv_x
rm -rf $D.new; mkdir -p $D.new
cp -a /data/local/tmp/lcv_x/vendor/lib64/camera/. $D.new/
chmod -R a+rX $D.new; chmod 755 $D.new/bin/* $D.new/libexec/libcamera/*
chcon -R u:object_r:vendor_file:s0 $D.new
rm -rf $D.old; mv $D $D.old; mv $D.new $D; rm -rf $D.old
mount -o bind $D /vendor/lib64/camera
mount -o bind $D/lib/libcamera-hal.so /vendor/lib64/hw/camera.qcom.so
start vendor.camera.provider
sleep 4
stop cameraserver; start cameraserver; sleep 5
dumpsys media.camera | grep -E 'Number of camera'
dumpsys media.camera | grep -c '34 320 240 OUTPUT'
