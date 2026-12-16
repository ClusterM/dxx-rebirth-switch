#!/usr/bin/env bash
# Stage the Debian/Ubuntu FreePats 20060219 GUS patches (apt install freepats).
# Use the package's fallback mappings for instruments missing from the bank.
set -euo pipefail
if [[ $# != 1 || -z $1 ]]; then
    echo "Usage: $0 SD_ROOT" >&2
    exit 2
fi

bank=/usr/share/midi/freepats
doc=/usr/share/doc/freepats
cfg=$doc/examples/crude.cfg
if [[ ! -r $cfg || ! -d $bank ]]; then
    echo "Install the Debian/Ubuntu freepats package before staging MIDI." >&2
    exit 1
fi

# Validate the package and its relative paths before touching the SD card.
while read -r patch; do
    if [[ ! -s $bank/$patch ]]; then
        echo "Missing FreePats patch: $bank/$patch" >&2
        exit 1
    fi
done < <(awk '$1 ~ /^[0-9]+$/ {print $2}' "$cfg")

bank_dir=switch/dxx-rebirth-data/timidity
dest=$1/$bank_dir
mkdir -p -- "$dest"
cp -R -- "$bank/Tone_000" "$bank/Drum_000" "$dest/"
cp -- "$doc/copyright" "$dest/COPYRIGHT.txt"
cp -- /usr/share/common-licenses/GPL-2 "$dest/COPYING.txt"
gzip -dc -- "$doc/README.gz" > "$dest/README-FreePats.txt"

# TiMidity 2.0.4 does not resolve patch paths relative to the config file.
tmp=$(mktemp "$dest/.timidity.cfg.XXXXXXXX")
trap 'rm -f -- "$tmp"' EXIT
{
    printf 'dir sdmc:/%s\n' "$bank_dir"
    cat -- "$cfg"
} > "$tmp"
mv -f -- "$tmp" "$dest/timidity.cfg"
