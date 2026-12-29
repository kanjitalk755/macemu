#!/bin/bash
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
c++ -std=c++17 -O2 -pthread flags_test.cpp -o "$tmp/flags"
"$tmp/flags"
cp wake_test.cpp gate.c test.cpp "$tmp"
cd ../..
mkdir -p "$tmp/BasiliskII/src/Unix" "$tmp/SheepShaver/src/MacOSX/config"
cp BasiliskII/src/Unix/ether_unix.cpp "$tmp/BasiliskII/src/Unix/"
cp -R BasiliskII/src/slirp "$tmp/BasiliskII/src/"
cp SheepShaver/src/MacOSX/config/config-macosx-aarch64.h "$tmp/SheepShaver/src/MacOSX/config/"
cd "$tmp"
src=BasiliskII/src/slirp
sed -n "/^static unsigned ss_pending/,/End WAKE/p" BasiliskII/src/Unix/ether_unix.cpp | sed "s/^#if defined(__APPLE__).*/#if 1/" >wake.inc
g++ -std=c++11 -pthread wake_test.cpp -o wake_test
./wake_test
sed -n "/^static bool ss_rx,/,/End RX helpers/p" BasiliskII/src/Unix/ether_unix.cpp > rx.inc
sed -n '/^extern "C" { .*RX counters/,/^void \*slirp_receive_func(void \*arg)$/p' BasiliskII/src/Unix/ether_unix.cpp | sed '$d' >worker.inc
grep '^#define HAVE_' SheepShaver/src/MacOSX/config/config-macosx-aarch64.h |grep -vE 'APPLE|MACH|DARWIN|MACOS|SOCKADDR|BSD|ENDIAN|SA_LEN|FILIO' > config.h
gcc -std=gnu99 -O2 -I. -I"$src" -c gate.c "$src"/*.c
g++ -std=c++11 -DHAVE_SLIRP -pthread -I"$src" test.cpp *.o -o test
unset SS_SLIRP_TIMER SS_SLIRP_HIGH SS_SLIRP_DEEP SS_SLIRP_STATS SS_SLIRP_BIG
./test
SS_SLIRP_BIG=1 ./test
SS_SLIRP_BIG=1 SS_SLIRP_HIGH=1 ./test
SS_SLIRP_BIG=1 SS_SLIRP_DEEP=1 ./test
SS_SLIRP_BIG=1 SS_SLIRP_DEEP=1 SS_SLIRP_HIGH=1 SS_SLIRP_STATS=1 ./test
SS_SLIRP_TIMER=1 SS_SLIRP_BIG=1 SS_SLIRP_DEEP=1 SS_SLIRP_HIGH=1 SS_SLIRP_STATS=1 ./test
