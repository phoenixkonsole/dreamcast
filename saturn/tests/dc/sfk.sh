a() { for i in $(seq $1 $3 $2); do printf " %d:%s" $i $4; done; }
echo "$(a 1500 2160 60 start) $(a 1530 2800 60 a)$1"
