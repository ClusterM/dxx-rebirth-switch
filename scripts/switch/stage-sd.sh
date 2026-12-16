#!/usr/bin/env bash
# Stage the engines and their instrument bank, never the retail game data.
set -euo pipefail
repo=$(cd "$(dirname "$0")/../.." && pwd)
if (( $# > 2 )); then
    echo "Usage: $0 [SD_ROOT [NRO_DIR]]" >&2
    exit 2
fi
sd_root=${1:-"$repo/build/switch/sd"}
nro_dir=${2:-"$repo/build/switch"}
for game in d1x-rebirth d2x-rebirth; do
    test -s "$nro_dir/$game.nro" || { echo "Missing $nro_dir/$game.nro" >&2; exit 1; }
done
bash "$repo/scripts/switch/stage-midi.sh" "$sd_root"
for game in d1x-rebirth d2x-rebirth; do
    install -Dm644 "$nro_dir/$game.nro" "$sd_root/switch/$game/$game.nro"
done
install -Dm644 "$repo/COPYING.txt" "$sd_root/switch/dxx-rebirth/licenses/COPYING.txt"
install -Dm644 "$repo/GPL-3.txt" "$sd_root/switch/dxx-rebirth/licenses/GPL-3.txt"
install -Dm644 "$repo/INSTALL.markdown" "$sd_root/switch/dxx-rebirth/INSTALL.markdown"
install -Dm644 "$repo/Documentation/switch.md" "$sd_root/switch/dxx-rebirth/Documentation/switch.md"
