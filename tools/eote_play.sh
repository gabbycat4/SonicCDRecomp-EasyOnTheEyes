#!/usr/bin/env bash
# Play normally with your own save and settings; the session is recorded so
# that it can be replayed exactly (fixed 16:9 picture).
#   tools/eote_play.sh BUILD LABEL
# Log in userdata/LABEL.log, buttons in userdata/logs.
set -u
cd "$(dirname "$(readlink -f "$0")")/.." || exit 1
[ $# -eq 2 ] || { sed -n 2,5p "$0"; exit 2; }
exe=$1/runtime/SonicCD
bios="SonicCD/Sega CD (U) - Model 1 v1.10 (1992).bin"
disc=$(ls build/owned-inputs/owned-*.sgcd 2>/dev/null | head -1)
ini=userdata/sonic-cd-settings.ini
for f in "$exe" "$bios" "$disc" "$ini"; do [ -f "$f" ] || { echo "Missing: $f"; exit 1; }; done
new=$(awk '/^\[/{s=$0}
  s=="[mods.widescreen]"&&/^enabled/{$0="enabled = 1"}
  s=="[mods.widescreen]"&&/^aspect/{$0="aspect = 16:9"}
  s=="[mods.diagnostics]"&&/^enabled/{$0="enabled = 1"} {print}' "$ini") && [ -n "$new" ] && printf '%s\n' "$new" > "$ini"
GENESIS_PRESENT_TIMING=1 SONIC_CD_LOADING_TRACE=userdata/$2-loading.jsonl \
  "$exe" --bios "$bios" --disc "$disc" --backup userdata/sonic-cd.brm --settings "$ini" > "userdata/$2.log" 2>&1
echo "Game ended with code $?"
# What the recording was made with, for exact replays later.
rec=$(sed -n 's/^Input recording: //p' "userdata/$2.log" | head -1)
choice() { sed -n "s/^$1 = //p" userdata/easy-on-the-eyes.ini 2>/dev/null | tr 'A-Z' 'a-z'; }
[ -n "$rec" ] && [ -f "$rec" ] && {
  [ "$(choice RampBackground)" = original ] && echo EOTE_RAMP=original || echo EOTE_RAMP=calm
  [ "$(choice Processor)" = original ] && echo EOTE_PROCESSOR=original || echo EOTE_PROCESSOR=fast
} > "$rec.rules"
grep -aE '^Input recording|^Sega CD frames=|^\[SMOOTH\]|^\[LAYERS\]|^\[PROCESSOR\]|^\[SOFTEN\]' "userdata/$2.log"
