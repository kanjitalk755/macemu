#!/bin/sh
# build_universal_app.sh - Build a macOS Universal Binary (.app) for
# BasiliskII, SheepShaver, or Chameleon from <App>/src/Unix.
# Requires Apple Silicon + Rosetta 2 and universal SDL2.framework.
# SPDX-License-Identifier: GPL-2.0-or-later

set -eu

if [ $# -lt 1 ] || [ $# -gt 2 ]; then
	echo "Usage: $0 <AppName> [entitlements.plist]" >&2
	exit 1
fi

APP="$1"
ENTITLEMENTS="${2:-}"

if [ "$(uname -s)" != "Darwin" ]; then
	echo "Error: universal_app is only supported on macOS." >&2
	exit 1
fi

if [ "$(uname -m)" != "arm64" ]; then
	echo "Error: universal_app requires Apple Silicon (arm64) with Rosetta 2." >&2
	exit 1
fi

if ! arch -x86_64 /usr/bin/true 2>/dev/null; then
	echo "Error: Rosetta 2 is required to build the x86_64 slice on Apple Silicon." >&2
	exit 1
fi

if [ ! -x ./configure ]; then
	echo "Error: ./configure not found in $(pwd). Run ./autogen.sh first." >&2
	exit 1
fi

if [ -n "$ENTITLEMENTS" ] && [ ! -f "$ENTITLEMENTS" ]; then
	echo "Error: entitlements file not found: $ENTITLEMENTS" >&2
	exit 1
fi

# Prevent inherited Make jobserver flags or stale per-arch flags from the
# parent Makefile from interfering with per-architecture configure/make runs.
unset MAKEFLAGS MFLAGS APP_FLAVOR CPPFLAGS CFLAGS CXXFLAGS LDFLAGS
MAKE="${MAKE:-make}"
JOBS="${JOBS:-$(sysctl -n hw.ncpu 2>/dev/null || echo 4)}"
EXTRA_FLAGS="${UNIVERSAL_CONFIGURE_FLAGS:-}"

# Auto-enable universal /Library/Frameworks/SDL2.framework unless the caller
# explicitly configured SDL flags in UNIVERSAL_CONFIGURE_FLAGS.
SDL_FLAGS=""
case " $EXTRA_FLAGS " in
	*" --enable-sdl-framework "*|*" --enable-sdl-framework="*|*" --disable-sdl-framework"*|*" --with-sdl3"*) ;;
	*)
		if [ -d /Library/Frameworks/SDL2.framework ]; then
			SDL_FLAGS="--enable-sdl-framework=yes"
			if [ "$APP" = "BasiliskII" ]; then
				SDL_FLAGS="$SDL_FLAGS --enable-sdl-video --enable-sdl-audio"
			fi
		fi
		;;
esac

USER_CPPFLAGS="${UNIVERSAL_CPPFLAGS:-}"
USER_CFLAGS="${UNIVERSAL_CFLAGS:-}"
USER_CXXFLAGS="${UNIVERSAL_CXXFLAGS:-}"
USER_LDFLAGS="${UNIVERSAL_LDFLAGS:-}"

TMPBASE="${TMPDIR:-/tmp}"
TMPBASE="${TMPBASE%/}"
STAGE_DIR="$(mktemp -d "${TMPBASE}/${APP}-universal.XXXXXX")"
cleanup() { rm -rf "$STAGE_DIR"; }
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

build_slice() {
	ARCH="$1"
	EXTRA_CPPFLAGS="$2"
	EXTRA_LDFLAGS="$3"

	echo "==> Building ${APP} (${ARCH})..."
	if [ -f Makefile ]; then
		"$MAKE" clean >/dev/null
	fi

	MIN_VER_FLAG=""
	if [ "$ARCH" = "x86_64" ]; then
		MIN_VER_FLAG="-mmacosx-version-min=${UNIVERSAL_X86_64_MIN_MACOS:-10.15}"
	elif [ "$ARCH" = "arm64" ]; then
		MIN_VER_FLAG="-mmacosx-version-min=${UNIVERSAL_ARM64_MIN_MACOS:-11.0}"
	fi

	SLICE_CPPFLAGS="${USER_CPPFLAGS}${EXTRA_CPPFLAGS:+ ${EXTRA_CPPFLAGS}}"
	SLICE_CFLAGS="-arch ${ARCH} ${MIN_VER_FLAG} -g -O2${USER_CFLAGS:+ ${USER_CFLAGS}}"
	SLICE_CXXFLAGS="-arch ${ARCH} ${MIN_VER_FLAG} -g -O2${USER_CXXFLAGS:+ ${USER_CXXFLAGS}}"
	SLICE_LDFLAGS="-arch ${ARCH} ${MIN_VER_FLAG}${USER_LDFLAGS:+ ${USER_LDFLAGS}}${EXTRA_LDFLAGS:+ ${EXTRA_LDFLAGS}}"

	CACHE_FILE=""
	if [ -n "${UNIVERSAL_CONFIG_CACHE_DIR:-}" ]; then
		mkdir -p "$UNIVERSAL_CONFIG_CACHE_DIR"
		CACHE_KEY="$(
			{
				sw_vers -productVersion 2>/dev/null || true
				clang --version 2>/dev/null | head -n 1 || true
				command -v gcc 2>/dev/null || true
				printf '%s\n' "$ARCH" "$SLICE_CPPFLAGS" "$SLICE_CFLAGS" "$SLICE_CXXFLAGS" "$SLICE_LDFLAGS" "$SDL_FLAGS" "$EXTRA_FLAGS"
				cat ./configure
			} | shasum -a 256 | cut -c1-16
		)"
		CACHE_FILE="${UNIVERSAL_CONFIG_CACHE_DIR}/${APP}-${ARCH}-${CACHE_KEY}.cache"
		for old in "${UNIVERSAL_CONFIG_CACHE_DIR}/${APP}-${ARCH}"-*.cache; do
			if [ -e "$old" ] && [ "$old" != "$CACHE_FILE" ]; then
				rm -f "$old"
			fi
		done
	fi

	# shellcheck disable=SC2086
	arch "-${ARCH}" ./configure \
		${CACHE_FILE:+"--cache-file=${CACHE_FILE}"} \
		CPPFLAGS="${SLICE_CPPFLAGS}" \
		CFLAGS="${SLICE_CFLAGS}" \
		CXXFLAGS="${SLICE_CXXFLAGS}" \
		LDFLAGS="${SLICE_LDFLAGS}" \
		$SDL_FLAGS $EXTRA_FLAGS

	arch "-${ARCH}" "$MAKE" -j"$JOBS"
	cp "${APP}" "${STAGE_DIR}/${APP}-${ARCH}"
	strip -x "${STAGE_DIR}/${APP}-${ARCH}"
}

HB_PREFIX="${HOMEBREW_PREFIX:-/opt/homebrew}"
ARM_CPPFLAGS=""
ARM_LDFLAGS=""
if [ -d "${HB_PREFIX}/include" ]; then
	ARM_CPPFLAGS="-I${HB_PREFIX}/include"
	ARM_LDFLAGS="-L${HB_PREFIX}/lib"
fi

# Build x86_64 first so the working tree finishes configured for native arm64.
build_slice x86_64 "" ""
build_slice arm64 "$ARM_CPPFLAGS" "$ARM_LDFLAGS"

echo "==> Packaging ${APP}.app (universal)..."
"$MAKE" "${APP}_app"
lipo -create \
	"${STAGE_DIR}/${APP}-arm64" \
	"${STAGE_DIR}/${APP}-x86_64" \
	-output "${APP}.app/Contents/MacOS/${APP}"

# Re-sign the bundle ad-hoc (required on Apple Silicon after strip/lipo; no
# paid Apple Developer key needed). SheepShaver and Chameleon pass a JIT
# entitlements plist ($2); BasiliskII omits it.
if [ -n "$ENTITLEMENTS" ]; then
	codesign --force --sign - --entitlements "$ENTITLEMENTS" "${APP}.app"
else
	codesign --force --sign - "${APP}.app"
fi

lipo -info "${APP}.app/Contents/MacOS/${APP}"
