#!/usr/bin/env python3
"""Draws the layer roles (D111: kick_sub, snare_alt, clap_room, clap_click, shaker, perc) into the factory styles that the factory songs use.

The layers are derived from what each style already draws, so they follow its feel at every X: the sub kick sits under the strong kick hits of each anchor level,
the alternative snare is a ghost note before each backbeat hit, the room and click claps copy the clap, the shaker runs in eighths and then sixteenths and the
percussion is a euclidean ghost. A style that already has a layer role is left alone (idempotent). Run it after the generators that write these styles
(gen_heavy_pack.py, gen_groove_pack.py calls it for its own six).
Every other factory style gets the layers its genre calls for (GENRES), and every style that has layers carries the tag `layers` (the layer roles; first
tested with: tests/data/kits/layer-routing.xml). Hand-formatted style files are edited as text so their layout stays.
Usage: python3 tools/add_style_layers.py [style-id ...]   (no argument: every factory style)
"""
import copy, glob, json, os, re, sys, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
STYLES = os.path.join(ROOT, "styles")
LAYER_ROLES = ("kick_sub", "snare_alt", "clap_room", "clap_click", "shaker", "perc")

# per style: the layers it draws. perc is (hits, rotation) of a 16-step euclid ghost.
LAYERS = {
    "rock-math-shift-126": dict(sub=1, alt=1, shaker=1, perc=(5, 2)),
    "rock-light-snare-crash-121": dict(alt=1, perc=(5, 1)),
    "rock-syncopated-snare-push-123": dict(sub=1, alt=1, shaker=1),
    "rock-open-hat-build-130": dict(sub=1, alt=1, shaker=1, perc=(7, 3)),
    "rock-half-time-open-hat-100": dict(sub=1, alt=1),
    "rock-open-hat-push-145": dict(sub=1, alt=1, shaker=1),
    "punk-late-entry-190": dict(alt=1),
    "punk-pushed-kick-backbeat-190": dict(sub=1, alt=1),
    "punk-d-beat-run-184": dict(sub=1, alt=1, shaker=1),
    "punk-hardcore-fast-200": dict(sub=1, alt=1),
    "punk-hardcore-two-step-160": dict(sub=1, alt=1, perc=(3, 1)),
    "metal-blast-beat-220": dict(sub=1, alt=1),
    "metal-breakdown-chug-72": dict(sub=1, perc=(3, 1)),
    "techno-rolling-clap-130": dict(click=1, shaker=1, perc=(5, 1)),
    "techno-poly-euclid-132": dict(sub=1, click=1, shaker=1, perc=(7, 2)),
    "techno-warehouse-peak-hour": dict(sub=1, alt=1, room=1, click=1, shaker=1, perc=(9, 4)),
    "techno-after-hours-sync": dict(click=1, shaker=1, perc=(5, 1)),
    "techno-four-kick-syncopation-130": dict(sub=1, alt=1, room=1, shaker=1, perc=(11, 2)),
    "electro-broken-poly-120": dict(sub=1, click=1, perc=(5, 2)),
    "electro-arcade-rise": dict(sub=1, alt=1, shaker=1),
    "electro-808": dict(click=1, shaker=1),
    "electro-kick-tom-pulse-120": dict(sub=1, alt=1, shaker=1, perc=(7, 3)),
    "funk-swung-ghost-backbeat-103": dict(alt=1, perc=(5, 1)),
    "funk-driving-sixteenth-hats-120": dict(alt=1, shaker=1),
    "soul-motown-four-snare-112": dict(sub=1, alt=1, room=1, shaker=1, perc=(7, 3)),
    "soul-motown-bass-drive-104": dict(sub=1, alt=1, shaker=1),
}

# What each genre folder asks for when a style has no entry of its own in LAYERS (a layer needs its source: no snare or clap in the style, no alt, room or click).
GENRES = {
    "rock": dict(sub=1, alt=1), "metal": dict(sub=1, alt=1), "punk": dict(sub=1, alt=1),
    "pop": dict(sub=1, alt=1, shaker=1), "ballad": dict(alt=1, shaker=1), "blues": dict(alt=1, perc=1), "country": dict(alt=1, shaker=1),
    "jazz": dict(alt=1, perc=1), "funk": dict(sub=1, alt=1, shaker=1, perc=1), "soul": dict(sub=1, alt=1, room=1, shaker=1),
    "rnb": dict(sub=1, alt=1, room=1, click=1, shaker=1), "hip-hop": dict(sub=1, alt=1, room=1, click=1, shaker=1),
    "disco": dict(sub=1, alt=1, room=1, shaker=1), "house": dict(sub=1, alt=1, room=1, click=1, shaker=1, perc=1),
    "techno": dict(sub=1, click=1, shaker=1, perc=1), "edm": dict(sub=1, alt=1, room=1, click=1, shaker=1, perc=1),
    "electro": dict(sub=1, alt=1, click=1, shaker=1, perc=1), "breakbeat": dict(sub=1, alt=1, shaker=1, perc=1),
    "reggae": dict(alt=1, shaker=1, perc=1), "latin": dict(alt=1, shaker=1, perc=1),
}
KIT_TAG = "layers"
# Styles left as they are: the fixtures of the tests (their structure is checked).
EXCLUDE = {"rock", "house"}

DYNAMICS = {
    "kick_sub": {"accent": [98, 118], "normal": [86, 104], "ghost": [60, 76]},
    "snare_alt": {"accent": [90, 108], "normal": [60, 78], "ghost": [30, 44]},
    "clap_room": {"accent": [88, 106], "normal": [76, 94], "ghost": [44, 60]},
    "clap_click": {"accent": [74, 92], "normal": [62, 80], "ghost": [36, 52]},
    "shaker": {"accent": [64, 80], "normal": [50, 64], "ghost": [30, 44]},
    "perc": {"accent": [70, 92], "normal": [54, 76], "ghost": [34, 50]},
}


def steps_of(text):
    """The step characters of a pattern text (spaces and bars dropped) and a function that puts steps back in the same shape."""
    chars = [c for c in text if c not in " |"]

    def rebuild(new):
        it = iter(new)
        return "".join(c if c in " |" else next(it) for c in text)
    return chars, rebuild


def bar_len(text):
    return len([c for c in text.split("|")[1].replace(" ", "")])


def source_levels(style, role):
    """(x, y, pattern) of every drawn level of `role`: the anchor lines first, else the role's own pattern levels."""
    out = []
    for a in style.get("anchor", []):
        if role in a["pattern"]:
            out.append((a["x"], a.get("y"), a["pattern"][role]))
    if out:
        return out
    for lv in style.get("roles", {}).get(role, []):
        if "pattern" in lv:
            out.append((lv["x"], lv.get("y"), lv["pattern"]))
    return out


def level(x, y, pattern=None, hit=None, **euclid):
    d = {"x": list(x)}
    if y:
        d["y"] = list(y)
    if pattern is not None:
        d["pattern"] = pattern
    else:
        d["euclid"] = euclid
        d["hit"] = hit
    return d


def sub_levels(style):
    out = []
    for x, y, text in source_levels(style, "kick"):
        chars, rebuild = steps_of(text)
        strong = [("X" if c in "XO#" else "-") for c in chars]
        if "X" not in strong:  # no accent in the kick: the first hit of every bar
            n = bar_len(text)
            strong = ["-"] * len(chars)
            for b in range(len(chars) // n):
                for i in range(n):
                    if chars[b * n + i] != "-":
                        strong[b * n + i] = "X"
                        break
        if "X" in strong:
            out.append(level(x, y, rebuild(strong)))
    return out


def alt_levels(style):
    out = []
    kick = {tuple(a["x"]): a["pattern"].get("kick") for a in style.get("anchor", [])}
    for role in ("snare", "clap"):
        src = source_levels(style, role)
        if src:
            break
    for x, y, text in src:
        chars, rebuild = steps_of(text)
        n = len(chars)
        busy = set(i for i, c in enumerate(chars) if c != "-")
        k = kick.get(tuple(x))
        if k:
            busy |= set(i for i, c in enumerate(steps_of(k)[0]) if c != "-")
        new = ["-"] * n
        for i, c in enumerate(chars):
            if c not in "-g" and i > 0 and (i - 1) not in busy:
                new[i - 1] = "g"
        if "g" in new:
            out.append(level(x, y or [0.3, 1], rebuild(new)))
    return out


def clap_levels(style, mode):
    out = []
    for x, y, text in source_levels(style, "clap"):
        chars, rebuild = steps_of(text)
        if mode == "room":  # the wide clap follows the strong hits
            new = [("x" if c not in "-g" else "-") for c in chars]
            lo = [0.4, 1]
        else:               # the click follows every hit, softer
            new = [("g" if c == "g" else "-" if c == "-" else "x") for c in chars]
            lo = None
        if any(c != "-" for c in new):
            out.append(level(x, y or lo, rebuild(new)))
    return out


def add_layers(style, spec):
    """Adds the layers of `spec` to the style dict (nothing if it already has any). Returns the layer roles added."""
    roles = style.setdefault("roles", {})
    if any(r in roles for r in LAYER_ROLES):
        return []
    new = {}
    if spec.get("sub"):
        new["kick_sub"] = sub_levels(style)
    if spec.get("alt"):
        new["snare_alt"] = alt_levels(style)
    if spec.get("room"):
        new["clap_room"] = clap_levels(style, "room")
    if spec.get("click"):
        new["clap_click"] = clap_levels(style, "click")
    if spec.get("shaker"):
        new["shaker"] = [level([0, 0.5], None, "|x-x- x-x- x-x- x-x-|"), level([0.5, 1], None, "|xgxg xgxg xgxg xgxg|")]
    if spec.get("perc"):
        hits, rot = spec["perc"]
        new["perc"] = [level([0.3, 1], None, hits=hits, steps=16, rotation=rot, hit="ghost")]
    new = {r: lv for r, lv in new.items() if lv}
    for r, lv in new.items():
        roles[r] = lv
        style.setdefault("dynamics", {}).setdefault("roles", {})[r] = DYNAMICS[r]
    start = style.get("start", {})
    if "perc" in new and "pieces" in start and "perc" not in start["pieces"]:
        start["pieces"] = start["pieces"] + ["perc"]  # a copy: the generators share the list between styles
    return list(new)


def spec_for(sid, genre, style):
    if sid in LAYERS:
        return LAYERS[sid]
    spec = dict(GENRES.get(genre, {}))
    if spec.get("perc") == 1:  # a euclidean ghost that differs from style to style
        h = zlib.crc32(sid.encode())
        spec["perc"] = ((3, 5, 7)[h % 3], (h >> 3) % 5)
    return spec


def with_tag(style):
    tags = style.setdefault("tags", [])
    if KIT_TAG not in tags and len(tags) < 12:
        tags.append(KIT_TAG)


def edit_text(text, old, new):
    """The same change as a text insertion, for files whose layout is hand-made. None when the text does not have the expected shape."""
    out = text
    added = {r: lv for r, lv in new["roles"].items() if r not in old.get("roles", {})}
    if not added and new.get("tags") == old.get("tags"):
        return text
    if added:
        lines = "".join('    "%s": %s,\n' % (r, json.dumps(lv, ensure_ascii=False)) for r, lv in added.items())
        dyn = "".join('      "%s": %s,\n' % (r, json.dumps(new["dynamics"]["roles"][r])) for r in added)
        m = re.search(r'^  "roles": \{\n', out, re.M)
        d = re.search(r'^    "roles": \{\n', out, re.M)
        if not m or not d or d.start() > m.start():
            return None
        out = out[:m.end()] + lines + out[m.end():]
        d = re.search(r'^    "roles": \{\n', out, re.M)
        out = out[:d.end()] + dyn + out[d.end():]
        if new["start"].get("pieces") != old["start"].get("pieces"):
            n = re.search(r'("start":\s*\{[^}]*?"pieces":\s*\[)([^\]]*)(\])', out)
            if not n:
                return None
            out = out[:n.end(2)] + ', "perc"' + out[n.end(2):]
    if new.get("tags") != old.get("tags"):
        n = re.search(r'("tags":\s*\[)([^\]]*)(\])', out)
        if not n:
            return None
        out = out[:n.end(2)] + ', "%s"' % KIT_TAG + out[n.end(2):]
    return out


def main(ids):
    paths = sorted(glob.glob(os.path.join(STYLES, "*", "*.json")))
    if ids:
        paths = [p for p in paths if os.path.basename(p)[:-5] in ids]
    changed = skipped = 0
    for path in paths:
        sid = os.path.basename(path)[:-5]
        genre = os.path.basename(os.path.dirname(path))
        text = open(path, encoding="utf-8").read()
        old = json.loads(text)
        if old.get("schema") != 2 or sid in EXCLUDE:
            continue
        style = copy.deepcopy(old)
        added = add_layers(style, spec_for(sid, genre, old))
        if added or any(r in style.get("roles", {}) for r in LAYER_ROLES):
            with_tag(style)
        if style == old:
            continue
        plain = json.dumps(old, indent=2, ensure_ascii=False) + "\n" == text
        if plain:
            out = json.dumps(style, indent=2, ensure_ascii=False) + "\n"
        else:
            out = edit_text(text, old, style)
            if out is None or json.loads(out) != style:
                print("SKIPPED", sid, "(hand layout not recognised)")
                skipped += 1
                continue
        with open(path, "w", encoding="utf-8") as f:
            f.write(out)
        changed += 1
        print("layers ", sid, " ".join(added) or "(tag only)")
    print(changed, "styles changed,", skipped, "skipped")


if __name__ == "__main__":
    main(sys.argv[1:])
