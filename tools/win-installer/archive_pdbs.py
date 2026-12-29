#!/usr/bin/env python3
"""Checks and keeps the debug symbols of a Windows release build (M1-33.10).

Takes every binary that the setup packs (the stage of package-windows-exe.ps1), finds the .pdb that has the GUID and
age of its CodeView record, and writes <name>.pdb.zip (binaries, .pdb files and manifest.json), its .sha256 and a copy
of the manifest as <name>.symbols.json. The setup never ships the .pdb files.

Fails if a binary has no matching .pdb, if a .pdb has no file and line for our own source, if the stage holds a .pdb
or if it holds a binary that is not listed here. Reza only gets the GUID and age check.
"""
import argparse
import hashlib
import json
import re
import struct
import sys
import uuid
import zipfile
from pathlib import Path

# Product, kind, path in the stage and the source file whose lines the .pdb must have.
BINARIES = [
    ("Trado", "VST3", "vst3/Trado.vst3/Contents/x86_64-win/Trado.vst3", "PluginProcessor.cpp"),
    ("Casal", "VST3", "vst3/Casal.vst3/Contents/x86_64-win/Casal.vst3", "CasalProcessor.cpp"),
    ("Pazo", "pazo-link", "data/bin/pazo-link.exe", "pazo_link.cpp"),
    ("Pazo", "pazo-midi", "data/bin/pazo-midi.exe", "pazo_midi.cpp"),
]
REZA = ("Reza", "VST3", "vst3/Reza.vst3/Contents/x86_64-win/Reza.vst3", None)

MSF_MAGIC = b"Microsoft C/C++ MSF 7.00\r\n\x1aDS\0\0\0"


def fail(message):
    sys.exit(f"archive_pdbs: {message}")


def cstring(data, offset):
    return data[offset:data.index(b"\0", offset)].decode("utf-8", "replace")


def basename(path):
    return re.split(r"[\\/]", path)[-1]


def read_binary(path):
    """CodeView identity, machine and section addresses of a PE32+ file."""
    data = path.read_bytes()
    if data[:2] != b"MZ":
        fail(f"{path} is not a Windows binary")
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        fail(f"{path} has no PE header")
    machine, section_count = struct.unpack_from("<HH", data, pe + 4)
    optional_size = struct.unpack_from("<H", data, pe + 20)[0]
    optional = pe + 24
    if machine != 0x8664 or struct.unpack_from("<H", data, optional)[0] != 0x20B:
        fail(f"{path} is not an x86_64 binary")

    sections = []  # (virtual address, size in memory, offset in the file)
    for index in range(section_count):
        virtual_size, address, raw_size, raw = struct.unpack_from("<IIII", data, optional + optional_size + 40 * index + 8)
        sections.append((address, max(virtual_size, raw_size), raw))

    debug_rva, debug_size = struct.unpack_from("<II", data, optional + 112 + 6 * 8)
    offsets = [raw + debug_rva - address for address, size, raw in sections if address <= debug_rva < address + size]
    if not debug_rva or not offsets:
        fail(f"{path} has no debug directory: it was linked without /DEBUG")
    for entry in range(offsets[0], offsets[0] + debug_size, 28):
        kind, size, _, pointer = struct.unpack_from("<IIII", data, entry + 12)
        if kind == 2 and size > 24 and data[pointer:pointer + 4] == b"RSDS":
            return {
                "guid": uuid.UUID(bytes_le=data[pointer + 4:pointer + 20]),
                "age": struct.unpack_from("<I", data, pointer + 20)[0],
                "pdb": cstring(data, pointer + 24),
                "sections": [address for address, _, _ in sections],
            }
    fail(f"{path} has no CodeView (RSDS) record")


class Pdb:
    """The parts of an MSF 7.0 .pdb that identify it and map its code to source lines."""

    def __init__(self, path):
        self.data = path.read_bytes()
        if not self.data.startswith(MSF_MAGIC):
            raise ValueError("not an MSF 7.0 .pdb")
        self.block_size, _, _, directory_size, _, block_map = struct.unpack_from("<6I", self.data, len(MSF_MAGIC))
        count = -(-directory_size // self.block_size)
        directory = self._join(struct.unpack_from(f"<{count}I", self.data, block_map * self.block_size), directory_size)
        streams = struct.unpack_from("<I", directory)[0]
        sizes = struct.unpack_from(f"<{streams}I", directory, 4)
        position = 4 + 4 * streams
        self.streams = []
        for size in sizes:
            size = 0 if size == 0xFFFFFFFF else size
            count = -(-size // self.block_size)
            self.streams.append((struct.unpack_from(f"<{count}I", directory, position), size))
            position += 4 * count

        info = self.stream(1)
        self.guid = uuid.UUID(bytes_le=info[12:28])
        dbi = self.stream(3)
        self.age = struct.unpack_from("<I", dbi, 8)[0] or struct.unpack_from("<I", info, 8)[0]

    def _join(self, blocks, size):
        return b"".join(self.data[b * self.block_size:(b + 1) * self.block_size] for b in blocks)[:size]

    def stream(self, index):
        return self._join(*self.streams[index])

    def _named_stream(self, name):
        info = self.stream(1)
        length = struct.unpack_from("<I", info, 28)[0]
        strings = info[32:32 + length]
        position = 32 + length
        entries = struct.unpack_from("<I", info, position)[0]
        position += 8
        for _ in range(2):  # the present and the deleted bit sets
            position += 4 + 4 * struct.unpack_from("<I", info, position)[0]
        for entry in range(entries):
            key, value = struct.unpack_from("<II", info, position + 8 * entry)
            if cstring(strings, key) == name:
                return self.stream(value)
        return b""

    def _modules(self):
        """(object name, stream, size of its symbols and old lines, size of its lines) of each linked object."""
        dbi = self.stream(3)
        position, end = 64, 64 + struct.unpack_from("<i", dbi, 24)[0]
        while position < end:
            stream = struct.unpack_from("<H", dbi, position + 34)[0]
            symbols, old_lines, lines = struct.unpack_from("<III", dbi, position + 36)
            name_end = dbi.index(b"\0", position + 64)
            object_end = dbi.index(b"\0", name_end + 1)
            yield cstring(dbi, position + 64), stream, symbols + old_lines, lines
            position = (object_end + 4) & ~3

    def source_line(self, source, sections):
        """One address of the source file, compiled into its own object, as {rva, file, line}; None without it."""
        names = self._named_stream("/names")
        for module, stream, skip, size in self._modules():
            if basename(module).lower() != f"{source}.obj".lower() or stream == 0xFFFF or not size:
                continue
            chunk = self.stream(stream)[skip:skip + size]
            subsections = []
            position = 0
            while position + 8 <= len(chunk):
                kind, length = struct.unpack_from("<II", chunk, position)
                subsections.append((kind, chunk[position + 8:position + 8 + length]))
                position += 8 + ((length + 3) & ~3)
            checksums = next((body for kind, body in subsections if kind == 0xF4), b"")
            for kind, body in subsections:
                if kind != 0xF2 or len(body) < 32:
                    continue
                offset, segment = struct.unpack_from("<IH", body)
                if not 0 < segment <= len(sections):  # code that the linker removed
                    continue
                file_id, count = struct.unpack_from("<II", body, 12)
                file = cstring(names, 12 + struct.unpack_from("<I", checksums, file_id)[0])
                if not count or basename(file).lower() != source.lower():
                    continue
                line_offset, line = struct.unpack_from("<II", body, 24)
                line &= 0xFFFFFF
                if line not in (0xF00F00, 0xFEEFEE):  # code that the compiler hides from debuggers
                    return {"rva": f"0x{sections[segment - 1] + offset + line_offset:x}", "file": file, "line": line}
        return None


def matching_pdb(binary, identity, build_dir):
    name = basename(identity["pdb"])
    if name.lower() != f"{binary.stem}.pdb".lower():
        fail(f"{binary.name} points to {name}, not to {binary.stem}.pdb")
    seen = []
    for candidate in sorted(build_dir.rglob(name)):
        try:
            pdb = Pdb(candidate)
        except (ValueError, IndexError, struct.error):
            seen.append(f"{candidate}: unreadable")
            continue
        if (pdb.guid, pdb.age) == (identity["guid"], identity["age"]):
            return candidate, pdb
        seen.append(f"{candidate}: {pdb.guid} age {pdb.age}")
    fail(f"no .pdb under {build_dir} matches {binary.name} ({identity['guid']} age {identity['age']}). "
         f"Found: {'; '.join(seen) or 'none'}")


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--stage", type=Path, required=True, help="installer-stage of package-windows-exe.ps1")
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--reza-build-dir", type=Path, help="without it the stage must have no Reza")
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--name", required=True)
    parser.add_argument("--tag", help="default: the name")
    parser.add_argument("--commit", default="")
    parser.add_argument("--reza-commit", default="")
    parser.add_argument("--run-id", default="")
    options = parser.parse_args()
    tag = options.tag or options.name
    for value in (options.name, tag):
        if not re.fullmatch(r"[A-Za-z0-9._-]+", value) or value.startswith("."):
            fail(f"unsafe name or tag: {value}")

    expected = BINARIES + ([REZA] if options.reza_build_dir else [])
    if not options.stage.is_dir():
        fail(f"no stage folder: {options.stage}")
    packed = {p.relative_to(options.stage).as_posix() for p in options.stage.rglob("*") if p.is_file()}
    symbols = sorted(p for p in packed if p.lower().endswith(".pdb"))
    if symbols:
        fail(f"the setup would ship debug symbols: {', '.join(symbols)}")
    listed = {relative for _, _, relative, _ in expected}
    unlisted = sorted(p for p in packed - listed if p.lower().endswith((".exe", ".dll", ".vst3")))
    if unlisted:
        fail(f"the setup packs binaries without symbols: {', '.join(unlisted)}")

    entries, files = [], []
    for product, kind, relative, source in expected:
        binary = options.stage / relative
        if not binary.is_file():
            fail(f"missing in the stage: {relative}")
        identity = read_binary(binary)
        build_dir = options.reza_build_dir if product == "Reza" else options.build_dir
        pdb_path, pdb = matching_pdb(binary, identity, build_dir)
        probe = pdb.source_line(source, identity["sections"]) if source else None
        if source and not probe:
            fail(f"{pdb_path} has no file and line for {source}: was it compiled with /Z7?")
        folder = f"symbols/{tag}/windows/{product}/{kind}"
        entries.append({
            "product": product,
            "kind": kind,
            "arch": "x86_64",
            "commit": options.reza_commit if product == "Reza" else options.commit,
            "binary": f"{folder}/{binary.name}",
            "binary_sha256": sha256(binary),
            "pdb": f"{folder}/{pdb_path.name}",
            "pdb_sha256": sha256(pdb_path),
            "guid": str(identity["guid"]).upper(),
            "age": identity["age"],
            "symbol_id": f"{identity['guid'].hex.upper()}{identity['age']:X}",
            "source_line": probe,
        })
        files += [(binary, entries[-1]["binary"]), (pdb_path, entries[-1]["pdb"])]
        where = f", 0x{int(probe['rva'], 16):x} = {basename(probe['file'])}:{probe['line']}" if probe else ""
        print(f"{binary.name}: {entries[-1]['guid']} age {identity['age']} matches {pdb_path}{where}")

    manifest = json.dumps({"tag": tag, "os": "windows", "run_id": options.run_id, "binaries": entries}, indent=2) + "\n"
    options.out_dir.mkdir(parents=True, exist_ok=True)
    archive = options.out_dir / f"{options.name}.pdb.zip"
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as zipped:
        for path, arcname in files:
            zipped.write(path, arcname)
        zipped.writestr("manifest.json", manifest)
    (options.out_dir / f"{options.name}.symbols.json").write_text(manifest, encoding="utf-8", newline="\n")
    Path(f"{archive}.sha256").write_text(f"{sha256(archive)}  {archive.name}\n", encoding="utf-8", newline="\n")
    print(f"Debug symbols: {archive}")


if __name__ == "__main__":
    main()
