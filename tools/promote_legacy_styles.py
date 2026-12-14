#!/usr/bin/env python3
"""Screen the legacy Drummer styles for promotion to factory styles (D141 / E68.1).

Reads a folder of legacy styles (schema 2), migrates them in memory to schema 1, drops the song-* ones, groups the
rest by rhythmic skeleton against the factory styles (and against each other), keeps the richest of each group,
removes the fills already in a factory style or in a richer candidate, and checks points 2 to 6 of the D141 bar.

Skeleton (D141, point 1): kick, snare and hat of the lowest-X anchor level (hat: the lowest-X level of the `hat`
role, `ride` if there is none), each folded to 16 steps keeping the strongest symbol of the bars. Two styles whose
skeletons differ in at most --threshold (default 2) of the 48 cells are the same skeleton.

Usage:
  python3 tools/promote_legacy_styles.py LEGACY_DIR                       summary of every genre, writes nothing
  python3 tools/promote_legacy_styles.py LEGACY_DIR --genres pop,ballad --out work/e68-pop-ballad
                                                                          candidates of one batch + build/audit/promote/<batch>.csv
  python3 tools/promote_legacy_styles.py --check work/e68-pop-ballad      re-check styles already in a work folder

It never writes into the factory folder, and never overwrites a file in --out unless --force (hand fixes live there).
"""

from __future__ import annotations

import argparse
import copy
import csv
import json
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from migrate_songs_to_v1 import convert_text  # noqa: E402

REPO_ROOT = Path(__file__).resolve().parent.parent
GENRES = ["rock", "pop", "metal", "punk", "ballad", "funk", "soul", "rnb", "country", "blues", "jazz", "latin",
          "reggae", "hip-hop", "house", "techno", "electro", "breakbeat", "disco", "edm"]
# Genres whose snare must carry a Note Repeat or a flam (D141, point 4).
SNARE_FX_GENRES = {"rock", "metal", "punk", "funk", "hip-hop", "rnb", "breakbeat"}
MAIN_ROLES = ["kick", "snare", "rim", "clap", "hat", "hat_open", "ride"]  # roles that must carry `feel`
LAYER_ROLES = {"kick_sub", "snare_alt", "clap_room", "clap_click", "shaker", "perc", "cowbell"}
SYMS = ("accent", "normal", "ghost")
RANK = {"-": 0, "g": 1, "o": 2, "x": 2, "O": 3, "X": 3}
BLANK = "-" * 16
SIZES = ("beat", "half", "bar")
MIN_ANCHORS = 3
MIN_FILLS = 2
CRASH_Y_MIN = 0.5
DESC_MAX = 300


# --------------------------------------------------------------------------------------------------------------------
# Loading
# --------------------------------------------------------------------------------------------------------------------

def load_style(path: Path, migrate: bool) -> dict:
    raw = path.read_text(encoding="utf-8")
    if migrate:
        raw, _, kind = convert_text(raw, ".json")
        if kind != "trado-style":
            raise ValueError(f"not a Trado style ({kind})")
    d = json.loads(raw)
    if d.get("type") != "style" or d.get("schema") != 1:
        raise ValueError("not a schema 1 style")
    return d


def load_dir(folder: Path, migrate: bool) -> tuple[list[dict], list[tuple[str, str]]]:
    styles, bad = [], []
    for p in sorted(folder.rglob("*.json")):
        try:
            d = load_style(p, migrate)
            d["_path"] = str(p)
            styles.append(d)
        except (ValueError, KeyError, json.JSONDecodeError) as e:
            bad.append((p.name, str(e)))
    return styles, bad


def genre_of(d: dict) -> str:
    g = [t for t in d.get("tags", []) if t in GENRES]
    return g[0] if len(g) == 1 else "?"


# --------------------------------------------------------------------------------------------------------------------
# Skeleton
# --------------------------------------------------------------------------------------------------------------------

def bars(tab: str) -> list[str]:
    return tab.replace(" ", "").strip("|").split("|")


def fold(tab: str | None) -> str:
    if not tab:
        return BLANK
    bs = bars(tab)
    return "".join(max((b[i] for b in bs if len(b) > i), key=RANK.__getitem__, default="-") for i in range(16))


def lowest(levels: list) -> dict | None:
    lv = [l for l in levels if isinstance(l, dict) and "pattern" in l]
    return min(lv, key=lambda l: (l["x"][0], (l.get("y") or [0, 1])[0])) if lv else None


def skeleton(d: dict) -> tuple[str, str, str]:
    anchors = d.get("anchor") or []
    p = min(anchors, key=lambda l: l["x"][0])["pattern"] if anchors else {}
    backbeat = next((p[r] for r in ("snare", "clap", "rim") if r in p), None)
    roles = d.get("roles", {})
    hat = lowest(roles.get("hat", [])) or lowest(roles.get("ride", []))
    return fold(p.get("kick")), fold(backbeat), fold(hat["pattern"] if hat else None)


def distance(a: tuple, b: tuple) -> int:
    return sum(x != y for u, v in zip(a, b) for x, y in zip(u, v))


# --------------------------------------------------------------------------------------------------------------------
# The bar (points 2 to 6)
# --------------------------------------------------------------------------------------------------------------------

def tab_key(tab: str) -> str:
    return tab.replace(" ", "")


def fill_key(fill: dict) -> tuple:
    return tuple(sorted((r, tab_key(t)) for r, t in fill["pattern"].items()))


def used_roles(d: dict) -> set[str]:
    used = set()
    for a in d.get("anchor", []):
        used.update(a["pattern"])
    for role, levels in d.get("roles", {}).items():
        if isinstance(levels, list) and levels:
            used.add(role)
    return used


def has_ghost(d: dict, role: str) -> bool:
    tabs = [a["pattern"][role] for a in d.get("anchor", []) if role in a["pattern"]]
    tabs += [l["pattern"] for l in d.get("roles", {}).get(role, []) if isinstance(l, dict) and "pattern" in l]
    return any("g" in tab_key(t) for t in tabs)


def effective(block: dict | None, role: str) -> dict:
    """Symbol -> value of a feel/repeat/flam/chance block for a role (role over default)."""
    if not block:
        return {}
    out = dict(block.get("default") or {})
    out.update((block.get("roles") or {}).get(role) or {})
    return out


def check_anchors(d: dict) -> list[str]:
    out = []
    anchors = sorted(d.get("anchor", []), key=lambda l: l["x"][0])
    if len(anchors) < MIN_ANCHORS:
        out.append(f"anchors({len(anchors)}/{MIN_ANCHORS})")
    for prev, cur in zip(anchors, anchors[1:]):
        roles = [r for r in ("kick", "snare", "clap", "rim") if r in prev["pattern"] or r in cur["pattern"]]
        if all(tab_key(prev["pattern"].get(r, "")) == tab_key(cur["pattern"].get(r, "")) for r in roles):
            out.append(f"anchor-flat({prev.get('id', '?')}>{cur.get('id', '?')})")
    return out


def check_y(d: dict) -> list[str]:
    out = []
    roles = d.get("roles", {})

    def levels(role):
        return [l for l in roles.get(role, []) if isinstance(l, dict)]

    if not any(l.get("y") and l["y"][0] > 0 for r in ("hat_open", "ride") for l in levels(r)):
        out.append("y-open-or-ride")
    if not any(l.get("y") and l["y"][0] >= CRASH_Y_MIN and l["y"][1] > 0.9 for l in levels("crash")):
        out.append("y-crash")
    return out


def check_fx(d: dict, genre: str) -> list[str]:
    out = []
    used = used_roles(d)
    main = [r for r in MAIN_ROLES if r in used]
    feel = d.get("feel")
    if not feel:
        out.append("feel(none)")
    else:
        miss = [r for r in main if r not in (feel.get("roles") or {})]
        if miss:
            out.append("feel(" + ",".join(miss) + ")")
    ghosts = [r for r in sorted(used) if has_ghost(d, r)]
    chance = d.get("chance")
    if ghosts:
        if not chance:
            out.append("chance(none)")
        else:
            miss = [r for r in ghosts if "ghost" not in effective(chance, r)]
            if miss:
                out.append("chance(" + ",".join(miss) + ")")
    if genre in SNARE_FX_GENRES and not snare_fx(d, backbeat_role(d)):
        out.append("snare-repeat-or-flam")
    return out


def check_fills(d: dict) -> list[str]:
    out = []
    for size in SIZES:
        n = len((d.get("fills") or {}).get(size, []))
        if n < MIN_FILLS:
            out.append(f"fills-{size}({n}/{MIN_FILLS})")
    return out


def check_meta(d: dict) -> list[str]:
    out = []
    tags = d.get("tags", [])
    ng = sum(t in GENRES for t in tags)
    if ng != 1:
        out.append(f"genre-tags({ng})")
    if "layers" not in tags:
        out.append("tag-layers")
    if not used_roles(d) & LAYER_ROLES:
        out.append("no-layer-roles")
    if not re.search(r"\(\d{2,3}\)\s*$", d.get("name", "")):
        out.append("name-tempo")
    desc = d.get("description", "")
    if len(desc) > DESC_MAX:
        out.append(f"desc-len({len(desc)}/{DESC_MAX})")
    if not (re.search(r"\bX\b|[Cc]omplexity", desc) and re.search(r"\bY\b|[Ii]ntensity", desc)):
        out.append("desc-xy")
    return out


PIECE_ROLES = {"kick": {"kick", "kick_sub"}, "snare": {"snare", "snare_alt"}, "clap": {"clap", "clap_room", "clap_click"},
               "rim": {"rim"}, "hihat": {"hat", "hat_open", "shaker"}, "ride": {"ride"}, "crash": {"crash"},
               "toms": {f"tom{i}" for i in range(1, 7)}, "perc": {"perc", "cowbell"}}


def check_pieces(d: dict) -> list[str]:
    """start.pieces with no material left (stylecheck error), e.g. toms that only sounded in the fills just removed."""
    roles = used_roles(d)
    for size in SIZES:
        for fl in (d.get("fills") or {}).get(size, []):
            roles.update(fl["pattern"])
    return [f"pieces({p})" for p in d.get("start", {}).get("pieces", []) if p in PIECE_ROLES and not roles & PIECE_ROLES[p]]


def check_all(d: dict, genre: str) -> list[str]:
    return check_anchors(d) + check_y(d) + check_fx(d, genre) + check_fills(d) + check_pieces(d) + check_meta(d)


def richness(d: dict) -> int:
    """Rough amount of content, only to pick one style out of a group (never a pass/fail)."""
    n = 2 * len(d.get("anchor", [])) + len([r for r, l in d.get("roles", {}).items() if l])
    n += sum(len(v) for v in (d.get("fills") or {}).values())
    n += sum(4 for b in ("feel", "chance", "repeat", "flam") if d.get(b) and (d[b].get("roles") or d[b].get("default")))
    n += 2 * len(used_roles(d) & LAYER_ROLES)
    return n


# --------------------------------------------------------------------------------------------------------------------
# Completion from the closest same-genre style that has the block
# --------------------------------------------------------------------------------------------------------------------

# A role without an entry in the donor's feel follows the role it sits with (backbeat, pulse).
FEEL_ALIAS = {"rim": "snare", "clap": "snare", "hat_open": "hat", "ride": "hat"}


def donors_for(d: dict, genre: str, factory: list[dict], legacy: list[dict]) -> list[tuple[dict, str]]:
    """Same-genre styles, closest skeleton first: the factory ones, then the other legacy ones (origin tag)."""
    sk = skeleton(d)
    out = []
    for origin, pool in ((" ", factory), ("@legacy", legacy)):
        same = [f for f in pool if genre_of(f) == genre and f["id"] != d["id"]]
        out += [(f, origin) for f in sorted(same, key=lambda f: (distance(sk, skeleton(f)), f["id"]))]
    return out


def backbeat_role(d: dict) -> str | None:
    pats = [a["pattern"] for a in d.get("anchor", [])]
    return next((r for r in ("snare", "clap", "rim") if any(r in p for p in pats)), None)


def fx_on(d: dict, block: str, role: str | None) -> bool:
    """True if the repeat (>1) or flam (true) block does something to the role."""
    vals = effective(d.get(block), role).values()
    return any(v is True for v in vals) if block == "flam" else any(isinstance(v, int) and v > 1 for v in vals)


def snare_fx(d: dict, role: str | None) -> bool:
    return fx_on(d, "repeat", role) or fx_on(d, "flam", role)


def align_choke(d: dict) -> bool:
    """Roles of a choke group must share each symbol's feel value, used or not (stylecheck: chokeFeelDiffers)."""
    feel = d.get("feel")
    if not feel:
        return False
    changed = False
    for members in d.get("choke", []):
        for sym in SYMS:
            vals = [effective(feel, r).get(sym) for r in members]
            first = next((v for v in vals if v is not None), None)
            if len(set(vals)) > 1 and first is not None:
                for r in members:
                    feel.setdefault("roles", {})[r] = {**(feel.get("roles") or {}).get(r, {}), sym: first}
                changed = True
    return changed


def complete(d: dict, genre: str, donors: list[tuple[dict, str]]) -> list[str]:
    """Copy missing feel / chance / snare repeat+flam from the closest donors (D141: factory first, then legacy)."""
    filled = []
    used = used_roles(d)
    main = [r for r in MAIN_ROLES if r in used]
    ghosts = [r for r in sorted(used) if has_ghost(d, r)]

    def uncovered(block: str) -> list[str]:
        if block == "feel":
            return [r for r in main if r not in ((d.get("feel") or {}).get("roles") or {})]
        return [r for r in ghosts if "ghost" not in effective(d.get("chance"), r)]

    for block in ("feel", "chance"):
        for donor, origin in donors:
            todo = uncovered(block)
            src = donor.get(block)
            if (not todo and d.get(block)) or not src or not (src.get("roles") or src.get("default")):
                continue
            if block == "chance" and not ghosts:
                break
            cur = d.setdefault(block, {})
            if src.get("default") and not cur.get("default"):
                cur["default"] = copy.deepcopy(src["default"])
            for r in todo:
                entry = (src.get("roles") or {}).get(r) or (src.get("roles") or {}).get(FEEL_ALIAS.get(r, ""))
                if entry and block == "feel":
                    cur.setdefault("roles", {})[r] = copy.deepcopy(entry)
            tag = block + origin.strip()
            if tag not in filled:
                filled.append(tag)
            if not uncovered(block):
                break
    role = backbeat_role(d)
    if genre in SNARE_FX_GENRES and role and not snare_fx(d, role):
        for donor, origin in donors:
            drole = backbeat_role(donor) or role
            if snare_fx(donor, drole):
                for block in ("repeat", "flam"):
                    if fx_on(donor, block, drole):
                        d.setdefault(block, {}).setdefault("roles", {})[role] = effective(donor.get(block), drole)
                filled.append(f"{role}-fx{origin.strip()}")
                break
    if align_choke(d):
        filled.append("choke-feel")
    return filled


# --------------------------------------------------------------------------------------------------------------------
# Screening
# --------------------------------------------------------------------------------------------------------------------

def screen(legacy: list[dict], factory: list[dict], threshold: int) -> list[dict]:
    """One record per legacy style: status, ref, and (for candidates) the completed style and its missing list."""
    factory_ids = {f["id"] for f in factory}
    fsk = [(f["id"], skeleton(f)) for f in factory]
    records = []
    pool = []
    for d in legacy:
        rec = {"d": d, "id": d["id"], "genre": genre_of(d), "name": d.get("name", ""), "status": "", "ref": ""}
        records.append(rec)
        if d["id"].startswith("song-"):
            rec["status"] = "song"
        elif d["id"] in factory_ids:
            rec["status"], rec["ref"] = "promoted", d["id"]
        else:
            sk = skeleton(d)
            near = min(((distance(sk, s), i) for i, s in fsk), default=(99, ""))
            if near[0] <= threshold:
                rec["status"], rec["ref"] = "dup-factory", near[1]
            else:
                rec["sk"] = sk
                rec["rank"] = (len(check_all(d, rec["genre"])), -richness(d), d["id"])  # least to fix, then richest
                pool.append(rec)
    pool.sort(key=lambda r: r["rank"])
    reps = []
    for rec in pool:
        near = next((r for r in reps if distance(rec["sk"], r["sk"]) <= threshold), None)
        if near:
            rec["status"], rec["ref"] = "merged", near["id"]
        else:
            rec["status"] = "candidate"
            reps.append(rec)
    # Fills: drop what a factory style or a richer candidate already has (and repeats inside the style).
    seen = {fill_key(fl) for f in factory for size in SIZES for fl in (f.get("fills") or {}).get(size, [])}
    for rec in reps:
        d = rec["d"] = copy.deepcopy(rec["d"])
        rec["dropped"] = 0
        for size in SIZES:
            kept = []
            for fl in (d.get("fills") or {}).get(size, []):
                k = fill_key(fl)
                if k in seen:
                    rec["dropped"] += 1
                else:
                    seen.add(k)
                    kept.append(fl)
            if d.get("fills") and size in d["fills"]:
                d["fills"][size] = kept
        rec["filled"] = complete(d, rec["genre"], donors_for(d, rec["genre"], factory, legacy))
        rec["missing"] = check_all(d, rec["genre"])
    return records


def evaluate_folder(folder: Path, factory: list[dict]) -> list[dict]:
    """--check: the bar on styles already in a work folder (no grouping; fills compared with the factory only)."""
    styles, bad = load_dir(folder, migrate=False)
    for name, err in bad:
        print(f"  {name}: {err}", file=sys.stderr)
    seen = {fill_key(fl) for f in factory for size in SIZES for fl in (f.get("fills") or {}).get(size, [])}
    out = []
    for d in styles:
        genre = genre_of(d)
        missing = check_all(d, genre)
        dup = sum(fill_key(fl) in seen for size in SIZES for fl in (d.get("fills") or {}).get(size, []))
        if dup:
            missing.append(f"fills-in-factory({dup})")
        out.append({"d": d, "id": d["id"], "genre": genre, "name": d.get("name", ""), "status": "candidate",
                    "ref": "", "missing": missing, "filled": [], "dropped": 0})
    return out


# --------------------------------------------------------------------------------------------------------------------
# Output
# --------------------------------------------------------------------------------------------------------------------

def dump(obj, indent: int = 0, width: int = 100) -> str:
    """JSON with short containers on one line, like the factory files."""
    flat = json.dumps(obj, ensure_ascii=False)
    pad = "  " * indent
    if not isinstance(obj, (dict, list)) or not obj or (len(flat) + len(pad) <= width and indent > 0):
        return flat
    inner = "  " * (indent + 1)
    if isinstance(obj, list):
        return "[\n" + ",\n".join(inner + dump(v, indent + 1, width) for v in obj) + "\n" + pad + "]"
    return "{\n" + ",\n".join(f"{inner}{json.dumps(k, ensure_ascii=False)}: {dump(v, indent + 1, width)}"
                              for k, v in obj.items()) + "\n" + pad + "}"


def run_stylecheck(binary: str, path: Path) -> str:
    r = subprocess.run([binary, str(path)], capture_output=True, text=True, check=False)
    m = re.search(r"(\d+) error\(s\), (\d+) warning\(s\)", r.stdout)
    return f"{m.group(1)}/{m.group(2)}" if m else f"exit {r.returncode}"


def write_csv(path: Path, rows: list[dict]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["id", "genre", "status", "ref", "ready", "missing", "filled", "fills_dropped",
                    "fills_beat", "fills_half", "fills_bar", "stylecheck", "name"])
        for r in rows:
            d = r["d"]
            fills = d.get("fills") or {}
            cand = r["status"] == "candidate"
            w.writerow([r["id"], r["genre"], r["status"], r["ref"],
                        ("yes" if not r["missing"] else "no") if cand else "",
                        ";".join(r.get("missing", [])), ";".join(r.get("filled", [])),
                        r.get("dropped", "") if cand else "",
                        *(len(fills.get(s, [])) if cand else "" for s in SIZES),
                        r.get("stylecheck", ""), r["name"]])


def summary(records: list[dict]) -> None:
    cols = ["legacy", "song", "promoted", "dup-factory", "merged", "candidate", "ready"]
    print(f"{'genre':10}" + "".join(f"{c:>12}" for c in cols))
    total = dict.fromkeys(cols, 0)
    for g in GENRES + ["?"]:
        rs = [r for r in records if r["genre"] == g]
        if not rs:
            continue
        row = {"legacy": len(rs), **{s: sum(r["status"] == s for r in rs) for s in cols[1:6]},
               "ready": sum(r["status"] == "candidate" and not r["missing"] for r in rs)}
        print(f"{g:10}" + "".join(f"{row[c]:>12}" for c in cols))
        for c in cols:
            total[c] += row[c]
    print(f"{'total':10}" + "".join(f"{total[c]:>12}" for c in cols))


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("legacy", nargs="?", type=Path, help="folder with the legacy styles (schema 2)")
    ap.add_argument("--factory", type=Path, default=REPO_ROOT / "styles", help="factory styles (default: styles/)")
    ap.add_argument("--threshold", type=int, default=2, help="skeleton cells that may differ (default 2, D141)")
    ap.add_argument("--genres", help="comma-separated genres of the batch")
    ap.add_argument("--out", type=Path, help="work folder for the batch candidates (never styles/)")
    ap.add_argument("--batch", help="batch name for the CSV (default: the genres joined by '-')")
    ap.add_argument("--csv-dir", type=Path, default=REPO_ROOT / "build" / "audit" / "promote")
    ap.add_argument("--stylecheck", help="trado_stylecheck binary: adds its errors/warnings to the CSV")
    ap.add_argument("--force", action="store_true", help="overwrite files already in --out")
    ap.add_argument("--check", type=Path, help="re-check the styles of a work folder against the bar and exit")
    args = ap.parse_args(argv)

    factory, bad = load_dir(args.factory, migrate=False)
    if bad:
        for name, err in bad:
            print(f"factory {name}: {err}", file=sys.stderr)
        return 2

    if args.check:
        rows = evaluate_folder(args.check, factory)
        for r in sorted(rows, key=lambda r: r["id"]):
            print(f"{r['id']:44} {'ready' if not r['missing'] else 'missing: ' + ' '.join(r['missing'])}")
        print(f"{sum(not r['missing'] for r in rows)}/{len(rows)} ready")
        return 0

    if not args.legacy or not args.legacy.is_dir():
        ap.error("LEGACY_DIR is required (a folder)")
    genres = [g for g in (args.genres or "").split(",") if g]
    for g in genres:
        if g not in GENRES:
            ap.error(f"unknown genre {g!r}")
    if args.out:
        out = args.out.resolve()
        for protected in (args.factory.resolve(), (REPO_ROOT / "styles").resolve()):
            if out == protected or protected in out.parents:
                ap.error(f"--out must not be inside {protected}")
        if not genres:
            ap.error("--out needs --genres")

    legacy, bad = load_dir(args.legacy, migrate=True)
    for name, err in bad:
        print(f"skipped {name}: {err}", file=sys.stderr)
    records = screen(legacy, factory, args.threshold)
    summary(records)

    if not genres:
        return 0
    batch = args.batch or "-".join(genres)
    rows = [r for r in records if r["genre"] in genres]
    rows.sort(key=lambda r: (r["status"] != "candidate", bool(r.get("missing")), r["genre"], r["id"]))
    if args.out:
        for r in rows:
            if r["status"] != "candidate":
                continue
            target = args.out / r["genre"] / f"{r['id']}.json"
            if target.exists() and not args.force:
                print(f"exists, kept (use --force): {target}", file=sys.stderr)
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            style = {k: v for k, v in r["d"].items() if not k.startswith("_")}
            target.write_text(dump(style) + "\n", encoding="utf-8")
            if args.stylecheck:
                r["stylecheck"] = run_stylecheck(args.stylecheck, target)
    csv_path = args.csv_dir / f"{batch}.csv"
    write_csv(csv_path, rows)
    cands = [r for r in rows if r["status"] == "candidate"]
    print(f"\nbatch {batch}: {len(cands)} candidates, {sum(not r['missing'] for r in cands)} ready -> {csv_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
