#!/usr/bin/env bash
# Opens the game in its window, goes to special stage 1 by itself (the original
# sound test code, buttons from the project's recipe) and times every picture.
#   tools/eote_special.sh BUILD LABEL
# Uses an empty save of its own. Results in userdata/measure/LABEL.
set -u
cd "$(dirname "$(readlink -f "$0")")/.." || exit 1
[ $# -eq 2 ] || { sed -n 2,5p "$0"; exit 2; }
exe=$1/runtime/SonicCD out=userdata/measure/$2
bios="SonicCD/Sega CD (U) - Model 1 v1.10 (1992).bin"
disc=$(ls build/owned-inputs/owned-*.sgcd 2>/dev/null | head -1)
for f in "$exe" "$1/runtime/seed/sonic-cd.brm" "$bios" "$disc" userdata/sonic-cd-settings.ini; do
  [ -f "$f" ] || { echo "Missing: $f"; exit 1; }
done
mkdir -p "$out/end"
cp -f "$1/runtime/seed/sonic-cd.brm" "$out/run.brm"
awk '/^\[/{s=$0} s=="[mods.diagnostics]"&&/^enabled/{$0="enabled = 0"} {print}' userdata/sonic-cd-settings.ini > "$out/run.ini"
pads=()
for p in 600:10:0x80 1450:8:0x1 1466:8:0x2 1482:8:0x2 1498:8:0x4 1514:8:0x8 1530:8:0x10 1726:584:0x2 2310:1:0x80; do
  pads+=(--pad "$p")
done
LNG_SCRIPT="wait:10;wait-ready;play" GENESIS_PRESENT_TIMING=1 SONIC_CD_LOADING_TRACE=$out/loading.jsonl \
  "$exe" --bios "$bios" --disc "$disc" --backup "$out/run.brm" --settings "$out/run.ini" \
  "${pads[@]}" --frames 4090 --wav "$out/sound.wav" --dump "$out/end" > "$out/run.log" 2>&1
echo "Game ended with code $?"
python3 - "$out" <<'P' | tee "$out/result.txt"
import json, re, sys
out = sys.argv[1]
t = []
for line in open(out + '/run.log', errors='replace'):
    if '[CD_PRESENT] sample=' in line:
        t.append([int(x) / 1e6 for x in re.findall(r'=(\d+)', line)[1:]])
if len(t) < 10:
    sys.exit('No timing found; see ' + out + '/run.log')
try:
    for line in open(out + '/loading.jsonl'):
        e = json.loads(line)
        if e['event'] == 'begin' and e['lba'] == 9940:
            print('Special stage loaded at frame', e['frame'])
except OSError:
    pass
print('full speed = 16.69 ms a picture')
for a in range(0, len(t) - 1, 300):
    b = min(a + 300, len(t) - 1)
    work = sorted(t[i + 1][0] - t[i][3] for i in range(a, b))
    print(f'frames {a:5d} to {b:5d}: {(t[b][3] - t[a][3]) / (b - a):7.2f} ms a picture, '
          f'work {work[len(work) // 2]:7.2f} ms, longest {work[-1]:7.2f} ms')
P
