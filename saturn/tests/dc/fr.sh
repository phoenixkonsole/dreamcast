# fr.sh GAME FROM SEC FPS COLS ROWS OUT : frames of a recording
cd $LAB; ffmpeg -v error -y -i recd/$1/rec.mkv -vf "setpts=PTS-STARTPTS,trim=$2:$(($2+$3)),setpts=PTS-STARTPTS,fps=$4,scale=260:-1,tile=$5x$6" -frames:v 1 hx/$7.png
