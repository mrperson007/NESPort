#!/bin/bash
# zelda_tour.sh PLAYER SCRATCH [MARGIN] : a tour through The Legend of Zelda for the widescreen plug-in wide_zelda.c, by button scripts and pokes only.
# PLAYER: the game linked with tests/games/play.c. Prints the numbers of judge.py for each stop and leaves SCRATCH/tour.png (needs ImageMagick).
# Stops: screens all over the overworld ($EB says which one Link is leaving), walked right, up, left, down; both ends of the world; a cave; the menu;
# the first dungeon, its rooms right, left and up, coming back; other rooms of the sheet, among them dark ones; death; title. The first seconds after
# a jump aren't judged. Screens slid up and down can't be compared by judge.py ("not judged"): look at the pictures. In dungeons a room opens as one
# walks into it, which counts as blank and as hops.
P=$(readlink -f "$1"); S=$2; export NESPORT_WIDE=${3:-85} NESPORT_NOSLOW=${NESPORT_NOSLOW:-1}; HERE=$(cd "$(dirname "$0")" && pwd); mkdir -p "$S"; cd "$S" || exit 1; rm -f stop_*.ppm
judge() { # name frames; SKIP: pictures (every third frame) not judged
    OUT=stop_$1 FILM=film.bin:3 "$P" $2 2> log.txt || echo "$1: STOPPED WITH AN ERROR"; grep -h "jumped\|RAM at\|stopped" log.txt | cut -c1-90; printf '%-14s ' "$1"
    tail -c +$((${SKIP:-0} * (292 + 960 * (256 + 2 * NESPORT_WIDE)) + 1)) film.bin > f2.bin; python3 "$HERE/judge.py" f2.bin | sed -n 1p; rm -f film.bin f2.bin; }
START="150:S 156: 300:S 306: 420:A 426: 450:A 456: 480:s 486: 500:s 506: 520:s 526: 560:S 566: 700:S 706:"
PLAY=$START SAVE=over.st "$P" 1000 2> /dev/null
LOAD=over.st PLAY="1:R 200:" POKE="85:EB=36,300:70=70,300:84=8D" SAVE=down.st "$P" 310 2> /dev/null
LOAD=down.st PLAY="1:U 200:" POKE="3-900/20:66F=FF" SAVE=level.st "$P" 260 2> /dev/null
W="1:R 240:U 420:L 640:D 820:R 1000:L"; H="3-1400/20:66F=FF"
for r in 77 67 54 2A 1C 0B 72 21 44 5D 60 7E 0E 6F 1A; do LOAD=over.st SKIP=80 PLAY=$W POKE="2:EB=$r,$H" SHOTS=300,560,900,1190 judge over_$r 1200; done
LOAD=over.st PLAY="30:U 85: 380:D 460:" POKE="20:70=40,20:84=60" SHOTS=60,150,300,420,600 judge cave 620
LOAD=over.st PLAY="10:S 14: 200:S 204:" SHOTS=8,30,60,150,240 judge menu 320
LOAD=down.st PLAY="1:U 200:" SHOTS=30,70,120,170 judge stairs 260
LOAD=level.st PLAY="12:R 330:L 760:" POKE="10:84=8D,10:70=C0,$H" SHOTS=100,200,300,480,700 judge level_1 800
LOAD=level.st PLAY="12:U 300:D" POKE="3:66E=5,10:70=78,10:84=60,$H" SHOTS=60,120,280,340,420,600 judge key_door 640
for r in 42 53 6C 20 56; do LOAD=level.st SKIP=50 PLAY="12:R 330:L 760:" POKE="10:84=8D,10:70=C0,20:EB=$r,$H" SHOTS=100,150,300,480 judge room_$r 800; done
LOAD=over.st POKE="60:12=11,60:11=0,60:13=0" SHOTS=55,130,220,400,600 judge dead 620
SHOTS=100,250,700,1400 judge title 1500
montage -label '%f' stop_*.ppm -tile 6x -geometry 320x180+2+2 tour.png 2> /dev/null; rm -f over.st down.st level.st log.txt; [ -n "$KEEP" ] || rm -f stop_*.ppm
