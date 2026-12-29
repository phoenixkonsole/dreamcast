#!/bin/bash
# fly.sh image done-regex seconds
export FLYCAST=$LAB/flycast.sh FAST=$LAB/fast.so
S=$LAB
tmp=$(mktemp -d); export HOME=$tmp XDG_CONFIG_HOME=$tmp/c XDG_DATA_HOME=$tmp/d XDG_RUNTIME_DIR=$tmp; mkdir -p $tmp/c $tmp/d
export SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1
log=${4:-$S/fly.log}; : > $log
python3 $LAB/runpty.py $log $FLYCAST -config config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=yes,audio:backend=null $EXTRA "$1" &
p=$!; end=$((SECONDS+${3:-60}))
while kill -0 $p 2>/dev/null && [ $SECONDS -lt $end ] && ! grep -aqE "$2|ILLEGAL|kernel panic|Unhandled|has stopped" $log; do sleep .5; done
sleep .5; kill $p 2>/dev/null; sleep .3; pkill -9 -P $p 2>/dev/null; kill -9 $p 2>/dev/null; rm -rf $tmp
sed -n '/A2: Vis/,/JIT TEST/p' $log | tail -${LINES_:-60}
