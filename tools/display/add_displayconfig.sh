#!/bin/bash
# Adds display_id_0.xml to a 6.12 vendor image. The input image is only read.
# usage: add_displayconfig.sh <vendor in> <display_id_0.xml> <vendor out> <work dir, new>
set -euo pipefail; export LC_ALL=C
SRC=$1; XML=$2; OUT=$3; W=$4; P=/etc/displayconfig
[ ! -e "$OUT" ] || { echo "$OUT exists"; exit 1; }
mkdir "$W"; V=$W/v.img; H=$(sha256sum < "$SRC"); cp "$SRC" "$V"; chmod u+w "$V"; cp "$XML" "$W/x.xml"
D() { debugfs -R "$1" "$V" 2>/dev/null; }
[ -z "$(D "stat $P/display_id_0.xml")" ] || { echo "the image has the file already"; exit 1; }
D "ea_get -f $W/ea /etc/init/init.k612.rc security.selinux"; [ -s "$W/ea" ]
T=@$(stat -c %Y "$XML")
f() { for x in "uid 0" "gid $3" "mode $2" "atime $T" "mtime $T" "ctime $T"; do echo "set_inode_field $1 $x"; done; echo "ea_set -f $W/ea $1 security.selinux"; }
{ [ -n "$(D "stat $P")" ] || { echo "mkdir $P"; f $P 040755 2000; }
  echo "write $W/x.xml $P/display_id_0.xml"; f $P/display_id_0.xml 0100644 0; } > "$W/cmd"
debugfs -w -f "$W/cmd" "$V" > "$W/log" 2>&1; grep -vE '^debugfs|^Allocated inode' "$W/log" || true
D "dump $P/display_id_0.xml $W/back"; cmp "$W/x.xml" "$W/back"
for x in $P $P/display_id_0.xml; do D "stat $x" | grep -E 'Mode|User'; D "ea_get -f $W/eb $x security.selinux"; cmp "$W/ea" "$W/eb"; done
tr '\0' '\n' < "$W/eb"; e2fsck -fn "$V" | tail -1
cp "$V" "$OUT"; cmp "$V" "$OUT"; sha256sum "$OUT"; [ "$(sha256sum < "$SRC")" = "$H" ] && echo "input untouched"
