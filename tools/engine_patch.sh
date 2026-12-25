#!/bin/sh
# Optional downstream export. Builds use the checked-in source directly.
set -eu
cd "$(dirname "$0")/.."
base=$(sed -n 's/^BASE_COMMIT = "\([0-9a-f]*\)"$/\1/p' install.py)
if [ -z "$base" ] || ! git cat-file -e "$base^{commit}" 2>/dev/null; then
    echo "The engine patch requires the full OXCE3D Git history (see BUILDING.md)." >&2
    exit 1
fi
printf 'OpenXcom3D engine changes relative to OXCE\nBase commit\n%s\n\n' "$base"
git diff --binary --full-index --no-renames --no-ext-diff "$base" HEAD -- \
    CMakeLists.txt CMakePresets.json cmake src libs bin res mod/OpenXcom3D
