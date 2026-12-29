#!/bin/bash
# noid_tour.sh PLAY_EXE OUTDIR [stages] : flies through the stages of Yo! Noid in the wide picture and prints judge.py's numbers.
# PLAY_EXE is play.c linked with the translated game; needs nothing else of it. NESPORT_WIDE (85) is the margin. Pictures: OUTDIR/<stage>_*.ppm
exe=$1; out=$2; stages=${3:-"1 2 3 4 5 6 7 8 9 a b c d e contest menu"}; here=$(dirname "$(readlink -f "$0")"); mkdir -p "$out"; export NESPORT_WIDE=${NESPORT_WIDE:-85}
in="150:S 156: 300:S 306:"                                    # title, story, map
pokes() { local r=$1 p=; shift; for a in "$@"; do p+=",$r:$a"; done; echo "$p"; }
run() { # name frames buttons pokes
    PLAY="$in $3" POKE="$4" FILM="$out/film:10" OUT="$out/$1" SHOTS="600-$2/300" "$exe" "$2" 2>/dev/null; echo "stage $1: $(python3 "$here/judge.py" "$out/film" | sed -n 1p)"; rm -f "$out/film"
}
for s in $stages; do
    level="190:a9=$s"; safe="e2=30 a8=40"                     # the clock stands still, nothing hurts
    fly="600=3 96=ff 95=0 70=2 71=7 $safe"                    # through walls, without stopping for contests
    case $s in
    contest) run $s 6500 "600:R $(for i in $(seq 4300 80 6500); do echo -n "$i:A $((i + 8)): "; done)" "190:a9=1$(pokes 600-4050 620=40 600=3 96=ff 95=0 $safe)" ;;
    menu)    run $s 2600 "600:R 700:RA 720:R 860:RA 880:R 1000:L 1200:S 1210: 1400:S 1410: 1500:RA 1520:R 1540:" "190:a9=1$(pokes 1800-2000 620=e8 600=3)" ;; # back, pause, lose a life
    d)       run $s 4000 "600:A" "$level$(pokes 600-4000 c4=1 c5=10 b0=1 96=ff 95=0 $safe)" ;; # up
    c)       run $s 3000 "600:R" "$level$(pokes 600-3000 620=b0 $fly)" ;;
    8|e)     run $s 5400 "600:R" "$level$(pokes 700-5400 620=60 600=3 a8=40)" ;;
    *)       run $s 5400 "600:R" "$level$(pokes 600-5400 620=40 $fly)" ;;
    esac
done
