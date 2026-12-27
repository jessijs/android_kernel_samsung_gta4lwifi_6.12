#!/bin/bash
# Test vendor with a faster boot on kernel 6.12 (SM-T500), from any 6.12 vendor image
# (202504 base). The input image is only read. Changes:
#   bin/hexagonrpcd             patched: discards the DSP registry writes (~45 s)
#   bin/start_sensors_612.sh    looks at the DSP log every 0.2 s, starts the HAL after 2 s quiet
#   bin/init.k612.sh            waits for /dev/fastrpc-adsp in steps of 0.1 s, links sns_reg_version
#   etc/init/init.k612.boot.rc  new: performance governor until sys.boot_completed=1
# usage: build_vendor_bootfast.sh <vendor in> <hexagonrpcd> <init.k612.boot.rc> <vendor out> <work dir, new>
set -euo pipefail; export LC_ALL=C
SRC=$1; HX=$2; RC=$3; OUT=$4; W=$5
[ ! -e "$OUT" ] || { echo "$OUT exists"; exit 1; }
mkdir "$W"; V=$W/v.img; mkdir "$W/old" "$W/new" "$W/ea"
H=$(sha256sum < "$SRC"); cp "$SRC" "$V"; chmod u+w "$V"
D() { debugfs -R "$1" "$V" 2>/dev/null; }
FILES="bin/hexagonrpcd bin/start_sensors_612.sh bin/init.k612.sh"
for f in $FILES etc/init/init.k612.rc; do
  D "dump /$f $W/old/${f##*/}"; [ -s "$W/old/${f##*/}" ]
  D "ea_get -f $W/ea/${f##*/} /$f security.selinux"; [ -s "$W/ea/${f##*/}" ]
done
[ -z "$(D "stat /etc/init/init.k612.boot.rc")" ]
cp "$HX" "$W/new/hexagonrpcd"; cp "$RC" "$W/new/init.k612.boot.rc"; cp "$W/ea/init.k612.rc" "$W/ea/init.k612.boot.rc"
python3 -I - "$W" <<'P'
import sys
W = sys.argv[1]
def edit(name, pairs):
    s = open(f"{W}/old/{name}", newline="").read()
    for a, b in pairs:
        assert s.count(a) == 1, (name, a)
        s = s.replace(a, b)
    open(f"{W}/new/{name}", "w", newline="").write(s)
edit("start_sensors_612.sh", [
    ("last=-1; quiet=0; t=0\nwhile [ $t -lt 60 ] && [ $quiet -lt 3 ]; do\n  sleep 1; t=$((t+1))\n",
     "last=0; quiet=0; t=0   # in steps of 0.2 s\nwhile [ $t -lt 300 ] && [ $quiet -lt 10 ]; do\n  sleep 0.2; t=$((t+1))\n"),
    ('if [ "$n" = "$last" ]; then', 'if [ "$n" = "$last" ] && [ "$n" -gt 0 ]; then'),
    ("ready after ${t}s", "ready after $((t/5))s"),
    ("(log quiet for 3 s,", "(log quiet for 2 s,")])
edit("init.k612.sh", [
    ("while [ ! -e /dev/fastrpc-adsp ] && [ $i -lt 5 ]; do\n    sleep 1\n",
     "while [ ! -e /dev/fastrpc-adsp ] && [ $i -lt 50 ]; do\n    sleep 0.1\n"),
    ("ln -sfn /mnt/vendor/persist/sensors/registry/registry $R/sensors/registry\n",
     "ln -sfn /mnt/vendor/persist/sensors/registry/registry $R/sensors/registry\n"
     "ln -sfn /mnt/vendor/persist/sensors/registry/sns_reg_version $R/sensors/sns_reg_version\n")])
P
for f in start_sensors_612.sh init.k612.sh; do bash -n "$W/new/$f"; diff "$W/old/$f" "$W/new/$f" || true; done
T=$(stat -c %Y "$RC")
put() { # <path> <mode>
  local n=${1##*/}
  [ -f "$W/old/$n" ] && echo "rm /$1"
  echo "write $W/new/$n $1"
  for x in "uid 0" "gid $3" "mode $2" "atime @$T" "mtime @$T" "ctime @$T"; do echo "set_inode_field /$1 $x"; done
  echo "ea_set -f $W/ea/$n /$1 security.selinux"
}
{ for f in $FILES; do put "$f" 0100755 2000; done; put etc/init/init.k612.boot.rc 0100644 0; } > "$W/cmd"
debugfs -w -f "$W/cmd" "$V" > "$W/log" 2>&1
grep -vE '^debugfs|^Allocated inode' "$W/log" || true
for f in $FILES etc/init/init.k612.boot.rc; do
  D "dump /$f $W/back"; cmp "$W/new/${f##*/}" "$W/back"
  echo "$f: $(D "stat /$f" | grep -oE 'Mode: +[0-9]+|User: +[0-9]+|Group: +[0-9]+' | tr -s ' ' | tr '\n' ' ')"
  D "ea_get -f $W/eb /$f security.selinux"; cmp "$W/ea/${f##*/}" "$W/eb"; tr '\0' '\n' < "$W/eb"
done
e2fsck -fn "$V" | tail -1
cp "$V" "$OUT"; cmp "$V" "$OUT"; sha256sum "$OUT"; stat -c '%s %n' "$SRC" "$OUT"
[ "$(sha256sum < "$SRC")" = "$H" ] && echo "input untouched"
