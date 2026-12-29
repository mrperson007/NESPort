#!/bin/bash
# rad_tour.sh PLAYER SCRATCH [MARGIN] : Rad Racer for the widescreen plug-in wide_rad.c: title, menus, all eight courses with bends both ways. Every line of the road scrolls
# by itself, so judge.py can't measure it: look at SCRATCH/tour.png (needs ImageMagick). Prints what went wrong, if anything did.
P=$(readlink -f "$1"); S=$2; export NESPORT_WIDE=${3:-85} NESPORT_NOSLOW=1; mkdir -p "$S"; cd "$S" || exit 1; rm -f stop_*.ppm; W=""; for ((i = 500; i < 5000; i += 180)); do W="$W $i:AL $((i + 25)):A $((i + 90)):AR $((i + 115)):A"; done
for c in 0 1 2 3 4 5 6 7; do OUT=stop_$c PLAY="60:S 66: 150:S 156: 260:S 266: 350:S 356: 420:A $W" SHOTS=40,140,300,900-4900/800 POKE="250-420:E5=$c,500-5000/50:62=50" "$P" 5000; done
montage -label '%f' stop_*.ppm -tile 9x -geometry 320x180+2+2 tour.png 2> /dev/null; rm -f stop_*.ppm
