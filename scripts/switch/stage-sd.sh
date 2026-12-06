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
switch_dir=$sd_root/switch
data_dir=$switch_dir/dxx-rebirth-data
for game in d1x-rebirth d2x-rebirth; do
    test -s "$nro_dir/$game.nro" || { echo "Missing $nro_dir/$game.nro" >&2; exit 1; }
done
bash "$repo/scripts/switch/stage-midi.sh" "$sd_root"
for game in d1x-rebirth d2x-rebirth; do
    install -Dm644 "$nro_dir/$game.nro" "$switch_dir/$game.nro"
done
install -Dm644 "$repo/COPYING.txt" "$data_dir/licenses/COPYING.txt"
install -Dm644 "$repo/GPL-3.txt" "$data_dir/licenses/GPL-3.txt"
install -Dm644 "$repo/INSTALL.markdown" "$data_dir/INSTALL.markdown"
install -Dm644 "$repo/Documentation/switch.md" "$data_dir/Documentation/switch.md"
