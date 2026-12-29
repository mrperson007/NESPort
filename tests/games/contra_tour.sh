#!/bin/bash
# contra_tour.sh PLAYER SCRATCH [MARGIN] : a tour through Contra for the widescreen plug-in wide_contra.c, by button scripts and pokes only.
# PLAYER: the game linked with tests/games/play.c. Prints the numbers of judge.py for each stop and leaves SCRATCH/tour.png (needs ImageMagick) to look at.
# Stops: all eight stages; the camera of those that go sideways is pushed on to the boss ($76), the climb goes by itself for a while ($75, which darkens it),
# the bases are cleared room by room ($37). Then a stage's end, the start of the last scene, and a pause. The player can't be hurt.
P=$(readlink -f "$1"); S=$2; export NESPORT_WIDE=${3:-85} NESPORT_NOSLOW=1; HERE=$(cd "$(dirname "$0")" && pwd); mkdir -p "$S"; cd "$S" || exit 1; rm -f stop_*.ppm
judge() { # name frames
    OUT=stop_$1 FILM=film.bin:6 "$P" $2 2> log.txt; [ $? = 0 ] || echo "$1: stopped"; grep -h "jumped\|RAM at" log.txt | cut -c1-90; printf '%-8s ' "$1"; python3 "$HERE/judge.py" film.bin | sed -n 1p; rm -f film.bin; }
for l in 0 1 2 3 4 5 6 7; do PLAY="30:S 36: 60:S 66: 200:S 206:" POKE="357-361:30=$l" SAVE=stage$l.st "$P" 612 2> /dev/null; done
SAFE="1-9000:B0=30,1-9000:32=9,1-9000:AA=3"
W=""; for ((i = 60; i < 5800; i += 60)); do W="$W $i:RB $((i + 10)):R $((i + 20)):RB $((i + 30)):RA $((i + 36)):R"; done
for s in "0 2976" "4 4864" "5 2976" "6 3488" "7 2464"; do set -- $s; LOAD=stage$1.st PLAY="$W" POKE="$SAFE,20-$2:76=2" SHOTS="10-$(($2 + 500))/$(($2 / 5))" judge stage$(($1 + 1)) $(($2 + 500)); done
for n in 150 630 1110 1590 2000; do LOAD=stage2.st PLAY="20:B" POKE="$SAFE,20-$n:75=2" SHOTS=$((n + 190)) judge climb$n $((n + 200)); done
C="$SAFE"; for ((i = 100; i < 1500; i += 170)); do C="$C,$i:37=1"; done
for l in 1 3; do LOAD=stage$l.st PLAY="90:U" POKE="$C" SHOTS=60,200,260,900,2300 judge base$l 2310; done
LOAD=stage0.st POKE="$SAFE,100:3B=1,100:2A=1" SHOTS=300,500 judge finish 600
LOAD=stage7.st POKE="$SAFE,100:3B=1,100:2A=1" SHOTS=800,1550 judge last 1600
LOAD=stage4.st PLAY="50:S 56:" SHOTS=80 judge pause 100
montage -label '%f' stop_*.ppm -tile 6x -geometry 320x180+2+2 tour.png 2> /dev/null; rm -f stage?.st stop_*.ppm log.txt
