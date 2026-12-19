#!/usr/bin/env bash
# Replays a recorded session without a window or sound, as fast as it can, and
# reports how long one game frame takes in each part of it.
#   tools/eote_measure.sh BUILD WIDTH LABEL RECORDING FRAME...
# Writes to userdata/measure/LABEL. Never touches the real save or settings.
set -u
cd "$(dirname "$(readlink -f "$0")")/.." || exit 1
[ $# -ge 5 ] || { sed -n 2,6p "$0"; exit 2; }
build=$1 width=$2 label=$3 rec=$4; shift 4
exe=$build/runtime/SonicCD
bios="SonicCD/Sega CD (U) - Model 1 v1.10 (1992).bin"
disc=$(ls build/owned-inputs/owned-*.sgcd 2>/dev/null | head -1)
for f in "$exe" "$bios" "$disc" "$rec" "$rec.sav" "$rec.config.ini"; do
  [ -f "$f" ] || { echo "Missing: $f"; exit 1; }
done
out=userdata/measure/$label
mkdir -p "$out/end" || exit 1
view=(); [ "$width" -gt 320 ] && view=(--view-width "$width")
frames=("$@"); last=${frames[-1]}; prev_f=0 prev_us=0
echo "build=$build width=$width recording=$(basename "$rec")" | tee "$out/result.txt"
. tools/eote_rules.sh; read_rules "$rec"
for n in "${frames[@]}"; do
  cp -f "$rec.sav" "$out/run.brm"
  # Same settings as the session, but do not record the replay again.
  awk '/^\[/{s=$0} s=="[mods.diagnostics]"&&/^enabled/{$0="enabled = 0"} {print}' "$rec.config.ini" > "$out/run.ini"
  extra=(); [ "$n" = "$last" ] && extra=(--wav "$out/sound.wav" --dump "$out/end")
  log=$out/run-$n.log
  t0=$(date +%s%N)
  LNG_TEST_HIDDEN=1 LNG_SCRIPT="wait:10;wait-ready;play" timeout 1200 env "${rules[@]}" "$exe" --headless --frames "$n" \
    "${view[@]}" --bios "$bios" --disc "$disc" --backup "$out/run.brm" --settings "$out/run.ini" \
    --replay "$rec" "${extra[@]}" > "$log" 2>&1
  rc=$?
  us=$(( ($(date +%s%N) - t0) / 1000 ))
  if [ $rc -ne 0 ] || ! grep -aq "Sega CD frames=$n " "$log"; then
    echo "Run to frame $n did not finish (code $rc). Log: $log"; tail -5 "$log"; exit 1
  fi
  awk -v a="$prev_f" -v b="$n" -v u="$((us-prev_us))" 'BEGIN{m=u/1000/(b-a);
    printf "frames %6d to %6d: %7.2f s, %6.2f ms a frame (16.69 is full speed)%s\n",a,b,u/1e6,m,a?"":"  [includes starting up]"}' | tee -a "$out/result.txt"
  prev_f=$n prev_us=$us
done
grep -ahoE 'Sega CD frames=[0-9]+ Subclock=[0-9]+ nativeMain=[0-9]+ nativeSub=[0-9]+' "$out/run-$last.log" | tee -a "$out/result.txt"
