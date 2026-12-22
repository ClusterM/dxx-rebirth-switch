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

# Show players where their files go. The game lists only .dem demos and
# .msn/.mn2 missions, so these notes never appear in the game.
note() {
    install -d "$(dirname "$1")"
    cat > "$1"
}
note "$data_dir/d1/PUT-DESCENT-1-FILES-HERE.txt" <<'TEXT'
Copy the Descent game files here:

  descent.hog
  descent.pig

The file names are not case-sensitive. The shareware version works too.
TEXT
note "$data_dir/d2/PUT-DESCENT-2-FILES-HERE.txt" <<'TEXT'
Copy the Descent II game files here.

Full version:

  descent2.hog
  descent2.ham
  descent2.s22
  groupa.pig
  alien1.pig
  alien2.pig
  fire.pig
  ice.pig
  water.pig

Optional movies, or the same names with -l for low resolution:

  intro-h.mvl
  other-h.mvl
  robots-h.mvl

Shareware version: d2demo.hog, d2demo.ham and d2demo.pig.

The file names are not case-sensitive.
TEXT
for game in 1 2; do
    if (( game == 1 )); then title=Descent ext=msn; else title="Descent II" ext=mn2; fi
    note "$data_dir/d$game/missions/PUT-MISSIONS-HERE.txt" <<TEXT
Copy add-on $title missions here.

A mission is a .$ext file with a .hog file of the same name, for example:

  mymission.$ext
  mymission.hog

Missions in subfolders appear as folders in the mission list.
TEXT
    note "$data_dir/d$game/saves/demos/PUT-DEMOS-HERE.txt" <<TEXT
Copy $title demos (.dem files) here.

Demos that you record in the game are saved here too.
TEXT
done
