# clip.sh <name>: frames -> video + still
n=$1; case $n in lib_game) p=70;; *) p=0;; esac
ffmpeg -y -v error -framerate 60 -i pg/$n/%04d.jpg -c:v libx264 -crf 21 -preset slow -pix_fmt yuv420p -movflags +faststart site/v/$n.mp4 && echo clip $n $(ls pg/$n | wc -l)
