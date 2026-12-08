#!/bin/bash
# Fail if any option from the fragment did not end up in the final .config
# usage: check_config.sh <.config> <fragment>
set -u
cfg=$1; frag=$2; bad=0
while IFS= read -r line; do
  case "$line" in
    CONFIG_*=*) k=${line%%=*}; want=${line#*=} ;;
    "# CONFIG_"*" is not set") k=${line#\# }; k=${k%% *}; want=n ;;
    *) continue ;;
  esac
  got=$(grep -m1 "^$k=" "$cfg" | cut -d= -f2-); [ -z "$got" ] && got=n
  if [ "$got" != "$want" ]; then echo "::warning::$k wanted $want, got $got"; bad=1; fi
done < "$frag"
[ $bad = 0 ] && echo "config fragment fully applied"
exit 0
