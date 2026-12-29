#!/bin/bash
# build.sh [windows|linux] : NESPort with its tools in build/<system>; for Windows also build/NESPort-windows.zip, ready to use. See README.md for what it needs.
set -e
S=${1:-windows}; cd "$(dirname "$0")/.."; B=$PWD/build/$S; mkdir -p "$B"; bash scripts/build-tools.sh $S
if [ $S = linux ]; then go build -o "$B/nesport" .; echo "Built $B/nesport"; exit; fi
export GOOS=windows GOARCH=amd64 CGO_ENABLED=0
go build -trimpath -ldflags "-s -w -H windowsgui" -o "$B/NESPort.exe" .
go build -trimpath -ldflags "-s -w" -o "$B/nesport-cli.exe" .
mkdir -p "$B/licenses"; cp dist/README.txt "$B/"; cp LICENSE "$B/licenses/NESPort-MIT.txt"; cp build/src/retrodisasm/LICENSE "$B/licenses/retrodisasm-Apache-2.0.txt"; cp build/src/tinycc/COPYING "$B/licenses/tinycc-LGPL-2.1.txt"
rm -rf build/NESPort build/NESPort-windows.zip; cp -r "$B" build/NESPort; (cd build && zip -qr NESPort-windows.zip NESPort); rm -rf build/NESPort
echo "Built build/NESPort-windows.zip"
