#!/usr/bin/env python3
"""Fixture tests for tools/migrate_songs_to_v1.py (D132 / C115)."""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
SCRIPT = REPO_ROOT / "tools" / "migrate_songs_to_v1.py"

PRE_V1_TRADO_SONG = """{
  "schema": 7,
  "type": "song",
  "name": "User Personal Song",
  "styles": [
    {
      "schema": 2,
      "type": "style",
      "id": "custom-rock",
      "name": "Custom Rock",
      "start": { "x": 0.4, "y": 0.5, "pieces": ["kick", "snare"] },
      "anchor": [
        {
          "id": "a",
          "x": [0, 1],
          "pattern": {
            "kick": "|O--- ---- O--- ----|",
            "snare": "|---- O--- ---- O---|"
          }
        }
      ],
      "roles": {}
    }
  ],
  "parts": [
    {
      "name": "Verse",
      "length": 16,
      "recipe": { "style": "custom-rock", "x": 0.4, "y": 0.5 },
      "groove": { "rate": "1/8T" }
    },
    {
      "name": "Bridge",
      "length": 12,
      "rows": [{ "instrument": "kick", "steps": "100010001000" }]
    }
  ]
}
"""

PRE_V1_CASAL_SONG = """{
  "format": "casal-song",
  "version": 2,
  "name": "User Casal Song",
  "key": { "root": "C", "scale": "Major" },
  "parts": [
    {
      "name": "Intro",
      "chord": {
        "stepsPerChord": 16,
        "cells": [
          { "degree": 0, "quality": "auto" },
          { "chromatic": 10, "quality": "maj" }
        ]
      }
    }
  ],
  "tracks": [
    {
      "name": "Keys",
      "patterns": [
        {
          "rate": "1/8",
          "lanes": {
            "gate": { "length": 16, "steps": [1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0] }
          }
        }
      ]
    }
  ]
}
"""

PRE_V1_STYLE = """{
  "schema": 2,
  "type": "style",
  "id": "user-beat",
  "name": "User Beat",
  "anchor": [
    {
      "id": "a",
      "x": [0, 1],
      "pattern": {
        "kick": "|O--- ---- O--- ----|",
        "snare": "|---- O--- ---- O---|"
      }
    }
  ],
  "roles": { "hat": [{ "x": [0, 1], "euclid": { "hits": 4 } }] }
}
"""

PRE_V1_KIT = '<TRADOKIT version="6" name="User Kit" channel="10"><ROW out="36" name="Kick" icon="kick" role="kick"/></TRADOKIT>\n'


def run_script(*args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, str(SCRIPT), *args],
        capture_output=True,
        text=True,
        check=False,
    )


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--songcheck", type=Path, default=None, help="Optional trado_songcheck binary")
    parser.add_argument("--stylecheck", type=Path, default=None, help="Optional trado_stylecheck binary")
    parser.add_argument("--casal-check-song", type=Path, default=None, help="Optional casal_check_song binary")
    args = parser.parse_args()

    with tempfile.TemporaryDirectory(prefix="migrate_v1_test_") as tmp:
        tmp_dir = Path(tmp)
        trado_song = tmp_dir / "personal.tradosong"
        casal_song = tmp_dir / "personal.casalsong"
        style_file = tmp_dir / "user-beat.json"
        kit_file = tmp_dir / "user-kit.xml"

        trado_song.write_text(PRE_V1_TRADO_SONG, encoding="utf-8")
        casal_song.write_text(PRE_V1_CASAL_SONG, encoding="utf-8")
        style_file.write_text(PRE_V1_STYLE, encoding="utf-8")
        kit_file.write_text(PRE_V1_KIT, encoding="utf-8")

        # 1. Dry-run reports 4 migrations without touching any file.
        res = run_script("--dry-run", str(tmp_dir))
        assert res.returncode == 0, res.stderr
        assert "4 migrated" in res.stdout, res.stdout
        assert json.loads(trado_song.read_text(encoding="utf-8"))["schema"] == 7
        assert json.loads(casal_song.read_text(encoding="utf-8"))["version"] == 2
        assert ET.fromstring(kit_file.read_text(encoding="utf-8")).attrib["version"] == "6"

        # 2. Single-file -o mode writes v1 output and leaves source untouched.
        out_copy = tmp_dir / "out.casalsong"
        res = run_script("-o", str(out_copy), str(casal_song))
        assert res.returncode == 0, res.stderr
        assert json.loads(out_copy.read_text(encoding="utf-8"))["version"] == 1
        assert json.loads(casal_song.read_text(encoding="utf-8"))["version"] == 2
        out_copy.unlink()

        # 3. Recursive migration with --backup upgrades all 4 fixtures cleanly.
        res = run_script("--backup", str(tmp_dir))
        assert res.returncode == 0, res.stderr
        assert "4 migrated" in res.stdout, res.stdout

        ts = json.loads(trado_song.read_text(encoding="utf-8"))
        assert ts["schema"] == 1 and ts["styles"][0]["schema"] == 1
        assert ts["parts"][0]["groove"]["rate"] == "1/8T"
        assert "groove" not in ts["parts"][1]
        assert json.loads((tmp_dir / "personal.tradosong.bak").read_text(encoding="utf-8"))["schema"] == 7

        cs = json.loads(casal_song.read_text(encoding="utf-8"))
        assert cs["version"] == 1
        assert cs["parts"][0]["chord"]["cells"][1]["chromatic"] == 10
        assert cs["tracks"][0]["patterns"][0]["rate"] == "1/8"
        assert json.loads((tmp_dir / "personal.casalsong.bak").read_text(encoding="utf-8"))["version"] == 2

        st = json.loads(style_file.read_text(encoding="utf-8"))
        assert st["schema"] == 1

        kt = ET.fromstring(kit_file.read_text(encoding="utf-8"))
        assert kt.attrib["version"] == "1"

        # 4. Idempotency: second run migrates 0 files.
        res = run_script(str(tmp_dir))
        assert res.returncode == 0, res.stderr
        assert "0 migrated, 4 already v1" in res.stdout, res.stdout

        # 5. Unsupported version returns non-zero without altering the file.
        bad = tmp_dir / "future.tradosong"
        bad_text = '{"schema": 99, "type": "song", "name": "Future", "parts": []}\n'
        bad.write_text(bad_text, encoding="utf-8")
        res = run_script(str(bad))
        assert res.returncode != 0
        assert bad.read_text(encoding="utf-8") == bad_text

        # 6. Reopen converted fixtures with their native readers.
        for checker, fixture, options in (
            (args.songcheck, trado_song, ("--grid", "--kit", str(kit_file))),
            (args.stylecheck, style_file, ()),
            (args.casal_check_song, casal_song, ()),
        ):
            if checker is not None:
                chk = subprocess.run([str(checker.resolve()), *options, str(fixture)], capture_output=True, text=True, check=False)
                assert chk.returncode == 0, f"{checker.name} failed:\n{chk.stdout}\n{chk.stderr}"

    print("migrate_songs_v1_test: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
