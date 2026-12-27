#!/system/bin/sh
# Phase 8A: start hexagonrpcd for the ADSP sensorspd, then start the sensors HAL
# only after the DSP has finished reading the registry/config (log quiet for 2 s,
# at most 60 s). The framework reads the sensor list only on its first HAL
# connection, so the HAL must not come up before the SSC sensors exist.
#
# Boot time: with the hexagonrpc/0001 patch the DSP should be done in a few seconds
# instead of 48 s (4.19: 1.75 s), so look at the log five times per second.
#
# Phase 8E: stop hexagonrpcd once the sensors are up. With it running, the first
# system suspend crashes the ADSP sensor process (err_qdi.c "sensor_process ...
# frpc_dsp"), the ADSP never recovers and the tablet freezes (13/12). The SSC only
# needs it while it loads the registry at boot; postmarketOS does the same on
# sdm670 (google-sargo: no-hexagonrpcd-on-suspend). Tested: rotation and light
# sensor keep working and a forced suspend no longer crashes the ADSP.
D=/data/vendor/firmware_612/hexagonrpc
L=$D/hexagonrpcd.log
$D/hexagonrpcd -f /dev/fastrpc-adsp -d adsp -s -R $D/root > $L 2>&1 &
P=$!
last=0; quiet=0; t=0   # in steps of 0.2 s
while [ $t -lt 300 ] && [ $quiet -lt 10 ]; do
  sleep 0.2; t=$((t+1))
  kill -0 $P 2>/dev/null || break
  n=$(stat -c %s $L)
  if [ "$n" = "$last" ] && [ "$n" -gt 0 ]; then quiet=$((quiet+1)); else quiet=0; last=$n; fi
done
log -t hexagonrpc612 "sensorspd ready after $((t/5))s (log ${last} bytes), starting sensors HAL"
setprop ctl.start vendor.sensors-hal-2-0-multihal
# let the HAL connect and the SSC settle, then drop hexagonrpcd (see 8E above)
sleep 30
kill $P 2>/dev/null
wait $P
log -t hexagonrpc612 "hexagonrpcd stopped after boot (suspend-safe)"
