#!/bin/sh
# Native regression tests (Git Bash / MSYS / Linux). Needs the ROMs unpacked in roms/extracted.
set -e
cd "$(dirname "$0")/.."
mkdir -p build/native
for f in m6809 m6801 dd; do gcc -O2 -Wall -c src/$f.c -o build/native/$f.o; done
g++ -O2 -std=c++14 -c src/ym2151w.cpp -o build/native/ym2151w.o
g++ -O2 -std=c++14 -c src/ymfm/ymfm_opm.cpp -o build/native/ymfm_opm.o
gcc -O2 -c test/verify.c -o build/verify.o
g++ -o build/verify.exe build/verify.o build/native/m6809.o build/native/m6801.o build/native/dd.o build/native/ym2151w.o build/native/ymfm_opm.o
./build/verify.exe 12000 0
./build/verify.exe 12000 1
echo "all tests passed"
