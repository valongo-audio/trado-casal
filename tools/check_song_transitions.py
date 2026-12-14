#!/usr/bin/env python3
"""Verify that factory songs share zero duplicated manual transition patterns (E43.6 / E58.2 / D127).

A manual part is any part without a Drummer `recipe` and with `rows`. Two manual parts are considered
duplicates when they have the same `length` and identical step strings (trimmed to `length`) across
their instruments.

Usage:
    tools/check_song_transitions.py [songs/factory | file1.json file2.json ...]
"""
import glob
import json
import os
import sys
from collections import defaultdict


def collect_paths(args):
    if not args:
        return sorted(glob.glob("songs/factory/**/*.json", recursive=True))
    paths = []
    for arg in args:
        if os.path.isdir(arg):
            paths.extend(sorted(glob.glob(os.path.join(arg, "**", "*.json"), recursive=True)))
        else:
            paths.append(arg)
    return sorted(set(paths))


def part_signature(part):
    length = part["length"]
    rows = []
    for row in part.get("rows", []):
        inst = row.get("instrument", str(row.get("id", "")))
        steps = row.get("steps", "")[:length]
        if "1" in steps:
            rows.append((inst, steps))
    rows.sort()
    return (length, tuple(rows))


def main():
    paths = collect_paths(sys.argv[1:])
    if not paths:
        print("check_song_transitions: no song files found", file=sys.stderr)
        return 2

    seen = defaultdict(list)
    manual_count = 0

    for path in paths:
        with open(path, encoding="utf-8") as f:
            song = json.load(f)
        song_name = song.get("name", path)
        for idx, part in enumerate(song.get("parts", [])):
            if part.get("recipe") is not None or not part.get("rows"):
                continue
            manual_count += 1
            sig = part_signature(part)
            seen[sig].append((path, song_name, idx, part.get("name", f"part {idx + 1}")))

    dupes = {sig: refs for sig, refs in seen.items() if len(refs) > 1}
    if dupes:
        print(
            f"FAIL: {len(dupes)} duplicated manual transition pattern(s) across {len(paths)} song(s) "
            f"({manual_count} manual parts total):",
            file=sys.stderr,
        )
        for sig, refs in sorted(dupes.items(), key=lambda kv: -len(kv[1])):
            length, rows = sig
            insts = ",".join(inst for inst, _ in rows)
            where = "; ".join(f"{os.path.basename(p)} [{name}]" for p, _, _, name in refs)
            print(f"  x{len(refs)} (len={length}, insts={insts}): {where}", file=sys.stderr)
        return 1

    print(
        f"OK: 0 duplicated manual transition patterns across {len(paths)} song(s) "
        f"({manual_count} manual parts checked)."
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
