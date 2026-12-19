#!/usr/bin/env bash
# Save state test, without a window: at chosen frames the machine is saved,
# played on, put back and played again; every frame must be the same.
#   tools/eote_state_test.sh BUILD STAGE_RECORDING LOOP_RECORDING
# Works on copies. Results in userdata/measure/state-test.
set -u
cd "$(dirname "$(readlink -f "$0")")/.." || exit 1
[ $# -eq 3 ] || { sed -n 2,6p "$0"; exit 2; }
exe=$1/runtime/SonicCD out=userdata/measure/state-test
bios="SonicCD/Sega CD (U) - Model 1 v1.10 (1992).bin"
disc=$(ls build/owned-inputs/owned-*.sgcd 2>/dev/null | head -1)
for f in "$exe" "$bios" "$disc" "$1/runtime/seed/sonic-cd.brm" "$2" "$2.sav" "$2.config.ini" "$3" "$3.sav"; do
  [ -f "$f" ] || { echo "Missing: $f"; exit 1; }
done
mkdir -p "$out"; bad=0
run() { # name, points, last frame, backup, more options...
  local name=$1 points=$2 last=$3 brm=$4; shift 4
  cp -f "$brm" "$out/run.brm"
  awk '/^\[/{s=$0} s=="[mods.diagnostics]"&&/^enabled/{$0="enabled = 0"} {print}' "$rec.config.ini" > "$out/run.ini"
  EOTE_STATE_SELFTEST=$points LNG_TEST_HIDDEN=1 LNG_SCRIPT="wait:10;wait-ready;play" timeout 1200 \
    "$exe" --headless --frames "$last" --view-width 398 --bios "$bios" --disc "$disc" \
    --backup "$out/run.brm" --settings "$out/run.ini" "$@" > "$out/$name.log" 2>&1
  echo "== $name (ended with code $?)"
  grep -a '^\[STATE\]' "$out/$name.log"
  grep -aq 'self-test PASSED' "$out/$name.log" || bad=1
}
rec=$2
run stage "700:300,2700:600,5350:400,7000:600,9600:500" 10400 "$2.sav" --replay "$2"
pads=()
for p in 600:10:0x80 1450:8:0x1 1466:8:0x2 1482:8:0x2 1498:8:0x4 1514:8:0x8 1530:8:0x10 1726:584:0x2 2310:1:0x80; do
  pads+=(--pad "$p")
done
run special "2320:200,2700:600" 3500 "$1/runtime/seed/sonic-cd.brm" "${pads[@]}"
run musicloop "7900:200" 8300 "$3.sav" --replay "$3"
# Two separate starts of the game: save a file in the first, load it in the second.
restart() { # name, setting
  cp -f "$2.sav" "$out/run.brm"
  EOTE_STATE_RESTART_TEST=$3 LNG_TEST_HIDDEN=1 LNG_SCRIPT="wait:10;wait-ready;play" timeout 1200 \
    "$exe" --headless --frames 3300 --view-width 398 --bios "$bios" --disc "$disc" \
    --backup "$out/run.brm" --settings "$out/run.ini" --replay "$2" > "$out/$1.log" 2>&1
  echo "== $1 (ended with code $?)"
  grep -a '^\[SLOTS\]' "$out/$1.log"
}
restart restart-save "$2" "save:2700:500:1:$out/restart.rec"
restart restart-load "$2" "load:1:$out/restart.rec"
grep -aq 'frames): PASS' "$out/restart-load.log" || bad=1
[ $bad -eq 0 ] && echo "ALL PASSED" || echo "NOT ALL PASSED"
