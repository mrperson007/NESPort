#!/bin/bash
# smb2_tour.sh PLAY [OUTDIR] [MARGIN]: goes through many areas of Super Mario Bros. 2 with scripts of buttons and prints what judge.py says of the
# sides. PLAY is the game linked with play.c. With OUTDIR it also leaves pictures there. Each line: level-area page, seconds of running, then
# the numbers. Vertical areas never scroll sideways, so judge.py can't compare them ("not judged 100%"): look at their pictures.
play=$1; out=$2; export NESPORT_WIDE=${3:-85}; here=$(cd "$(dirname "$0")" && pwd); t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
[ -x "$play" ] || { sed -n 2,4p "$0"; exit 1; }
start="150:S 156: 300:S 306: 420:A 426:"
run="700:R"; for ((i = 740; i < 3400; i += 60)); do run="$run $i:RB $((i + 25)):RBA $((i + 50)):RB"; done
hurt=""; for ((i = 600; i < 3400; i += 100)); do hurt="$hurt,$i:4e0=ff,$i:4c2=3f,$i:4c3=2"; done   # star and full health
go() { # name, level 0-19, area, page, buttons after 700, frames, more pokes: the area is chosen while the title card shows
    local l=$(printf %x $2) p="" w=$(($2 / 3)) q
    for q in 531=$l 532=$3 533=$4 534=0 4e7=$l 4e8=$3 4e9=$4 4ea=0 635=$w; do p="$p,560:$q"; done
    PLAY="$start $5" POKE="${p#,}$hurt$7" FILM="$t/f:4" SHOTS="${out:+$((${6} / 2)),$(($6 - 10))}" OUT="$out/$1" "$play" $6 2>/dev/null || echo "$1: STOPPED WITH AN ERROR"
    printf '%-22s %s\n' "$1" "$(python3 "$here/judge.py" "$t/f" | sed -n 1p)"
}
[ -n "$out" ] && mkdir -p "$out"
for a in "0 2" "0 5" "1 0" "2 0" "2 3" "3 0" "4 1" "5 1" "5 5" "7 0" "8 7" "9 0" "10 1" "11 1" "12 1" "13 1" "14 2" "15 0" "16 1" "17 2" "19 1"; do set -- $a; go "$(($1 / 3 + 1))-$(($1 % 3 + 1))_area$2" $1 $2 0 "$run" 2000; done
fall="700:R 760:RB 800:L 900:LB 1000:R 1100:RBA 1150:R 1200:D 1300:LB"
for a in "0 0 0" "0 1 2" "2 2 3" "5 3 3" "6 1 4" "8 5 1" "14 3 3" "18 3 2" "19 7 1"; do set -- $a; go "$(($1 / 3 + 1))-$(($1 % 3 + 1))_area$2_vertical" $1 $2 $3 "$fall" 1400; done
go subspace 0 2 1 "700:R 800: 1000:L 1100:R" 1300 ",900:534=4,900:628=2,900:4b7=ff"
go jar 3 0 2 "700:R 800: 1000:L 1060:R" 1300 ",900:534=2,900:4ee=1,900:628=1"
go pause 0 2 1 "700:R 800: 900:S 905: 1000:S 1005: 1050:R" 1300
go bonus_chance 0 2 1 "700:R 800: 1100:A 1106: 1160:A 1166: 1200:A 1206:" 1400 ",900:4ec=3,890:62b=3"
for a in "2 4 1" "5 6 1" "8 8 1" "11 7 0" "14 5 1" "17 6 1"; do set -- $a; go "boss_$(($1 / 3 + 1))-$(($1 % 3 + 1))" $1 $2 $3 "700:R 760:L 800:LB 900:R" 1200; done
