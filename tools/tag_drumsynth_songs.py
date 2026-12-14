#!/usr/bin/env python3
"""After add_style_layers.py: the factory songs that carry their own copy of a style (D86) get the layered version from styles/ (the copy inside the song wins over
the factory one), and a song whose Drummer parts mostly use styles with layers is tagged `layers`: it draws layer roles (exercised with tests/data/kits/layer-routing.xml), whose
layer rows the Drummer fills. A song file whose layout is not json.dump's is reported and left alone.
Usage: python3 tools/tag_drumsynth_songs.py
"""
import copy, glob, json, os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LAYER_ROLES = ("kick_sub", "snare_alt", "clap_room", "clap_click", "shaker", "perc")
KIT_TAG = "layers"


def has_layers(style):
    return any(r in style.get("roles", {}) for r in LAYER_ROLES)


def without_layers(style):
    s = copy.deepcopy(style)
    for r in LAYER_ROLES:
        s.get("roles", {}).pop(r, None)
        s.get("dynamics", {}).get("roles", {}).pop(r, None)
    pieces = s.get("start", {}).get("pieces")
    if pieces and "perc" in pieces:
        pieces.remove("perc")
    if KIT_TAG in s.get("tags", []):
        s["tags"].remove(KIT_TAG)
    return s


def main():
    library = {}
    for f in glob.glob(os.path.join(ROOT, "styles", "*", "*.json")):
        d = json.load(open(f, encoding="utf-8"))
        library[d["id"]] = d
    changed = 0
    for path in sorted(glob.glob(os.path.join(ROOT, "songs", "factory", "*", "*.json"))):
        text = open(path, encoding="utf-8").read()
        song = json.loads(text)
        old = copy.deepcopy(song)
        embedded = {s["id"]: i for i, s in enumerate(song.get("styles", []))}
        for sid, i in embedded.items():
            cur = library.get(sid)
            mine = song["styles"][i]
            if cur is not None and cur != mine and without_layers(cur) == without_layers(mine):
                song["styles"][i] = copy.deepcopy(cur)
        recipes = [p["recipe"] for p in song["parts"] if p.get("recipe")]
        layered = [r for r in recipes if has_layers(song["styles"][embedded[r["style"]]] if r["style"] in embedded else library.get(r["style"], {}))]
        if recipes and len(layered) * 2 >= len(recipes) and KIT_TAG not in song.get("tags", []):
            song.setdefault("tags", []).append(KIT_TAG)
        if song == old:
            continue
        out = json.dumps(song, indent=2, ensure_ascii=False) + "\n"
        if json.dumps(old, indent=2, ensure_ascii=False) + "\n" != text:
            print("SKIPPED", os.path.relpath(path, ROOT), "(hand layout)")
            continue
        open(path, "w", encoding="utf-8").write(out)
        changed += 1
        print("song   ", os.path.relpath(path, ROOT), "tag" if KIT_TAG in song.get("tags", []) else "no tag")
    print(changed, "songs changed")


if __name__ == "__main__":
    main()
