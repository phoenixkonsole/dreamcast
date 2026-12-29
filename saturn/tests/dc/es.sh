S=$LAB; cd $S; sec=$1; shift
for g in "$@"; do while [ $(jobs -r | wc -l) -ge 3 ]; do sleep 1; done; bash recd.sh $sec $g > es-$g.txt 2>&1 & sleep 14; done; wait; echo done > es-done.txt
