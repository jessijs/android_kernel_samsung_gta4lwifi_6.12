#!/system/bin/sh
# Primeira conferencia da camera da Qualcomm, com o sistema ligado, so leitura (rodar com su). Etapa 2: os sensores respondem?
echo "== kernel"; uname -r; [ -e "/proc/device-tree/soc/qcom,camera" ] && echo "DTB camx" || echo "DTB normal"
echo "== driver"; dmesg | grep -iE "CAM_|spectra|camera_main|cam-(req|sync|cpas|smmu)|qcom,c(am|ci|siphy)" | tail -n 150
echo "== avisos"; dmesg | grep -iE "smmu.*fault|opp.*fail|deferred|BUG|WARNING|Oops" | tail -n 30
echo "== nos"; ls -lZ /dev/media* /dev/video* /dev/v4l-subdev* 2>&1; for f in /sys/class/video4linux/*/name; do echo "$f $(cat $f)"; done
cat /sys/kernel/debug/devices_deferred 2>/dev/null | head -20
echo "== HAL"; getprop init.svc.vendor.camera.provider; pidof android.hardware.camera.provider-service.samsung
logcat -d -b all | grep -iE "camx|chi |CHIUSECASE|camera.provider|CamProvider" | tail -n 200
echo "== cameras"; dumpsys media.camera | grep -iE "number of camera|Device [0-9]|facing|orientation" | head -20
