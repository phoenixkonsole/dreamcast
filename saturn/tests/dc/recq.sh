# recx.sh SEC game : built from the main tree, recorded with sound
S=$LAB; cd $LAB/xd; source $KOS_BASE/environ.sh; export FLYCAST=$S/flycast.sh FAST="$S/fast.so:$S/snd.so"
g=$2; N=-P$g$TAG; K="$(bash $S/keys.sh $g)"; rm -rf build/saturn/obj/dc$N build/saturn/saturn$N.elf; make -C saturn -j2 NAME=$N STATS=1 PROFILE=${PR} KEYS="$K" 2>&1 | grep -E "error:|undefined"; [ -f build/saturn/saturn$N.elf ] || { echo NOT BUILT; exit 1; }
mkdir -p $S/gd/P$g$TAG; python3 $S/mk.py build/saturn/saturn$N.elf $S/gd/P$g$TAG $S/discs/conv/$g >/dev/null; $S/recsnd.sh $S/gd/P$g$TAG/disc.gdi $S/recp/$g$TAG $1 >/dev/null 2>&1; rm -rf $S/gd/P$g$TAG build/saturn/obj/dc$N; echo "$g $(tail -1 $S/recp/$g$TAG/times.txt | cut -c19-60) $(du -sh $S/recp/$g$TAG/rec.mkv | cut -f1) $(tail -1 $S/recp/$g$TAG/snd.raw.idx)"
