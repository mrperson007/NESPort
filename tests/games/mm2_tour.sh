#!/bin/bash
# mm2_tour.sh PLAYER SCRATCH [MARGIN] : a tour through Mega Man 2 for the widescreen plug-in wide_mm2.c, by button scripts and pokes only.
# PLAYER: the game linked with tests/games/play.c. Prints the numbers of judge.py for each stop and leaves SCRATCH/tour.png (needs ImageMagick) to look at.
# Mega Man is held in mid-air above everything ($F9 = 1: "above the screen", where nothing touches him) and walks through each of the fourteen stages; at the
# end of the first room he is let go below the bottom, which is the way down, and goes on. Then: Wily's machine, the weapon menu, dying, the story and the castle.
P=$(readlink -f "$1"); S=$2; export NESPORT_WIDE=${3:-85}; export NESPORT_NOSLOW=${NESPORT_NOSLOW:-1}; HERE=$(cd "$(dirname "$0")" && pwd); mkdir -p "$S"; cd "$S" || exit 1; rm -f stop_*.ppm
judge() { # name frames
    OUT=stop_$1 FILM=film.bin:3 "$P" $2 2> log.txt; grep -h "jumped\|stopped\|RAM at" log.txt | cut -c1-90; printf '%-8s ' "$1"; python3 "$HERE/judge.py" film.bin 2> /dev/null | sed -n 1p; rm -f film.bin; }
air() { echo "$1-$2:F9=1,$1-$2:4A0=80,$1-$2:640=0,$1-$2:660=0"; }
M="100:S 105: 200:S 205: 300:S 305: 400:S 405:"; n=0
for way in L U R "U L" "U R" D "D L" "D R"; do B="$M"; t=450; for w in $way; do B="$B $t:$w $((t + 6)):"; t=$((t + 20)); done; PLAY="$B 520:S 526:" SAVE=stage$n.st "$P" 1200 2> /dev/null; n=$((n + 1)); done
for ((n = 8; n < 14; n++)); do PLAY="$M 520:S 526:" POKE="450:9A=FF,450:9B=7,560:2A=$(printf %X $n)" SAVE=stage$n.st "$P" 2700 2> /dev/null; done
for ((n = 0; n < 14; n++)); do
    F=1300; [ $n = 1 ] || [ $n = 6 ] || [ $n = 8 ] && F=2000
    LOAD=stage$n.st PLAY="2:R" POKE="1-9999:6C0=1C,$(air 3 $F),$((F + 1)):F9=0,$((F + 1)):2C=6,$((F + 1)):4A0=F0,$(air $((F + 160)) 9999)" SHOTS=300,900,$((F + 130)),$((F + 400)) judge stage$n $((F + 600)); done
LOAD=stage12.st PLAY="400:R 420: 440:B 446: 460:B 466:" POKE="1-300:BC=FF,5:AD=7E,5:B3=0,1-9999:6C0=1C" SHOTS=200,600 judge machine 900
LOAD=stage0.st PLAY="2:R 40:S 45: 160:B 165: 200:R" POKE="1-9999:6C0=1C" SHOTS=90,260 judge menu 300
LOAD=stage2.st PLAY="2:R" POKE="1:A8=2,100:4A0=F0,100:2C=6" SHOTS=110,320,600 judge dying 620
SHOTS=400,2100,2580 judge story 2600
PLAY="$M 520:S 526:" POKE="450:9A=FF,450:9B=7" SHOTS=1460,1900 judge castle 2100
montage -label '%f' stop_*.ppm -tile 6x -geometry 320x180+2+2 tour.png 2> /dev/null; rm -f stage*.st stop_*.ppm log.txt
