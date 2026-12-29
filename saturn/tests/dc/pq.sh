pq () 
{ 
    TAG=$3 PR=$2 timeout 420 bash recq.sh $4 $1 > hx/p-$1$3.txt 2>&1;
    echo "== $1 $2: $(grep -E "^SAT ($2|$(($2-60))):" recp/$1$3/log.txt | cut -c1-70 | tr '\n' ' ')";
    python3 -I xd/saturn/tests/profile.py xd/build/saturn/saturn-P$1$3.elf recp/$1$3/log.txt 2>&1 | head -12 | tr '\n' ';';
    echo;
    grep "of the Saturn" recp/$1$3/log.txt | head -6 | cut -c20- | tr '\n' ';';
    echo
}
