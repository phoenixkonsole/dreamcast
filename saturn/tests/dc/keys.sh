S=$LAB; h="bash $S/hold.sh"
[ "$1" = w4 -o "$1" = w5 ] && { echo "300:start"; exit; }
B="300:start 500:start 700:start 900:start 1100:a 1300:a 1500:a 1700:a"
alt() { for i in $(seq $1 $3 $2); do printf " %d:%s" $i $4; done; }
g=$1; eval "$(sed -n "s/^ \($g\|\*\)) \(K=.*\);;/\2/p" $S/play.sh | head -1)"; echo "$K"
