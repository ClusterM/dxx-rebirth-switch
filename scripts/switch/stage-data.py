#!/usr/bin/env python3
"""Copy locally owned PC retail game data into a Switch test SD tree."""

import argparse
from pathlib import Path
import shutil
import tempfile


def game_files(directory, required, optional):
    files = {p.name.lower(): p for p in directory.iterdir() if p.is_file()}
    missing = set(required) - files.keys()
    if missing:
        raise ValueError(f"{directory}: missing {', '.join(sorted(missing))}")
    return [(name, files[name]) for name in (*required, *optional) if name in files]


def demo_files(directory):
    """Every .dem file in the installation, in any subdirectory."""
    return sorted((p.name.lower(), p) for p in directory.rglob("*")
                  if p.is_file() and p.suffix.lower() == ".dem")


def install(files, dest):
    dest.mkdir(parents=True, exist_ok=True)
    for name, source in files:
        with tempfile.NamedTemporaryFile(dir=dest, delete=False) as tmp:
            temp_path = Path(tmp.name)
        try:
            shutil.copyfile(source, temp_path)
            temp_path.replace(dest / name)
        finally:
            temp_path.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sd_root", type=Path)
    parser.add_argument("--d1", type=Path, help="Directory containing DESCENT.HOG")
    parser.add_argument("--d2", type=Path, help="Directory containing DESCENT2.HOG")
    args = parser.parse_args()
    if not (args.d1 or args.d2):
        parser.error("specify --d1 and/or --d2")
    jobs = []
    try:
        if args.d1:
            jobs.append(("d1", game_files(args.d1, ("descent.hog", "descent.pig"), ()), demo_files(args.d1)))
        if args.d2:
            jobs.append(("d2", game_files(
                args.d2,
                ("descent2.hog", "descent2.ham", "descent2.s22", "groupa.pig",
                 "alien1.pig", "alien2.pig", "fire.pig", "ice.pig", "water.pig"),
                ("descent2.s11", "exit.ham", "intro-h.mvl", "intro-l.mvl",
                 "other-h.mvl", "other-l.mvl", "robots-h.mvl", "robots-l.mvl"),
            ), demo_files(args.d2)))
    except (OSError, ValueError) as exc:
        parser.error(str(exc))

    for game, files, demos in jobs:
        dest = args.sd_root / "switch" / "dxx-rebirth-data" / game
        install(files, dest)
        print(f"{dest}: installed {len(files)} game files")
        if demos:
            # The game lists demos from saves/demos/ next to recorded ones.
            install(demos, dest / "saves" / "demos")
            print(f"{dest}: installed {len(demos)} demos")


if __name__ == "__main__":
    main()
