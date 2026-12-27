#!/bin/bash
# races six cars one lap on every track, on this PC: tests/tracks.sh RACE-PROGRAM DATA-FOLDER
cd "$2" || exit 1
for f in tracks/*/*/; do echo "$f"; done | xargs -P 4 -I{} sh -c 'n=$(basename {}); c=$(basename $(dirname {})); "'"$1"'" 1 6 600 0 $n $c > /tmp/sdt.$n 2>&1; echo "$? $n: $(grep -c "laps [1-9]" /tmp/sdt.$n) of 6 finished; $(grep "driven\|KB$" /tmp/sdt.$n | tr "\n" " ")$(grep "^ 1 " /tmp/sdt.$n | cut -c23-110)"; rm -f /tmp/sdt.$n'
