#!/bin/sh
# Run the standalone C++ and launcher regressions without original game data.
set -eu
cd "$(dirname "$0")/../.."
for suite in tools/ci/check_*.py; do
    case "$suite" in
        */check_controller_macos.py|*/check_iso_display.py|*/check_juice.py) continue ;; # linked engine tests
    esac
    echo "$suite"
    python3 "$suite"
done
