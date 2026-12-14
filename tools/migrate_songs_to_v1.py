#!/usr/bin/env python3
"""Migrate pre-v1 Trado / Casal user files to the clean v1 schema baseline (D132 / C115).

Supported formats:
  - Trado songs (.tradosong / .json with "type": "song"):
      schema 7 -> 1 (plus embedded styles[].schema 2 -> 1)
  - Trado Drummer styles (.json with "type": "style"):
      schema 2 -> 1
  - Trado kits (.xml with <TRADOKIT version="6">):
      version="6" -> version="1"
  - Casal songs (.casalsong / .json with "format": "casal-song"):
      version 2 -> 1

Usage:
  python3 tools/migrate_songs_to_v1.py [--dry-run] [--backup] [-o OUT] PATH [PATH ...]
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path
from typing import Tuple

SUPPORTED_EXTS = {".tradosong", ".casalsong", ".json", ".xml"}


def _atomic_write(path: Path, content: str, backup: bool) -> None:
    if backup:
        bak = path.with_name(path.name + ".bak")
        bak.write_bytes(path.read_bytes())
    fd, tmp_name = tempfile.mkstemp(dir=str(path.parent), prefix=".migrate_v1_", suffix=".tmp")
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="") as f:
            f.write(content)
        os.replace(tmp_name, path)
    except Exception:
        if os.path.exists(tmp_name):
            os.unlink(tmp_name)
        raise


def _update_json_obj_in_place(data: dict) -> Tuple[bool, str]:
    """Mutates parsed JSON dict to v1. Returns (changed, kind)."""
    changed = False
    if data.get("format") == "casal-song":
        ver = data.get("version")
        if ver == 2:
            data["version"] = 1
            return True, "casal-song"
        if ver == 1:
            return False, "casal-song"
        raise ValueError(f"unsupported casal-song version: {ver!r}")

    ftype = data.get("type")
    if ftype == "song":
        schema = data.get("schema")
        if schema == 7:
            data["schema"] = 1
            changed = True
        elif schema != 1:
            raise ValueError(f"unsupported Trado song schema: {schema!r}")
        styles = data.get("styles")
        if isinstance(styles, list):
            for st in styles:
                if isinstance(st, dict) and st.get("type") == "style":
                    if st.get("schema") == 2:
                        st["schema"] = 1
                        changed = True
                    elif st.get("schema") != 1:
                        raise ValueError(f"unsupported embedded style schema: {st.get('schema')!r}")
        return changed, "trado-song"

    if ftype == "style":
        schema = data.get("schema")
        if schema == 2:
            data["schema"] = 1
            return True, "trado-style"
        if schema == 1:
            return False, "trado-style"
        raise ValueError(f"unsupported Trado style schema: {schema!r}")

    return False, "unknown"


def _surgical_json_replace(raw: str, kind: str) -> str | None:
    """Replaces schema/version integers while preserving original whitespace/formatting."""
    out = raw
    if kind == "casal-song":
        out = re.sub(r'("version"\s*:\s*)2\b', r"\g<1>1", out, count=1)
    elif kind == "trado-song":
        out = re.sub(r'("schema"\s*:\s*)7\b', r"\g<1>1", out, count=1)
        out = re.sub(r'("schema"\s*:\s*)2\b', r"\g<1>1", out)
    elif kind == "trado-style":
        out = re.sub(r'("schema"\s*:\s*)2\b', r"\g<1>1", out, count=1)
    else:
        return None
    return out


def convert_text(raw: str, suffix: str) -> Tuple[str, bool, str]:
    """Converts file text to v1. Returns (new_text, changed, kind)."""
    ext = suffix.lower()
    if ext == ".xml":
        root = ET.fromstring(raw)
        if root.tag != "TRADOKIT":
            return raw, False, "unknown"
        ver = root.attrib.get("version")
        if ver == "1":
            return raw, False, "trado-kit"
        if ver != "6":
            raise ValueError(f"unsupported TRADOKIT version: {ver!r}")
        updated = re.sub(
            r'(<TRADOKIT\b[^>]*\bversion\s*=\s*")6(")',
            r"\g<1>1\g<2>",
            raw,
            count=1,
        )
        verify = ET.fromstring(updated)
        if verify.attrib.get("version") != "1":
            raise ValueError("failed to update TRADOKIT version attribute")
        return updated, True, "trado-kit"

    data = json.loads(raw)
    if not isinstance(data, dict):
        return raw, False, "unknown"

    expected = json.loads(raw)
    changed, kind = _update_json_obj_in_place(expected)
    if not changed:
        return raw, False, kind

    candidate = _surgical_json_replace(raw, kind)
    if candidate is not None:
        try:
            if json.loads(candidate) == expected:
                return candidate, True, kind
        except json.JSONDecodeError:
            pass

    formatted = json.dumps(expected, indent=2, ensure_ascii=False) + "\n"
    return formatted, True, kind


def collect_files(paths: list[Path]) -> list[Tuple[Path, bool]]:
    """Returns list of (file_path, explicit) pairs."""
    result: list[Tuple[Path, bool]] = []
    for p in paths:
        if p.is_dir():
            for child in sorted(p.rglob("*")):
                if child.is_file() and child.suffix.lower() in SUPPORTED_EXTS:
                    result.append((child, False))
        else:
            result.append((p, True))
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Convert pre-v1 Trado (.tradosong, styles, kits) and Casal (.casalsong) files to v1."
    )
    parser.add_argument("paths", nargs="+", type=Path, help="Files or directories to migrate")
    parser.add_argument("--dry-run", action="store_true", help="Show changes without writing files")
    parser.add_argument("--backup", action="store_true", help="Write a .bak copy before overwriting")
    parser.add_argument("-o", "--output", type=Path, default=None, help="Output file path (single input file only)")
    args = parser.parse_args(argv)

    if args.output is not None and (len(args.paths) != 1 or args.paths[0].is_dir()):
        print("error: --output can only be used with a single input file", file=sys.stderr)
        return 2

    files = collect_files(args.paths)
    converted = 0
    already_v1 = 0
    skipped = 0
    errors = 0

    for path, explicit in files:
        if not path.is_file():
            print(f"error: not found: {path}", file=sys.stderr)
            errors += 1
            continue
        try:
            raw = path.read_text(encoding="utf-8")
            new_text, changed, kind = convert_text(raw, path.suffix)
        except Exception as exc:
            if explicit:
                print(f"error: {path}: {exc}", file=sys.stderr)
                errors += 1
            else:
                skipped += 1
            continue

        if kind == "unknown":
            if explicit:
                print(f"error: {path}: unrecognized Trado/Casal file", file=sys.stderr)
                errors += 1
            else:
                skipped += 1
            continue

        if not changed:
            already_v1 += 1
            if args.output is not None and not args.dry_run:
                _atomic_write(args.output, raw, backup=False)
            continue

        target = args.output if args.output is not None else path
        action = "would migrate" if args.dry_run else "migrated"
        print(f"{action} [{kind}]: {path}" + (f" -> {target}" if target != path else ""))
        if not args.dry_run:
            _atomic_write(target, new_text, backup=(args.backup and target == path))
        converted += 1

    print(f"Summary: {converted} migrated, {already_v1} already v1, {skipped} skipped, {errors} errors")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
