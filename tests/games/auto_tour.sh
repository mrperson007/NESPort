#!/bin/bash
# auto_tour.sh [-r RUNTIME_DIR] [-m MARGIN] [-o OUT_DIR] [GAME ...] : what widescreen does for games without a plug-in, as judge.py numbers.
# Links each game's translated code (made by translate.sh, in GAMES/<name>/obj; homebrew in HB/<name>/obj) with the runtime, plays a short script and judges the film.
# OUT_DIR/<game>.png gets the worst pictures. NOPLUG=0 leaves the plug-ins on. EXTRA: more gcc flags.
D=$(cd "$(dirname "$0")" && pwd); R=$D/../../runtime; M=85; O=/tmp/auto_tour; GAMES=${GAMES:?set GAMES to a folder with <game>/obj}; HB=${HB:-/nonexistent}
while getopts r:m:o: f; do case $f in r) R=$OPTARG;; m) M=$OPTARG;; o) O=$OPTARG;; esac; done; shift $((OPTIND - 1)); mkdir -p "$O"
hop() { for ((i = $1; i < $2; i += 100)); do echo -n "$i:${3}A $((i + 30)):$3 "; done; } # runs that way and jumps now and then
door() { for ((i = $1; i < $2; i += 14)); do echo -n "$i:R $((i + 7)): $((i + 10)):U "; done; }
play() { case $1 in
  smb3) N=2600; P="150:S 156: 300:S 306: 420:S 426: 560:A 566: 640:R 650: 720:U 730: 800:A 806: 1000:R $(hop 1048 1900 R) 1900:L 2100:R $(hop 2200 2600 R)";;
  smb2) N=2700; P="150:S 156: 300:S 306: 420:A 426: 560:S 566: 700:A 706: 800:R 1010: 1080:R 1130: 1150:U $(door 1160 1330) 1330: 1420:R $(hop 1500 1950 R) 1950:L 2050:R $(hop 2100 2700 R)";;
  duck) N=2300; P="150:S 156: 300:S 306: 420:A 426: 520:R $(hop 590 960 R) 960:L 1040:R $(hop 1100 2300 R)";;
  noid) N=2500; P="150:S 156: 300:S 306: 700:A 706: 800:R $(hop 900 1500 R) 1500:L 1600:R $(hop 1700 2500 R)";;
  punch) N=2000; P="150:S 156: 300:S 306: 420:S 426: 560:S 566: 700:S 706: 800:S 806: 1100:S 1106: 1300:S 1306: 1500:A 1510: 1600:B 1610: 1700:L 1710: 1800:A 1810:";;
  scrolltest) N=700; P="60:R 300:L 420:R 500:D 560:RD 620:U";;
  *) N=1500; P="60:S 66: 150:A 156: 250:S 256: 350:A 356: 450:R $(hop 600 1000 R) 1000:L 1200:R";;
esac; }
for g in ${@:-smb3 smb2 duck noid punch scrolltest $(cd "$HB" 2>/dev/null && ls -d */obj/data.o | sed 's,/.*,,' | grep -v scrolltest)}; do
  if [ -d "$HB/$g" ]; then G=$HB/$g; else G=$GAMES/$g; fi; play $g
  gcc -w -O2 $EXTRA -I"$R" -o "$O/$g.bin" "$R/hw.c" "$D/play.c" $G/obj/{game,spare,ramcode,data}.o -lm || continue
  NESPORT_NOPLUG=${NOPLUG-1} NESPORT_WIDE=$M PLAY="$P" FILM="$O/$g.film:3" REPORT="$O/$g.report" "$O/$g.bin" $N; echo "$g: $(python3 "$D/judge.py" "$O/$g.film" "$O/$g.png" | sed -n 1p)"; rm -f "$O/$g.film"
done
