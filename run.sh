#!/usr/bin/env bash
# Run build/EBOOT.PBP in the PPSSPP emulator.
#   ./run.sh            open PPSSPP with a window (you play it)
#   ./run.sh log [SEC]  no window: run SEC seconds (default 30) and print
#                       what the game wrote to its console, for pasting into a chat
# The game and its data files are placed in PPSSPP's memory stick as
# PSP/GAME/SRB2TEST. Data files are symlinks to bin/Release, so nothing is copied.
set -u
cd "$(dirname "$0")"
ROOT=$PWD
DATA="$ROOT/bin/Release"
MS="${PPSSPP_MEMSTICK:-$HOME/.config/ppsspp/PSP}"
GAME="$MS/GAME/SRB2TEST"

[ -f build/EBOOT.PBP ] || { echo "No build/EBOOT.PBP yet - run ./build.sh first"; exit 1; }

mkdir -p "$GAME"
for f in srb2.srb sonic.plr tails.plr knux.plr auto.wpn bomb.wpn home.wpn rail.wpn \
	infn.wpn drill.dta soar.dta zim.dta music.dta; do
	[ -f "$DATA/$f" ] && ln -sf "$DATA/$f" "$GAME/$f"
done
cp build/EBOOT.PBP "$GAME/EBOOT.PBP"
cp "$DATA/config.cfg" "$GAME/config.cfg"   # fresh copy: the game rewrites it on exit

if [ "${1:-}" = log ]; then
	secs="${2:-30}"
	cp build/srb2 "$GAME/srb2.elf"   # the headless runner loads the raw ELF
	echo "Running for $secs s without a window..."
	( cd "$GAME" && timeout $((secs + 30)) PPSSPPHeadless ./srb2.elf -r . \
		--timeout="$secs" --graphics=software -l ) > build/run.log 2>&1
	# Keep what the game itself printed, plus emulator errors and crashes
	grep -E '^I (stdout|stderr):|^E |[Cc]rash|[Ee]xception' build/run.log \
		| grep -vE 'CreateDir|Restored ' | sed -E 's/^I (stdout|stderr): //' | tail -60
	echo "(full emulator log: build/run.log)"
else
	PPSSPPSDL "$GAME/EBOOT.PBP"
fi
