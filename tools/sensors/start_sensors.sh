#!/system/bin/sh
# Phase 8A: start hexagonrpcd for the ADSP sensorspd, then start the sensors HAL
# only after the DSP has finished reading the registry/config (log quiet for 3 s,
# at most 60 s). The framework reads the sensor list only on its first HAL
# connection, so the HAL must not come up before the SSC sensors exist.
D=/data/vendor/firmware_612/hexagonrpc
L=$D/hexagonrpcd.log
$D/hexagonrpcd -f /dev/fastrpc-adsp -d adsp -s -R $D/root > $L 2>&1 &
P=$!
last=-1; quiet=0; t=0
while [ $t -lt 60 ] && [ $quiet -lt 3 ]; do
  sleep 1; t=$((t+1))
  kill -0 $P 2>/dev/null || break
  n=$(stat -c %s $L)
  if [ "$n" = "$last" ]; then quiet=$((quiet+1)); else quiet=0; last=$n; fi
done
log -t hexagonrpc612 "sensorspd ready after ${t}s (log ${last} bytes), starting sensors HAL"
setprop ctl.start vendor.sensors-hal-2-0-multihal
# keep the service alive: init kills the process group when the main process exits
wait $P
log -t hexagonrpc612 "hexagonrpcd exited"
