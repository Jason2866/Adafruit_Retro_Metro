# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT

"""Read an EmulationStation theme the way EmulationStation does, far enough
to find each system's art and colors. Used by theme_convert.py.

Covers the RetroPie / Batocera dialect of theme.xml (formatVersion 3-7):

  * per-system folders (<theme>/<system>/theme.xml, RetroPie style) or one
    root theme.xml driven by ${system.theme} (Batocera style)
  * <include> (relative paths, recursively), <variables>, ${var} and {var}
  * <subset>: the first option of each is taken, as on a fresh install
  * conditions: lang, region, if="...", ifSubset, tinyScreen, verticalScreen
  * <view name="system, basic, ..."> merging: later definitions override
    earlier ones, property by property. <path>s accumulate and the LAST one
    whose file exists wins (Batocera's rule: themes list a default first,
    then ${system.theme}-specific paths)

Not covered: layout (positions/sizes -- the Retro_Metro launcher has its
own), storyboards, fonts, sounds, ES-DE's newer format (detected and
refused). Screen variables describe a 1280x720 landscape panel.
"""

import os
import re
import xml.etree.ElementTree as ET

SCREEN_W, SCREEN_H = 1280, 720

_AMP = re.compile(r"&(?!(amp|lt|gt|quot|apos|#\d+|#x[0-9a-fA-F]+);)")


def _parse(path):
    """theme.xml files are often not quite XML (bare '&&' in if=, BOMs)."""
    with open(path, encoding="utf-8-sig", errors="replace") as f:
        text = f.read()
    text = _AMP.sub("&amp;", text)
    try:
        return ET.fromstring(text)
    except ET.ParseError:
        return None


class Theme:
    def __init__(self, root, region="us", lang="en", subsets=None):
        self.root = os.path.abspath(root)
        self.presets = dict(subsets or {})  # {"colorset": "red"}: override subset defaults
        self.region = region
        self.lang = lang
        self.is_esde = os.path.isfile(os.path.join(self.root, "capabilities.xml"))

    # ---- evaluation ---------------------------------------------------------

    def _subst(self, s, var):
        if not s:
            return ""

        def one(m):
            return var.get(m.group(1), "")
        s = re.sub(r"\$\{([\w.:-]+)\}", one, s)
        return s

    def _cond(self, el, var, subsets):
        a = el.attrib
        if "lang" in a:
            langs = [x.strip() for x in self._subst(a["lang"], var).split(",")]
            if self.lang not in langs and self.lang.split("_")[0] not in langs:
                return False
        if "region" in a and a["region"].strip().lower() != self.region:
            return False
        if a.get("tinyScreen", "").lower() == "true" or a.get("verticalScreen", "").lower() == "true":
            return False
        if "ifSubset" in a:
            for clause in a["ifSubset"].split(","):
                name, _, opts = clause.partition(":")
                if subsets.get(name.strip()) not in [o.strip() for o in opts.split("|")]:
                    return False
        if "if" in a and not self._eval(a["if"], var):
            return False
        return True

    def _eval(self, expr, var):
        """ES's if="" mini-language: comparisons, && || !, ${var}/{var}."""
        def val(m):
            v = var.get(m.group(1), "")
            return repr(v)
        e = re.sub(r"\$\{([\w.:-]+)\}", val, expr)
        e = re.sub(r"\{([\w.:-]+)\}", val, e)
        e = e.replace("&&", " and ").replace("||", " or ")
        e = re.sub(r"!(?!=)", " not ", e)
        # Numeric strings compare as numbers ('720' == 720).
        e = re.sub(r"'(-?\d+(\.\d+)?)'", r"\1", e)
        try:
            return bool(eval(e, {"__builtins__": {}}, {"true": True, "false": False}))
        except Exception:
            return False

    def _load(self, path, var, subsets, views, depth=0):
        if depth > 12 or not os.path.isfile(path):
            return
        doc = _parse(path)
        if doc is None:
            return
        base = os.path.dirname(path)
        var = var  # shared scope, like ES
        for el in doc:
            if not isinstance(el.tag, str) or not self._cond(el, var, subsets):
                continue
            tag = el.tag
            if tag == "variables":
                for v in el:
                    if isinstance(v.tag, str) and self._cond(v, var, subsets):
                        var[v.tag] = self._subst((v.text or "").strip(), var)
            elif tag == "include":
                self._include(el, base, var, subsets, views, depth)
            elif tag == "subset":
                name = el.get("name", "")
                opts = [i for i in el if i.tag == "include" and self._cond(i, var, subsets)]
                if opts:
                    pick = opts[0]  # the default choice
                    subsets.setdefault(name, pick.get("name", ""))
                    pick = next((o for o in opts if o.get("name") == subsets[name]), pick)
                    self._include(pick, base, var, subsets, views, depth)
            elif tag == "view":
                for vname in el.get("name", "").split(","):
                    vname = vname.strip()
                    if not vname:
                        continue
                    view = views.setdefault(vname, {})
                    for item in el:
                        if not isinstance(item.tag, str) or not self._cond(item, var, subsets):
                            continue
                        for ename in (item.get("name") or "").split(","):
                            ename = ename.strip()
                            if not ename:
                                continue
                            props = view.setdefault(ename, {"_type": item.tag})
                            paths = []
                            for p in item:
                                if not isinstance(p.tag, str) or not self._cond(p, var, subsets):
                                    continue
                                text = self._subst((p.text or "").strip(), var)
                                if p.tag == "path":
                                    paths.append(self._resolve(text, base))
                                else:
                                    props[p.tag] = text
                            if paths:
                                props["path"] = props.get("path", []) + paths

    def _include(self, el, base, var, subsets, views, depth):
        rel = self._subst((el.text or "").strip(), var)
        if rel:
            self._load(self._resolve(rel, base), var, subsets, views, depth + 1)

    def _resolve(self, p, base):
        if not p or p.startswith(":/") or p.startswith("~"):
            return ""
        if os.path.isabs(p):
            return p
        return os.path.normpath(os.path.join(base, p))

    # ---- per system ---------------------------------------------------------

    def system(self, name):
        """Merged views for one system: {view: {element: {prop: value, path: [..]}}}."""
        var = {
            "system.theme": name, "system.name": name, "system.fullName": name,
            "system.manufacturer": "", "system.releaseYear": "", "system.hardwareType": "console",
            "lang": self.lang, "region": self.region, "themePath": self.root,
            "screen.width": str(SCREEN_W), "screen.height": str(SCREEN_H), "screen.ratio": "16/9",
            "screen.vertical": "false", "global.help": "true", "global.clock": "false",
            "global.cheevos": "false", "global.netplay": "false", "global.language": self.lang,
        }
        views, subsets = {}, dict(self.presets)
        own = os.path.join(self.root, name, "theme.xml")
        self._load(own if os.path.isfile(own) else os.path.join(self.root, "theme.xml"), var, subsets, views)
        return views, var

    def has_system(self, name):
        if os.path.isfile(os.path.join(self.root, name, "theme.xml")):
            return True
        views, _ = self.system(name)
        return any(i["per_system"] for i in images(views, name))


def last_existing(paths):
    for p in reversed(paths or []):
        if p and os.path.isfile(p):
            return p
    return None


IMAGE_EXT = (".png", ".jpg", ".jpeg", ".svg")


def _dims(path):
    """(w, h) of a PNG/JPEG/SVG without decoding it; (0, 0) if unknown."""
    try:
        with open(path, "rb") as f:
            head = f.read(65536)
    except OSError:
        return 0, 0
    if head[:8] == b"\x89PNG\r\n\x1a\n":
        return int.from_bytes(head[16:20], "big"), int.from_bytes(head[20:24], "big")
    if head[:2] == b"\xff\xd8":
        i = 2
        while i + 9 < len(head):
            if head[i] != 0xFF:
                i += 1
                continue
            marker, size = head[i + 1], int.from_bytes(head[i + 2:i + 4], "big")
            if marker in (0xC0, 0xC1, 0xC2):
                return int.from_bytes(head[i + 7:i + 9], "big"), int.from_bytes(head[i + 5:i + 7], "big")
            i += 2 + size
        return 0, 0
    m = re.search(rb'viewBox="\s*[-\d.]+[ ,]+[-\d.]+[ ,]+([\d.]+)[ ,]+([\d.]+)', head)
    if m:
        return int(float(m.group(1))), int(float(m.group(2)))
    return 0, 0


def images(views, system):
    """Every image element of the system/detailed/basic views whose path
    resolves to a file, with what is known about it."""
    out = []
    for vn in ("system", "detailed", "basic"):
        for ename, props in views.get(vn, {}).items():
            if props.get("_type") != "image":
                continue
            p = last_existing(props.get("path"))
            if not p or not p.lower().endswith(IMAGE_EXT):
                continue
            stem = os.path.splitext(os.path.basename(p))[0].lower()
            parts = p.replace(os.sep, "/").lower().split("/")
            w, h = _dims(p)
            out.append({
                "view": vn, "name": ename.lower(), "path": p, "w": w, "h": h,
                "svg": p.lower().endswith(".svg"),
                # Art made for this system: its name in the file or folder.
                "per_system": stem in (system, system + "-w") or stem.startswith(system + "-")
                or system in parts[:-1],
            })
    return out


def pick_assets(views, system):
    """(logo, background, console) paths for `system`, each None if the
    theme has none. Generic textures (bars, fades, patterns) never win;
    a shared background is returned with shared=True so it can be stored
    once for the whole theme."""
    imgs = images(views, system)
    junk = re.compile(r"overlay|fade|gradient|vignette|frame|scanline|bar|line|shadow|pattern|carbon|fiber|noise|"
                      r"icon|md_|help|button|star|favorite|filter|space|white|black")

    def score_logo(i):
        if "logo" not in i["name"] and "/logos/" not in i["path"].replace(os.sep, "/"):
            return -1
        s = 3 if i["name"] == "logo" else 1
        s += 3 if "/logos/" in i["path"].replace(os.sep, "/") else 0
        s += 2 if i["svg"] else 0
        s += 3 if i["per_system"] else -4
        if i["w"] and i["h"]:
            s += 3 if i["w"] >= 1.5 * i["h"] else -6  # logos are wide; tall art is not a logo
        s += 1 if i["view"] == "system" else 0
        return s

    def best(cands, score, floor):
        cands = [(score(i), i) for i in cands]
        cands = [c for c in cands if c[0] >= floor]
        return max(cands, key=lambda c: c[0])[1] if cands else None

    logo = best(imgs, score_logo, 4)

    def score_bg(i):
        if (logo and i["path"] == logo["path"]) or i["svg"] or junk.search(i["name"] + " " + os.path.basename(i["path"]).lower()):
            return -1
        if i["w"] < 400 or i["w"] < i["h"]:  # small pixel-art backdrops get scaled up crisp
            return -1
        s = 4 if re.search(r"background|^bg|fanart|backdrop|machine|sys_bk", i["name"]) else 0
        s += 5 if i["per_system"] else 0
        s += 1 if i["view"] == "system" else 0
        return s

    bg = best(imgs, score_bg, 4)

    def score_console(i):
        stem = lambda x: os.path.splitext(os.path.basename(x["path"]))[0].lower()
        if (logo and i["path"] == logo["path"]) or (bg and stem(i) == stem(bg)) or not i["per_system"] or i["svg"]:
            return -1  # already the logo, or the background in another region/size
        if junk.search(i["name"]) or (i["w"] and i["w"] < 120):
            return -1
        s = 4
        s += 3 if re.search(r"console|machine|artwork|system|device|hardware|logo", i["name"]) else 0
        s += 1 if i["view"] == "system" else 0
        return s

    console = best(imgs, score_console, 4)
    return (logo and logo["path"], bg and bg["path"], bool(bg and not bg["per_system"]),
            console and console["path"])


def pick_colors(views, var):
    """base (selection), background, text as RRGGBB, or None each."""
    def hex6(v):
        v = (v or "").strip().lstrip("#")
        return v[:6].upper() if re.fullmatch(r"[0-9A-Fa-f]{6}([0-9A-Fa-f]{2})?", v) else None

    base = text = bg = None
    for vn in ("detailed", "basic", "gamecarousel"):
        tl = views.get(vn, {}).get("gamelist", {})
        base = base or hex6(tl.get("selectorColor"))
        text = text or hex6(tl.get("primaryColor"))
    for key in ("baseColor", "mainColor", "accentColor", "selectorColor", "colorAccent"):
        base = base or hex6(var.get(key))
    for key in ("backgroundColor", "bgColor", "colorBackground"):
        bg = bg or hex6(var.get(key))
    bgimg = views.get("system", {}).get("background", {})
    bg = bg or hex6(bgimg.get("color"))
    return base, bg, text
