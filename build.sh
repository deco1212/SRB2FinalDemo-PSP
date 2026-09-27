#!/usr/bin/env bash
# Build SRB2 for PSP into build/EBOOT.PBP.
#   ./build.sh          build (only changed files are recompiled)
#   ./build.sh clean    delete build/ and rebuild everything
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
mkdir -p build/obj

echo "Building with toolchain at $(psp-config --pspdev-path) ..."
make -C src -j"$(nproc)" SDL=1 PSP=1 NOHW=1 NOASM=1 CC=psp-gcc \
	OBJDIR=../build/obj BIN=../build ../build/srb2 ../build/EBOOT.PBP \
	> build/build.log 2>&1   # paths relative to src/: make breaks on spaces
status=$?

if [ $status -ne 0 ]; then
	echo "BUILD FAILED. Errors (full log: build/build.log):"
	grep -E 'error|undefined reference|cannot find|multiple definition' build/build.log | sort -u | head -40
	exit $status
fi

echo "BUILD OK: build/EBOOT.PBP ($(grep -c 'warning:' build/build.log) compiler warnings, see build/build.log)"
