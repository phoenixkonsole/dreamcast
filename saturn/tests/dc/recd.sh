# recx.sh SEC game : built from the main tree, recorded with sound
S=$LAB; cd $LAB/xd; source $KOS_BASE/environ.sh; export FLYCAST=$S/flycast.sh FAST="$S/fast.so:$S/snd.so"
g=$2; N=-D$g; K="$(bash $S/keys.sh $g)"; rm -rf build/saturn/obj/dc$N build/saturn/saturn$N.elf; make -C saturn -j2 NAME=$N STATS=1 LAYOUT=$([ $g = ja2 ] && echo 1) KEYS="$K" 2>&1 | grep -E "error:|undefined"; [ -f build/saturn/saturn$N.elf ] || { echo NOT BUILT; exit 1; }
mkdir -p $S/gd/D$g; python3 $S/xd/saturn/tests/dc/mk.py build/saturn/saturn$N.elf $S/gd/D$g $S/discs/conv/$g >/dev/null; $S/recsnd.sh $S/gd/D$g/disc.gdi $S/recd/$g $1 >/dev/null 2>&1; rm -rf $S/gd/D$g build/saturn/obj/dc$N; echo "$g $(tail -1 $S/recd/$g/times.txt | cut -c19-60) $(du -sh $S/recd/$g/rec.mkv | cut -f1) $(tail -1 $S/recd/$g/snd.raw.idx)"
