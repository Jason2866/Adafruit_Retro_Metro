#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT

"""Convert RetroArch overlay bezels (The Bezel Project's packs, RetroPie's
overlay folder) into a Retro_Metro bezel set on the SD card.

    bezel_convert.py <bezel folder> ... <card root> [--set "Bezel Project"]
                     [--all] [--dry-run]

Examples:

    git clone --depth 1 https://github.com/thebezelproject/bezelproject-NES.git
    git clone --depth 1 https://github.com/thebezelproject/bezelproject-MAME.git
    extras/tools/bezel_convert.py bezelproject-NES bezelproject-MAME /Volumes/RETMET1

    # from a RetroPie install's overlays, copied off its card:
    extras/tools/bezel_convert.py retroarch/overlay /Volumes/RETMET1 --set RetroPie

writes /Volumes/<card>/bezels/<set>/ in Batocera's decorations layout, the
one Retro_Metro reads (extras/SD_CARD_LAYOUT.md, Bezels):

    systems/<system>.png + .info          the system's bezel
    systems/mame-90.png + .info           arcade games standing upright
    games/<system>/<rom name>.png + .info one game's

Each .info is the game window, measured from the picture's transparent
area (RetroArch overlays don't record it). Run this again after adding
games; then prepare the card (launcher_host <card> --prepare), since the
board can't convert 1920x1080 bezels itself.

Which games: by default only the games on the card get a bezel (a pack
holds thousands, a few GB), matched by name: exactly, else the same title
with punctuation and case ignored and the most region tags in common
("Super Mario Bros. 3 (USA) (Rev 1).nes" takes "Super Mario Bros. 3
(USA).png"). Arcade bezels go by the MAME set name (pacman.zip ->
pacman.png). --all converts every game in the pack instead.

Where the pictures are found, under each folder given (searched to any
depth, so a pack's repo, its retroarch/ folder or its overlay/ folder all
work):

    overlay/GameBezels/<Pack>/<game>.png   console games (NES, SNES, ...)
    overlay/ArcadeBezels/<set>.png         arcade games
    overlay/<System-Name>.png              the system's own bezel

Needs ImageMagick (brew install imagemagick). The art keeps its own terms:
Bezel Project art is fan-made, with trademarked logos, for your own card.
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys

# The Bezel Project's GameBezels folder -> Retro_Metro's system folder.
PACKS = {
    "NES": "nes",
    "FDS": "nes",
    "SNES": "snes",
    "GB": "gb",
    "GBC": "gbc",
    "GBA": "gba",
    "MegaDrive": "megadrive",
    "Genesis": "megadrive",
    "MasterSystem": "mastersystem",
    "GameGear": "gamegear",
    "PCEngine": "pcengine",
    "TG16": "pcengine",
    "Atari2600": "atari2600",
    "AtariLynx": "atarilynx",
    "ColecoVision": "coleco",
}

# A system's own bezel, overlay/<name>.png -> the systems/ name it becomes
# (Batocera's names, which rm_bezel uses: mame, lynx, colecovision).
SYSTEM_PICTURES = {
    "Nintendo-Entertainment-System": "nes",
    "Nintendo-Famicom-Disk-System": None,
    "Super-Nintendo-Entertainment-System": "snes",
    "Nintendo-Game-Boy": "gb",
    "Nintendo-Game-Boy-Color": "gbc",
    "Nintendo-Game-Boy-Advance": "gba",
    "Sega-Mega-Drive": "megadrive",
    "Sega-Genesis": "megadrive",
    "Sega-Master-System": "mastersystem",
    "Sega-Game-Gear": "gamegear",
    "NEC-PC-Engine": "pcengine",
    "NEC-TurboGrafx-16": "pcengine",
    "Atari-2600": "atari2600",
    "Atari-Lynx-Horizontal": "lynx",
    "Colecovision": "colecovision",
    "MAME-Horizontal": "mame",
    "MAME-Vertical": "mame-90",
}

# Retro_Metro system folder -> Batocera's name in the bezel set.
BATOCERA = {"arcade": "mame", "atarilynx": "lynx", "coleco": "colecovision"}

ROM_SKIP = re.compile(r"^\.|\.(xml|txt|srm|sav|state\d*|png|jpg|cfg)$", re.I)
BAD_TAGS = ("Beta", "Proto", "Demo", "Sample", "Hack", "Pirate", "Unl", "Virtual Console", "Aftermarket")


def title_key(title):
    """Letters and digits only, lower case."""
    return "".join(c.lower() for c in title if c.isalnum())


def split_name(name):
    """'Foo (USA) (En) [!]' -> ('Foo', ['(USA)', '(En)', '[!]'])."""
    m = re.search(r"[(\[]", name)
    title = (name[: m.start()] if m else name).rstrip()
    tags = re.findall(r"\([^)]*\)|\[[^\]]*\]", name[m.start():] if m else "")
    return title, tags


def closest(stem, names):
    """The pack's name for the game called stem, or None."""
    if stem in names:
        return stem
    title, tags = split_name(stem)
    want = title_key(title)
    if not want:
        return None
    best, best_score = None, None
    for cand in names:
        ct, ctags = split_name(cand)
        if title_key(ct) != want:
            continue
        score = 0
        for t in ctags:
            score += 10 if t.lower() in (u.lower() for u in tags) else -3
            if t.startswith("[") or any(b in t for b in BAD_TAGS):
                score -= 50
        if best_score is None or score > best_score:
            best, best_score = cand, score
    return best


def longest_run(values, at_least):
    """(start, length) of the longest run of values >= at_least."""
    best, start = (0, 0), None
    for i, v in enumerate(list(values) + [-1]):
        if v >= at_least and start is None:
            start = i
        elif v < at_least and start is not None:
            if i - start > best[1]:
                best = (start, i - start)
            start = None
    return best


def profile(png, crop, size):
    """Per column (size 'Wx1!') or row ('1xH!') transparency, 0-255."""
    cmd = ["magick", png, "-alpha", "extract", "-negate"]
    if crop:
        cmd += ["-crop", crop, "+repage"]
    cmd += ["-scale", size, "-depth", "8", "gray:-"]
    r = subprocess.run(cmd, capture_output=True)
    return r.stdout if r.returncode == 0 else b""


def window(png):
    """The picture's game window as a Batocera .info dict, or None: the
    longest run of mostly transparent columns, then of rows within those
    (stray transparent pixels elsewhere don't count)."""
    r = subprocess.run(["magick", "identify", "-format", "%w %h %A", png], capture_output=True, text=True)
    m = re.match(r"(\d+) (\d+) (\S+)", r.stdout.strip())
    if r.returncode != 0 or not m or m.group(3).lower() in ("undefined", "false"):
        return None  # no alpha channel
    w, h = int(m.group(1)), int(m.group(2))
    x, ww = longest_run(profile(png, None, f"{w}x1!"), 128)
    if ww < w // 4:
        return None
    y, wh = longest_run(profile(png, f"{ww}x{h}+{x}+0", f"1x{h}!"), 128)
    if wh < h // 4:
        return None
    return {"width": w, "height": h, "top": y, "left": x, "bottom": h - y - wh, "right": w - x - ww}


def find_pictures(folders):
    """{system: {name: path}} for game bezels, and {systems name: path}."""
    games, systems = {}, {}
    for top in folders:
        for root, dirs, files in os.walk(top):
            dirs[:] = [d for d in dirs if not d.startswith(".")]
            parent, here = os.path.split(root)
            pngs = [f for f in files if f.lower().endswith(".png") and not f.startswith(".")]
            if os.path.basename(parent) == "GameBezels" and here in PACKS:
                d = games.setdefault(PACKS[here], {})
                for f in pngs:
                    d[f[:-4]] = os.path.join(root, f)
            elif here == "ArcadeBezels":
                d = games.setdefault("arcade", {})
                for f in pngs:
                    d[f[:-4]] = os.path.join(root, f)
            elif here == "overlay":
                for f in pngs:
                    name = SYSTEM_PICTURES.get(f[:-4])
                    if name:
                        systems[name] = os.path.join(root, f)
    return games, systems


def card_games(card, system):
    """The stems of the game files in /roms/<system>, at any depth."""
    stems = set()
    for root, dirs, files in os.walk(os.path.join(card, "roms", system)):
        dirs[:] = [d for d in dirs if not d.startswith(".") and d not in ("media", "samples")]
        for f in files:
            if not ROM_SKIP.search(f):
                stems.add(os.path.splitext(f)[0])
    return stems


def put(src, dest_stem, dry):
    """Copies src to dest_stem.png with its .info. False if it has no window."""
    info = window(src)
    if info is None:
        print(f"  skipped (no transparent window): {src}")
        return False
    if not dry:
        os.makedirs(os.path.dirname(dest_stem), exist_ok=True)
        shutil.copyfile(src, dest_stem + ".png")
        with open(dest_stem + ".info", "w") as f:
            json.dump(info, f)
    return True


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n", maxsplit=1)[0])
    ap.add_argument("paths", nargs="+", help="bezel folders, then the card root")
    ap.add_argument("--set", default="Bezel Project", help="the set's name on the card (default: Bezel Project)")
    ap.add_argument("--all", action="store_true", help="every game in the pack, not just the card's")
    ap.add_argument("--dry-run", action="store_true", help="say what would be copied")
    a = ap.parse_args()
    if len(a.paths) < 2:
        ap.error("give at least one bezel folder and the card root")
    *folders, card = a.paths
    if not shutil.which("magick"):
        sys.exit("needs ImageMagick: brew install imagemagick")
    if not os.path.isdir(os.path.join(card, "roms")):
        sys.exit(f"{card} has no roms folder: is it the card?")
    out = os.path.join(card, "bezels", a.set)

    games, systems = find_pictures(folders)
    if not games and not systems:
        sys.exit("no bezels found: expected overlay/GameBezels/<pack>/, overlay/ArcadeBezels/ or overlay/<System>.png")

    for name, src in sorted(systems.items()):
        if put(src, os.path.join(out, "systems", name), a.dry_run):
            print(f"system  {name}")

    for system, pics in sorted(games.items()):
        bato = BATOCERA.get(system, system)
        if a.all:
            pairs = [(n, n) for n in sorted(pics)]
        else:
            pairs, missing = [], []
            for stem in sorted(card_games(card, system)):
                match = closest(stem, pics)
                if match:
                    pairs.append((stem, match))
                else:
                    missing.append(stem)
        done = 0
        for stem, match in pairs:
            if put(pics[match], os.path.join(out, "games", bato, stem), a.dry_run):
                done += 1
        line = f"{system}: {done} game bezel{'s' if done != 1 else ''}"
        if not a.all:
            line += f", {len(missing)} of the card's games not in the pack"
        print(line)

    print(f"{'Would write' if a.dry_run else 'Wrote'} {out}")
    if not a.dry_run:
        print(f"Next: extras/tools/launcher_host/launcher_host {card} --prepare, then pick "
              f"\"{a.set}\" under Game settings > Bezel.")


if __name__ == "__main__":
    main()
