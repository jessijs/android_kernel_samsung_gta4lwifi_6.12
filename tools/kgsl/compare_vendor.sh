#!/bin/bash
# Compares two vendor images file by file, read-only: owners, modes, links, SELinux labels and content. Needs root.
# usage: compare_vendor.sh <old.img> <new.img>
set -uo pipefail; export LC_ALL=C
W=~/cmpv; mkdir -p $W; n=0
for I in "$1" "$2"; do
  n=$((n+1)); mkdir -p $W/m$n; mountpoint -q $W/m$n && umount $W/m$n
  mount -o ro,loop,noload "$I" $W/m$n || { echo "mount failed: $I"; exit 1; }
  (cd $W/m$n; find . -printf '%p|%y|%m|%U|%G|%l\n' | sort > $W/l$n; find . -type f -print0 | sort -z | xargs -0 sha256sum > $W/h$n)
  python3 "$(dirname "$0")/xattrs.py" $W/m$n | sort > $W/x$n || exit 1
  umount $W/m$n
done
for n in 1 2; do
  [ "$(grep -c ' security.selinux ' $W/x$n)" -gt 0 ] || { echo "no labels read"; exit 1; }
  echo "image $n: $(wc -l < $W/l$n) paths, $(grep -c ' security.selinux ' $W/x$n) labels"
done
echo "owners, modes, links:"; diff $W/l1 $W/l2 && echo SAME
echo "labels and attributes:"; diff $W/x1 $W/x2 && echo SAME
echo "content:"; diff $W/h1 $W/h2 | grep '^[<>]' || echo SAME
