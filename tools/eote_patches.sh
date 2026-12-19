#!/usr/bin/env bash
# Puts this fork's small additions into the engine's working tree. Run it
# before building; running it again does no harm. Nothing is committed inside
# external/, so "external/segacdrecomp" shows as modified: that is normal.
#   tools/eote_patches.sh
set -eu
cd "$(dirname "$(readlink -f "$0")")/.."
root=$PWD
apply() { # directory, patch
  cd "$root/$1"
  if git apply --reverse --check "$root/$2" 2>/dev/null; then echo "Already there: $2"
  elif git apply --check "$root/$2"; then git apply "$root/$2"; echo "Applied: $2"
  else echo "Does not fit: $2 (wrong or changed engine version)"; exit 1; fi
}
apply external/segacdrecomp patches/segacdrecomp-easy-on-the-eyes.patch
apply external/recomp-ui patches/recomp-ui-easy-on-the-eyes.patch
