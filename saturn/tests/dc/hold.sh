# hold.sh from to key  -> keys held
for i in $(seq $1 6 $2); do printf " %d:%s" $i $3; done
