#!/usr/bin/env bash
# Replays recordings without a window, takes every stage picture apart into
# layers and checks that they make exactly the game's own picture again.
#   tools/eote_layers.sh BUILD RECORDING...
# A recording runs by its own rules (NAME.replay.rules). To try another one,
# put it in front, for example: env EOTE_PROCESSOR=fast tools/eote_layers.sh ...
# Writes to userdata/measure/layers. Never touches the real save or settings.
set -u
cd "$(dirname "$(readlink -f "$0")")/.." || exit 1
[ $# -ge 2 ] || { sed -n 2,8p "$0"; exit 2; }
exe=$1/runtime/SonicCD; shift
. tools/eote_rules.sh
bios="SonicCD/Sega CD (U) - Model 1 v1.10 (1992).bin"
disc=$(ls build/owned-inputs/owned-*.sgcd 2>/dev/null | head -1)
out=userdata/measure/layers; mkdir -p "$out" || exit 1
for rec in "$@"; do
  for f in "$exe" "$bios" "$disc" "$rec" "$rec.sav" "$rec.config.ini"; do
    [ -f "$f" ] || { echo "Missing: $f"; exit 1; }
  done
  name=$(basename "$rec" .replay) log=$out/$(basename "$rec" .replay).log
  n=$(awk '$1=="I"&&$2>m{m=$2} END{print m+1}' "$rec")
  cp -f "$rec.sav" "$out/run.brm"
  awk '/^\[/{s=$0} s=="[mods.diagnostics]"&&/^enabled/{$0="enabled = 0"} {print}' "$rec.config.ini" > "$out/run.ini"
  echo "$name: $n frames, please wait"
  pictures=$out/$name; mkdir -p "$pictures"
  read_rules "$rec"
  env "${rules[@]}" EOTE_LAYERS_PICTURES=$pictures EOTE_LAYERS_CHECK=$out/$name.csv LNG_TEST_HIDDEN=1 LNG_SCRIPT="wait:10;wait-ready;play" timeout 3000 "$exe" \
    --headless --frames "$n" --view-width 398 --bios "$bios" --disc "$disc" --backup "$out/run.brm" \
    --settings "$out/run.ini" --replay "$rec" > "$log" 2>&1
  echo "  ended with code $?"
  grep -aE '^\[LAYERS\]|^\[PROCESSOR\]|^Sega CD frames=|^Sega CD widescreen' "$log" | sed 's/ audio.*//;s/^/  /'
  grep -a '^\[MIDDLE\]' "$log" | tail -1 | sed 's/^/  /'
done
