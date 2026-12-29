#!/bin/bash
# duck_tour.sh PLAYER SCRATCH [MARGIN] : a tour through DuckTales for the widescreen plug-in wide_duck.c, by button scripts and pokes only.
# PLAYER: the game linked with tests/games/play.c. Prints the numbers of judge.py for each stop and leaves SCRATCH/tour.png (needs ImageMagick) to look at.
# Stops: every land walked from its start; its second starting point; rooms all over it, reached by dropping the player through the
# floor above (the screen must have an odd number); a boss room, the bonus clouds, a land finished, all lands finished, game over, pause.
P=$(readlink -f "$1"); S=$2; export NESPORT_WIDE=${3:-85}; HERE=$(cd "$(dirname "$0")" && pwd); mkdir -p "$S"; cd "$S" || exit 1; rm -f stop_*.ppm
judge() { # name frames
    OUT=stop_$1 FILM=film.bin:3 "$P" $2 2> log.txt; grep -h "jumped\|RAM at" log.txt | cut -c1-90; printf '%-10s ' "$1"; python3 "$HERE/judge.py" film.bin | sed -n 1p; rm -f film.bin; }
hex() { printf %X $1; }
for l in 0 1 2 3 4; do
    B="150:S 156: 300:S 306:"; t=360; for ((i = 0; i < l; i++)); do B="$B $t:D $((t + 4)):"; t=$((t + 20)); done; B="$B 460:A 466:"; W=""; for ((i = 640; i < 1900; i += 50)); do W="$W $i:RA $((i + 22)):R"; done
    PLAY="$B $W" POKE="600:7D=FF" SHOTS=650,1000,1600 judge land$l 1900
    PLAY="$B" POKE="700:7E=$(hex $((0x8C + l)))" SAVE=second$l.st "$P" 1300 2> /dev/null
done
drop() { # land floor screen
    f=$(($2 - 1)); s=$3; i=$((f * 8 + s))
    LOAD=second$1.st PLAY="95:R 170:RA 185:R 250:L 330:LA 350:L" SHOTS=60,200,400 POKE="1:7D=FF,10:F1=$(hex $f),10:F2=0,10:F3=$s,10:730=$s,10:720=80,10:2D=$(hex $i),10:24=$(hex $((i + 1))),10:2C=$(hex $(((s + 1) & 7))),10:26=1F,10:29=1,10:38=1,10:640=E4,10:39=1,10:7B0=0,10:7C0=FE,10:780=4" judge $1_$2_$3 420; }
for r in "0 1 3" "0 2 1" "0 3 1" "0 4 5" "0 5 7" "0 6 3" "1 2 7" "1 4 3" "1 5 5" "1 6 1" "1 7 7" "2 1 1" "2 2 3" "2 2 7" "2 4 1" "2 5 7" "3 1 5" "3 2 1" "3 2 3" "3 4 7" "3 5 5" "4 1 3" "4 2 1" "4 3 3" "4 4 3" "4 5 7"; do drop $r; done
LOAD=second0.st POKE="20:7E=85" SHOTS=200,400 judge boss 420
LOAD=second0.st POKE="20:78=82" SHOTS=150 judge clouds 200
LOAD=second0.st PLAY="400:A 410:" POKE="20:78=81" SHOTS=100,500 judge finished 520
LOAD=second1.st PLAY="$(for ((i = 400; i < 1500; i += 60)); do echo -n " $i:A $((i + 5)):"; done) 1600:R" POKE="20:A0=1F,20:5D=1" SHOTS=600,1400,1900 judge all 1950
LOAD=second1.st POKE="20:361=0,20:7E=88" SHOTS=200,500 judge over 520
LOAD=second3.st PLAY="20:S 26: 100:S 106: 110:R" SHOTS=60,180 judge pause 200
montage -label '%f' stop_*.ppm -tile 6x -geometry 320x180+2+2 tour.png 2> /dev/null; rm -f second?.st stop_*.ppm log.txt
