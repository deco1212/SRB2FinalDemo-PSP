#!/usr/bin/env bash
# Build SRB2 for PSP into build/EBOOT.PBP.
#   ./build.sh          build (only changed files are recompiled)
#   ./build.sh clean    delete build/ and rebuild everything
#   ./build.sh profile  build with the frame-time profiler (see src/psp/i_pspprof.h)
#   ./build.sh hw       build with the GE hardware renderer (hardware/r_psp), work in progress
#   ./build.sh hwprofile  hardware renderer plus the profiler (writes profile.txt)
#   ./build.sh crumbs   build that writes crumbs.txt to the game folder, to find where a
#                       crash on a real PSP happens (see src/psp/i_pspcrumb.h)
# The full compiler output goes to build/build.log; on failure only the
# errors are printed, so they can be pasted straight into a chat.
set -u
cd "$(dirname "$0")"

if ! command -v psp-config >/dev/null 2>&1; then
	[ -x /opt/pspdev/bin/psp-config ] && export PATH=/opt/pspdev/bin:$PATH
fi
if ! command -v psp-config >/dev/null 2>&1; then
	echo "PSP toolchain not found. Install it: https://pspdev.github.io/installation.html"
	exit 1
fi

[ "${1:-}" = clean ] && rm -rf build
OBJ=obj EXTRA= HW=NOHW=1
if [ "${1:-}" = profile ]; then
	OBJ=obj-profile EXTRA=PSP_PROFILE=1   # separate objects: the flag changes every file
fi
if [ "${1:-}" = hw ]; then
	OBJ=obj-hw HW=     # without NOHW=1: hardware renderer
fi
if [ "${1:-}" = hwprofile ]; then
	OBJ=obj-hwprofile HW= EXTRA=PSP_PROFILE=1   # hardware renderer with the profiler
fi
if [ "${1:-}" = crumbs ]; then
	OBJ=obj-crumbs EXTRA=PSP_CRUMBS=1     # same reason; breadcrumb log, see src/psp/i_pspcrumb.h
fi
mkdir -p build/$OBJ

echo "Building with toolchain at $(psp-config --pspdev-path) ..."
rm -f build/srb2   # relink every time: normal and profile builds share the output
make -C src -j"$(nproc)" SDL=1 PSP=1 $HW NOASM=1 CC=psp-gcc $EXTRA \
	OBJDIR=../build/$OBJ BIN=../build ../build/srb2 ../build/EBOOT.PBP \
	> build/build.log 2>&1   # paths relative to src/: make breaks on spaces
status=$?

if [ $status -ne 0 ]; then
	echo "BUILD FAILED. Errors (full log: build/build.log):"
	grep -E 'error|undefined reference|cannot find|multiple definition' build/build.log | sort -u | head -40
	exit $status
fi

echo "BUILD OK: build/EBOOT.PBP ($(grep -c 'warning:' build/build.log) compiler warnings, see build/build.log)"
