#!/bin/bash
# metroid_tour.sh PLAYER SCRATCH [MARGIN] : a tour through Metroid for the widescreen plug-in wide_metroid.c, by button scripts and pokes only.
# PLAYER: the game linked with tests/games/play.c. Prints the numbers of judge.py for each stop and leaves SCRATCH/tour.png (needs ImageMagick).
# Stops: corridors (H) and shafts (V) of all five areas, reached by making the game believe Samus has just gone through a door from the left;
# The way in isn't judged (it comes from a room that isn't there). Also real doors both ways, both bosses' rooms, the big brain, a lift, pause, title. At a door judge.py counts the rock shown instead of the next room as WRONG.
P=$(readlink -f "$1"); S=$2; export NESPORT_WIDE=${3:-85} NESPORT_NOSLOW=${NESPORT_NOSLOW:-1}; HERE=$(cd "$(dirname "$0")" && pwd); mkdir -p "$S"; cd "$S" || exit 1; rm -f stop_*.ppm
judge() { # name frames
    OUT=stop_$1 FILM=film.bin:3 "$P" $2 2> log.txt || echo "$1: STOPPED WITH AN ERROR"; grep -h "jumped\|RAM at\|stopped" log.txt | cut -c1-90; printf '%-14s ' "$1"; tail -c +$((${SKIP:-0} * (292 + 960 * (256 + 2 * NESPORT_WIDE)) + 1)) film.bin > f2.bin; python3 "$HERE/judge.py" f2.bin | sed -n 1p; rm -f f2.bin; rm -f film.bin; }
B=(2 3 5 4 6); PLAY="150:S 156: 300:S 306:" SAVE=area0.st "$P" 900 2> /dev/null
for a in 1 2 3 4; do LOAD=area0.st POKE="3:74=1$a,3:24=${B[a]},3:1E=0" SAVE=area$a.st "$P" 700 2> /dev/null; done
W="215:R"; for ((i = 230; i < 1100; i += 40)); do W="$W $i:RA $((i + 18)):R $((i + 25)):RB $((i + 28)):R"; done
for ((i = 1100; i < 1600; i += 40)); do W="$W $i:LA $((i + 18)):L $((i + 25)):LB $((i + 28)):L"; done
go() { # name area column row H|V frames buttons Samus-x Samus-y more-pokes
    LOAD=area$2.st SKIP=60 PLAY="$7" SHOTS=${SHOTS:-60,190,$(($6 / 2)),$(($6 - 10))} judge $1 $6; }
at() { # the pokes for go()
    local h=20; [ $4 = V ] && h=10; printf '3:50=%X,3:4F=%X,' $(($2 - 1)) $3
    echo "3:49=3,3:FA=47,3:FD=0,3:FC=0,3:57=1,3:58=$h,3:56=1,3:6C=0,3:6D=0,3:5A=FF,3:300=5,3:59=1,200:30C=1,200:30E=${5:-80},200:30D=${6:-80},200:51=${5:-80},200:52=${6:-80},4-250/20:107=69,4-250/20:106=90,3:6878=FF,3:6879=99,3:687A=99"; }
for r in "0 7 14 H" "0 3 14 H" "0 6 16 V" "0 7 18 H" "1 14 11 H" "1 23 14 H" "1 14 14 H" "1 26 21 H" "1 14 3 H" "1 22 9 V" "2 8 21 H" "2 2 22 H" "2 8 24 H" "2 7 22 V" "2 8 26 H" "3 4 7 H" "3 7 7 H" "3 3 5 V" "4 26 21 H" "4 18 25 H" "4 19 27 H" "4 25 20 V" "4 15 30 H"; do
    set -- $r; POKE="$(at $r)" go "$1_$2_$3" $1 $2 $3 $4 1600 "$W"; done
POKE="$(at 0 5 14 H C0 6C)" go door_right 0 5 14 H 700 "215:RB 220:R 230:RB 233:R 245:RB 248:R 440:"
POKE="$(at 0 6 14 V 40 6C)" go door_left 0 6 14 V 700 "215:LB 220:L 230:LB 233:L 245:LB 248:L 470:"
POKE="$(at 0 7 18 H 80 60)" go lift 0 7 18 H 900 "260:D 700:"
POKE="$(at 3 3 11 H)" go brain 3 3 11 H 900 "215:L 300:LB 303:L 330:LB 333:L 500:R"
POKE="$(at 2 8 29 H)" go kraid 2 8 29 H 700 "215:R"
POKE="$(at 4 17 29 H)" go ridley 4 17 29 H 700 "215:L"
POKE="$(at 1 23 14 H),300:106=0,300:107=0" go dead 1 23 14 H 900 "215:R 700:S 706:"
POKE="$(at 1 23 14 H)" go pause 1 23 14 H 700 "215:R 300: 400:S 406: 500:S 506: 520:R"
PLAY="150:S 156:" SHOTS=100,250 judge title 300
montage -label '%f' stop_*.ppm -tile 6x -geometry 320x180+2+2 tour.png 2> /dev/null; rm -f area?.st log.txt; [ -n "$KEEP" ] || rm -f stop_*.ppm
