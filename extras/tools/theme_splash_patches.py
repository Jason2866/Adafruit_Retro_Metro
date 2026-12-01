#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT

"""Turns a theme's animated splash into a base picture and small patches.

    theme_splash_patches.py "/Volumes/<card>/themes/<name>"

Reads <theme>/splash/frame_0.png, frame_1.png, ... (full frames, all the
same size), finds the one rectangle in which any frame differs from the
first, and writes:

    splash/base.png          frame 0, whole
    splash/patch_<n>.png     that rectangle, cut from every frame

then removes the full frames and sets patch_x/patch_y on the <splash> line
of the theme's theme.xml. The launcher draws the base once and only the
patch each frame. A full 800x600 frame decodes to 1.9 MB on the board and
only a couple fit in its image cache, so a splash of full frames flashes;
a scene where only a small part moves becomes small and steady. If most of
the picture changes, there's nothing to gain, and the tool says so and
leaves the frames alone. Needs ImageMagick (`magick`). See extras/THEMES.md.
"""

import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_dola_theme import splash_patches  # noqa: E402  (the same code the DoLA theme uses)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    theme = sys.argv[1]
    sd = os.path.join(theme, "splash")
    xml_path = os.path.join(theme, "theme.xml")
    if not os.path.isdir(sd) or not os.path.isfile(xml_path):
        sys.exit(f"{theme}: needs splash/ and theme.xml")
    at = splash_patches(sd, max_fraction=0.5)
    if not at:
        print("nothing changed: the frames are left as they are")
        return
    with open(xml_path, encoding="utf-8") as f:
        xml = f.read()
    attrs = f'patch_x="{at[0]}" patch_y="{at[1]}"'
    if re.search(r"<splash\b", xml):
        xml = re.sub(r"<splash\b([^/>]*)/>",
                     lambda m: "<splash" + re.sub(r'\s*patch_[xy]="\d+"', "", m.group(1)).rstrip() + " " + attrs + "/>",
                     xml, count=1)
    else:
        xml = xml.replace("</retroMetroTheme>", f'  <splash fps="10" scale="1" min_ms="2500" {attrs}/>\n</retroMetroTheme>')
    with open(xml_path, "w", encoding="utf-8") as f:
        f.write(xml)
    print(f"theme.xml: <splash ... {attrs}/>")


if __name__ == "__main__":
    main()
