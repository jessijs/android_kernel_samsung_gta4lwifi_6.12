#!/system/bin/sh
# label of every wakeup source's "name" file (system_suspend reads them)
for w in /sys/class/wakeup/wakeup*; do
  p=$(readlink -f $w)
  c=$(ls -Z $p/name | cut -d' ' -f1)
  echo "$c ${p#/sys}"
done | sort
