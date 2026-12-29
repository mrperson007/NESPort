#!/bin/sh
# usage: build.sh OUTDIR - assembles the test pictures for the "no sprite limit" option (needs ca65). Run each with NESPORT_NOLIMIT=0 and 1.
# lim*: 8 of 16 faces become 16; the four rows below (deliberately masked) must stay the same.
# before: 5 + 1 faces stay, 8 become 10. latch9 (MMC2): one white square is added and no face may turn white.
cd "$(dirname "$0")" && o=$1 && b() { n=$1; s=$2; c=$3; shift 3; ca65 "$@" -o "$o/$n.o" "$s" && ld65 -C $c -o "$o/$n.nes" "$o/$n.o"; }
b lim8 lim.s nrom.cfg; b lim16 lim.s nrom.cfg -D TALL=1; b limpal lim.s nrom.cfg -D PAL=1; b limpal16 lim.s nrom.cfg -D PAL=1 -D TALL=1; b before lim2.s nrom.cfg
sed 's/^\.segment "CODE"/.segment "PADS"\n.res 1\n.segment "CODE"/' lim2.s > "$o/lim9.s" && b latch9 "$o/lim9.s" m9.cfg -I . -D MAPPER=9
