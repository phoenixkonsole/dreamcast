#!/bin/bash
# compare.sh OLD NEW GAME.z64...: two builds of tests/host.c over the same games: pictures shown, million instructions, RSP tasks.
# "<<" where they differ noticeably: fewer pictures or tasks would be a fault, fewer instructions are waiting loops that were skipped.
[ -n "$K" ] || for i in $(seq 400 200 1400); do K="$K $i:start $((i+100)):a"; done; export K=${K# } A=$1 B=$2; shift 2
one() { D=$(mktemp -d); for v in "$A" "$B"; do timeout 45 "$v" "$1" -k "$K" -n 1200 -o "$D" 2>&1 | grep -a pictures | sed 's/.* \([0-9]*\) shown.*, \([0-9.]*\) M instr.* \([0-9]*\) rsp tasks.*/\1 \2 \3/'; done | paste -s | sed "s|^|$(basename "$1") |"; rm -r "${D:?}"; }; export -f one
printf '%s\0' "$@" | xargs -0 -P 4 -I{} bash -c 'one "$1"' _ {} | awk '{print $0, ($6<$3*.95||$5<$2*.98||$5>$2*1.02)?"<<":""}'
