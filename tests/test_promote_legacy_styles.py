#!/usr/bin/env python3
"""Fixture tests for tools/promote_legacy_styles.py (D141 / E68.1).

Fixtures in tests/data/promote/: one factory style (rock-base) and three legacy styles:
  pass.json   meets the whole bar
  dup.json    skeleton one step away from the factory style
  short.json  does not reach the bar (and has fills the factory style and `pass` already have)
The test adds a song-*, a twin of `pass`, and a legacy copy of the factory id on the fly.
"""

from __future__ import annotations

import argparse
import csv
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
SCRIPT = REPO_ROOT / "tools" / "promote_legacy_styles.py"
DATA = REPO_ROOT / "tests" / "data" / "promote"


def run(*args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run([sys.executable, str(SCRIPT), *args], capture_output=True, text=True, check=False)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--stylecheck", type=Path, default=None, help="Optional trado_stylecheck binary")
    args = parser.parse_args()
    sc = args.stylecheck if args.stylecheck and args.stylecheck.is_file() else None

    with tempfile.TemporaryDirectory(prefix="promote_test_") as tmp:
        tmp_dir = Path(tmp)
        legacy = tmp_dir / "legacy"
        shutil.copytree(DATA / "legacy", legacy)
        factory = DATA / "factory"
        work, csv_dir = tmp_dir / "work", tmp_dir / "csv"

        # Extra legacy files built from `pass`: a song-*, a twin one kick step away, and the factory id again.
        base = json.loads((legacy / "pass.json").read_text(encoding="utf-8"))
        song = dict(base, id="song-test")
        twin = json.loads(json.dumps(base))
        twin.update(id="rock-pass-twin-100", name="Rock · Fixture Twin (100)")
        twin["anchor"][0]["pattern"]["kick"] = "|O--- ---o -O-- --o-|"
        del twin["feel"], twin["fills"]
        promoted = dict(json.loads((legacy / "dup.json").read_text(encoding="utf-8")), id="rock-base")
        for name, style in (("song.json", song), ("twin.json", twin), ("promoted.json", promoted)):
            (legacy / name).write_text(json.dumps(style), encoding="utf-8")

        # 1. No --genres: summary only, nothing written.
        res = run(str(legacy), "--factory", str(factory), "--csv-dir", str(csv_dir))
        assert res.returncode == 0, res.stderr
        rock = next(l.split() for l in res.stdout.splitlines() if l.startswith("rock "))
        assert rock[1:] == ["6", "1", "1", "1", "1", "2", "1"], res.stdout  # legacy song promoted dup merged cand ready
        assert not csv_dir.exists() and not work.exists()

        # 2. A batch: CSV + candidates in the work folder.
        cmd = [str(legacy), "--factory", str(factory), "--genres", "rock", "--out", str(work), "--csv-dir", str(csv_dir)]
        if sc:
            cmd += ["--stylecheck", str(sc)]
        res = run(*cmd)
        assert res.returncode == 0, res.stderr
        rows = {r["id"]: r for r in csv.DictReader((csv_dir / "rock.csv").open(encoding="utf-8"))}
        st = {i: (r["status"], r["ref"]) for i, r in rows.items()}
        assert st == {
            "rock-pass-100": ("candidate", ""),
            "rock-short-90": ("candidate", ""),
            "rock-dup-100": ("dup-factory", "rock-base"),
            "rock-pass-twin-100": ("merged", "rock-pass-100"),
            "rock-base": ("promoted", "rock-base"),
            "song-test": ("song", ""),
        }, st
        ok = rows["rock-pass-100"]
        assert ok["ready"] == "yes" and ok["missing"] == "" and ok["filled"] == "", ok
        assert (ok["fills_beat"], ok["fills_half"], ok["fills_bar"]) == ("2", "2", "2")
        short = rows["rock-short-90"]
        assert short["ready"] == "no" and short["fills_dropped"] == "3", short
        assert short["filled"] == "feel;snare-fx;choke-feel", short["filled"]
        for code in ("anchors(1/3)", "y-open-or-ride", "y-crash", "fills-beat(1/2)", "fills-half(0/2)"):
            assert code in short["missing"].split(";"), short["missing"]
        assert "pieces(toms)" in short["missing"].split(";"), short["missing"]  # its only tom was a repeated fill
        if sc:  # `short` has exactly that one stylecheck error; its choke group's feel was aligned (no warning)
            assert ok["stylecheck"] == "0/0" and short["stylecheck"] == "1/0", (ok, short)
        written = sorted(p.name for p in work.rglob("*.json"))
        assert written == ["rock-pass-100.json", "rock-short-90.json"], written

        # 3. The short candidate got its feel and snare repeat from the factory style, and lost the repeated fills.
        out = json.loads((work / "rock" / "rock-short-90.json").read_text(encoding="utf-8"))
        assert out["schema"] == 1 and out["feel"]["roles"]["snare"]["normal"] == 8
        assert out["repeat"]["roles"]["snare"] == {"ghost": 2}
        assert out["feel"]["roles"]["hat_open"]["normal"] == out["feel"]["roles"]["hat"]["normal"] == 2  # choke aligned
        assert [f["id"] for f in out["fills"]["beat"]] == ["sb2"] and out["fills"]["half"] == []

        # 4. Hand fixes are never overwritten without --force.
        target = work / "rock" / "rock-short-90.json"
        target.write_text("{}", encoding="utf-8")
        res = run(*cmd)
        assert res.returncode == 0 and target.read_text(encoding="utf-8") == "{}", res.stderr
        res = run(*cmd, "--force")
        assert res.returncode == 0 and json.loads(target.read_text(encoding="utf-8"))["id"] == "rock-short-90"

        # 5. --check re-reads a work folder.
        res = run("--check", str(work), "--factory", str(factory))
        assert res.returncode == 0, res.stderr
        assert "1/2 ready" in res.stdout and "rock-pass-100" in res.stdout, res.stdout

        # 6. Refusals: --out inside the factory folder, --out without --genres, unknown genre.
        for bad in (["--genres", "rock", "--out", str(factory / "x")], ["--out", str(work)], ["--genres", "nope"]):
            res = run(str(legacy), "--factory", str(factory), "--csv-dir", str(csv_dir), *bad)
            assert res.returncode != 0, bad
        assert not (factory / "x").exists()

    print("promote_legacy_styles_test: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
