#!/bin/bash
# build-tools.sh windows|linux : fetches the two programs NESPort uses, at fixed versions, and builds them into build/<system>/tools.
#   retrodisasm (Apache 2.0)  disassembly listing     needs Go
#   Tiny C Compiler (LGPL)    makes the .exe files    needs gcc and x86_64-w64-mingw32-gcc; Windows only, on Linux the system's gcc is used
set -e
RETRODISASM=7132f4e3efbec2b31e1556bc643e4f5521d9b73b
TINYCC=ec246b34fea6d0ff5851f954194a9cfa392067ce
S=${1:-windows}; cd "$(dirname "$0")/.."; ROOT=$PWD; T=$ROOT/build/$S/tools; X=$ROOT/build/src; mkdir -p "$T" "$X"
get() { # folder url commit
    [ -d "$X/$1/.git" ] || git init -q "$X/$1"; cd "$X/$1"
    [ "$(git rev-parse -q --verify HEAD 2>/dev/null)" = "$3" ] || { git fetch -q --depth 1 "$2" "$3"; git checkout -q -f FETCH_HEAD; }; }

get retrodisasm https://github.com/retroenv/retrodisasm $RETRODISASM
if [ $S = windows ]; then GOOS=windows GOARCH=amd64 CGO_ENABLED=0 go build -trimpath -ldflags "-s -w" -o "$T/retrodisasm.exe" .; else CGO_ENABLED=0 go build -trimpath -o "$T/retrodisasm" .; fi
[ $S = windows ] || exit 0

get tinycc https://github.com/TinyCC/tinycc $TINYCC
echo "#define TCC_VERSION \"$(cat VERSION)\"" > config.h
D="-DTCC_TARGET_PE -DTCC_TARGET_X86_64"; O=$T/tcc; rm -rf "$O"; mkdir -p "$O/lib" "$O/include" obj
x86_64-w64-mingw32-gcc -O2 -s -static -w $D -o "$O/tcc.exe" tcc.c
gcc -O2 -w $D -o obj/cross tcc.c -lm -ldl -lpthread      # the same compiler, running here, for its own small library
cp -r include/*.h win32/include/* tcclib.h "$O/include/"; cp COPYING "$O/"
for f in gdi32 kernel32 msvcrt user32 ws2_32; do cp win32/lib/$f.def "$O/lib/"; done; cp "$ROOT/scripts/winmm.def" "$O/lib/"
L=""; for f in lib/libtcc1.c win32/lib/{crt1,crt1w,wincrt1,wincrt1w,dllcrt1,dllmain,winex}.c win32/lib/chkstk.S lib/{alloca,alloca-bt}.S lib/stdatomic.c lib/atomic.S lib/builtin.c; do
    o=obj/$(basename ${f%.*}).o; obj/cross -B"$O" -I"$O/include" -c $f -o $o; L="$L $o"; done
obj/cross -ar "$O/lib/libtcc1.a" $L
