#!/bin/sh
# Compare the exported tree in an isolated Git index. Never touch the working tree.
set -eu
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -f "$work/index" "$work/export.patch"; rmdir "$work"' EXIT
sh tools/engine_patch.sh > "$work/export.patch"
export GIT_INDEX_FILE="$work/index"
git read-tree "$(sed -n '3p' "$work/export.patch")"
git apply --cached "$work/export.patch"
git diff --cached --exit-code HEAD -- CMakeLists.txt CMakePresets.json cmake src libs bin res mod/OpenXcom3D
echo "Export reproduces the complete engine and mod."
