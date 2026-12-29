#!/bin/bash
# castle_tour.sh PLAYER SCRATCH [MARGIN] : a tour through Castlevania for the widescreen plug-in wide_castle.c, by button scripts and pokes only.
# PLAYER: the game linked with tests/games/play.c. Prints the numbers of judge.py for each stop and leaves SCRATCH/tour.png (needs ImageMagick) to look at.
# Stops: title, gate and first steps; every stage from its start, walked with jumps and the whip, there and back; both floors from other screens; dying, pause.
P=$(readlink -f "$1"); S=$2; export NESPORT_WIDE=${3:-85} NESPORT_NOSLOW=${NESPORT_NOSLOW:-1}; HERE=$(cd "$(dirname "$0")" && pwd); mkdir -p "$S"; cd "$S" || exit 1; rm -f stop_*.ppm
judge() { # name frames
    OUT=stop_$1 FILM=film.bin:3 REPORT=rep.txt "$P" $2 2> log.txt; grep -h "jumped\|RAM at\|stopped" log.txt | cut -c1-90; printf '%-10s ' "$1"; python3 "$HERE/judge.py" film.bin | sed -n 1p; rm -f film.bin; }
hex() { printf %X $1; }
walk() { for ((i = $1; i < $2; i += 60)); do echo -n " $i:$3 $((i + 20)):$3B $((i + 26)):$3 $((i + 40)):${3}A $((i + 48)):$3"; done; }
SAFE="4000:5B=4,1-4000:45=40"
PLAY="150:S 156: 300:S 306: 420:S 426: 760:R" SHOTS=100,400,700,1000 judge start 1100
PLAY="150:S 156: 300:S 306:" SAVE=base.st "$P" 800 2> /dev/null
# each part of the castle has graphics of its own, loaded after the scene with the map; so go through that first
cp base.st part0.st; n=1; for e in 3 6 9 12 15; do POKE="5:28=$(hex $e),5:18=C,5:19=0,5:42=1,5:43=0,5:71=0" LOAD=base.st SAVE=part$n.st SHOTS=560,800 judge map$n 1100; n=$((n + 1)); done
for s in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18; do
    LOAD=part$((s ? (s - 1) / 3 : 0)).st POKE="5:28=$(hex $s),5:18=6,5:19=0,5:2A=9" SAVE=s$s.st "$P" 160 2> /dev/null
    case $s in 5|6|7|14|15|16|17|18) a=L b=R;; *) a=R b=L;; esac
    LOAD=s$s.st PLAY="$(walk 1 700 $a) $(walk 700 1100 $b)" POKE="1-$SAFE" SHOTS=201,501,1001 judge stage$s 1100
done
from() { # stage floor screen direction
    LOAD=s$1.st PLAY="1: 125:$4 $(walk 160 700 $4)" POKE="5:2F=$3,5:2E=0,5:2D=0,5:46=$2,5:19=0,5:3F=60,5:354=60,5:38C=$([ $4 = R ] && echo 60 || echo A0),5:47=0,120-$SAFE" SHOTS=301,601 judge $1_$2_$3 700; }
for r in "1 0 4 R" "2 0 0 R" "2 1 1 L" "3 0 1 R" "4 1 0 R" "5 1 1 R" "6 1 1 L" "7 1 1 R" "8 1 2 R" "9 0 4 R" "11 0 4 R" "12 0 2 R" "13 1 1 R" "14 1 2 L" "15 1 1 L" "16 0 3 L" "17 1 2 L" "18 1 1 L"; do from $r; done
LOAD=s1.st POKE="100:45=0,100:44=0" SHOTS=150,300,500 judge dying 520
LOAD=s1.st PLAY="20:R 100:S 106: 200:S 206:R" SHOTS=150,300 judge pause 320
LOAD=s18.st POKE="5:18=C,5:19=A" SHOTS=30,300,900 judge ending 1000
montage -label '%f' stop_*.ppm -tile 6x -geometry 320x180+2+2 tour.png 2> /dev/null; [ "$KEEP" ] || rm -f s?.st s1?.st base.st part?.st stop_*.ppm log.txt
