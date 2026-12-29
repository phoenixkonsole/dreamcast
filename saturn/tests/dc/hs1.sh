# hsheet.sh NAME GAME FRAMES EVERY "KEYS" : contact sheet from the host
S=$LAB; cd $S; rm -f hx/$1*.ppm
timeout 110 ./hostr discs/conv/$2 $3 hx/$1 -every $4 -keys "$5" > hx/$1.txt 2>&1
montage $(for f in hx/$1*.ppm; do echo "-label $(basename $f .ppm | tail -c5) $f"; done) -resize 200x150! -geometry +2+2 -tile 8x hx/$1.png 2>/dev/null || echo nomontage; ls hx/$1*.ppm | wc -l; rm -f hx/$1*.ppm
