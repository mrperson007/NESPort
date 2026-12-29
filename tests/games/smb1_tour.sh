#!/bin/bash
# smb1_tour.sh PLAYER SCRATCH [MARGIN] : a tour through Super Mario Bros. for the widescreen plug-in wide_smb1.c, by button scripts and pokes only.
# PLAYER: the game linked with tests/games/play.c. Prints the numbers of judge.py for each stop and leaves SCRATCH/tour.png (needs ImageMagick) to look at.
# Stops: every area ($750: two bits of kind, five of number) with Mario carried through it along the top or the bottom of the screen, or across it in water; the mazes in
# worlds 4, 7 and 8, always gone wrong; a pipe down and out again; a flag; the end of a castle; the title's demonstration.
P=$(readlink -f "$1"); S=$2; export NESPORT_WIDE=${3:-85} NESPORT_NOSLOW=1; HERE=$(cd "$(dirname "$0")" && pwd); mkdir -p "$S"; cd "$S" || exit 1; rm -f stop_*.ppm
judge() { # name frames
    OUT=stop_$1 FILM=film.bin:3 "$P" $2 2> log.txt; grep -h "translated\|RAM at\|stopped" log.txt | cut -c1-90; printf '%-10s ' "$1"; python3 "$HERE/judge.py" film.bin | sed -n 1p; rm -f film.bin; }
PLAY="60:S 66:" SAVE=start.st "$P" 120 2> /dev/null
area() { # name area world height
    LOAD=start.st PLAY="190:RB" SHOTS=200-2300/500 POKE="2:75F=$3,3:750=$2,3:770=1,3:772=0,190-2400:CE=$4,190-2400:B5=1,190-2400:9F=0,190-2400:57=28,190-2400/30:79F=20,190-2400/30:787=20" judge $1 2400; }
for a in 20 21 22 23 24 25 26 27 28 29 2A 2B 2C 2D 2E 2F 30 31 32 33 34 35; do area $a $a 0 10; done
for a in 40 41 42 60 62 63; do area $a $a 0 F8; done
for a in 00 01 02; do area $a $a 0 80; done
area maze4 61 3 F8; area maze7 64 6 F8; area maze8 65 7 F8
LOAD=start.st PLAY="190:RB 700: 1000:R" SHOTS=720,900,1400 POKE="190-690:CE=10,190-690:9F=0,190-690:B5=1,190-690/30:79F=20,700:6DE=20,700:E=3,1000:E=2" judge pipe 1500
LOAD=start.st PLAY="190:RB" SHOTS=2340,2500,2880 POKE="190-2270:CE=10,190-2270:B5=1,190-2270:9F=0,190-2300/30:79F=20,2271-2300:CE=50" judge flag 3000
LOAD=start.st PLAY="190:RB$(for ((i = 1300; i < 2000; i += 50)); do echo -n " $i:RA $((i + 25)):R"; done)" SHOTS=1620,1740,1900,2100 POKE="3:750=60,3:770=1,3:772=0,190-1250:CE=F8,190-1250:B5=1,190-1250:9F=0,190-3000/30:79F=20,190-1250:57=28,1251-1500:CE=50,1251-1500:9F=0" judge castle 2300
PLAY="" SHOTS=60,900,1400 judge title 1700
montage -label '%f' stop_*.ppm -tile 8x -geometry 320x180+2+2 tour.png 2> /dev/null; rm -f start.st stop_*.ppm log.txt
