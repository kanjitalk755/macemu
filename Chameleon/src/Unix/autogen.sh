#!/bin/sh
# Generate configure & config.h.in for Chameleon (Unified Basilisk II + SheepShaver)

DIE=0
PROG="Chameleon"

(autoconf --version) < /dev/null > /dev/null 2>&1 || {
    echo "You must have autoconf installed to compile $PROG."
    DIE=1
}
(aclocal --version) < /dev/null > /dev/null 2>&1 || {
    echo "You must have automake/aclocal installed to compile $PROG."
    DIE=1
}
if test "$DIE" -eq 1; then
    exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
M4_DIR="${SCRIPT_DIR}/../../../BasiliskII/src/Unix/m4"

if test -z "$ACLOCAL_FLAGS"; then
    ACLOCAL_FLAGS="-I `aclocal --print-ac-dir` -I ${M4_DIR}"
fi

echo " + Running aclocal..." && aclocal $ACLOCAL_FLAGS && \
echo " + Running autoheader..." && autoheader && \
echo " + Running autoconf..." && autoconf

rm -f config.cache

if [ x"$NO_CONFIGURE" = "x" ]; then
    CACHE_FLAG="-C"
    for arg in "$@"; do
        case "$arg" in
        -C|--config-cache|--cache-file|--cache-file=*) CACHE_FLAG="" ;;
        esac
    done
    echo " + Running ./configure $CACHE_FLAG $@"
    ./configure $CACHE_FLAG "$@"
fi
