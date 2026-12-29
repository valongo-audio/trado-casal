#!/usr/bin/env python3
"""Hands the binaries of a Windows or Linux build to the packaging job, of the same run or of a later one (E88.2).

  check-run   fails unless a run can lend its binaries: same repository, workflow and commit, and its build job passed
  collect     copies what packaging needs into binaries.tar, with binaries.json (origin and SHA-256 of each file)
  origin      checks binaries.json and tells the job which Reza those binaries were built from
  restore     puts the files back where the build left them, checking each SHA-256
  build-info  writes the build-info.json that travels inside the package

Paths are relative to --root, the checkout of this repository, with Reza in reza-ci.
"""
import argparse
import hashlib
import importlib.util
import io
import json
import os
import re
import subprocess
import sys
import tarfile
from pathlib import Path, PurePosixPath

# What packaging takes from the build trees: VST3 bundles, the two helpers and Reza's factory kits tool.
LAYOUT = {
    "windows": {
        "build": "build-win",
        "suite": ["Trado_artefacts/Release/VST3/Trado.vst3", "casal/Casal_artefacts/Release/VST3/Casal.vst3",
                  "pazo-link.exe", "pazo-midi.exe"],
        "reza_build": "reza-ci/build-win",
        "reza": ["Reza_artefacts/Release/VST3/Reza.vst3", "reza_factory_kits_install.exe"],
    },
    "linux": {
        "build": "build",
        "suite": ["Trado_artefacts/Release/VST3/Trado.vst3", "casal/Casal_artefacts/Release/VST3/Casal.vst3",
                  "pazo-link", "pazo-midi"],
        "reza_build": "reza-ci/build",
        "reza": ["Reza_artefacts/Release/VST3/Reza.vst3", "reza_factory_kits_install"],
    },
}
LEFTOVERS = {".ilk", ".lib", ".exp"}  # linker files that no package takes


def fail(message):
    sys.exit(f"ci_binaries: {message}")


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def archive_pdbs():
    # Loaded by path: python -I leaves the folder of this script out of sys.path.
    path = Path(__file__).with_name("win-installer") / "archive_pdbs.py"
    spec = importlib.util.spec_from_file_location("archive_pdbs", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def check_reza(repo, commit):
    if repo == "none":
        return
    if not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", repo) or not re.fullmatch(r"[0-9a-f]{40}", commit):
        fail(f"unexpected Reza origin: {repo} at {commit!r}")


# --- check-run ---------------------------------------------------------------

SUITE_WORKFLOW = ".github/workflows/suite-pre-release.yml"


def run_problem(run, jobs, repo, workflow, commit):
    """Why this run of the GitHub API cannot lend its binaries; empty when it can."""
    if (run.get("head_repository") or {}).get("full_name") != repo:
        return f"it ran code from another repository than {repo}"
    path = run.get("path", "").split("@")[0]
    build_job = "build"
    if path == SUITE_WORKFLOW:  # it calls the platform workflow, whose jobs it names "windows / build"
        build_job = f"{workflow.rsplit('/', 1)[-1].split('-')[0]} / build"
    elif path != workflow:
        return f"it is a run of {run.get('path')}, not of {workflow}"
    if run.get("event") != "workflow_dispatch":
        return f"it was started by {run.get('event')}, not by hand"
    if run.get("head_sha") != commit:
        return (f"it built {run.get('head_sha')} and this run is of {commit}: "
                "start this run from a branch or tag of that commit")
    if not any(job.get("name") == build_job and job.get("conclusion") == "success" for job in jobs):
        return "its build job did not pass (a run that only repackaged has no binaries: give the run that compiled)"
    return ""


def github_api(path):
    result = subprocess.run(["gh", "api", path], capture_output=True, text=True, encoding="utf-8")
    if result.returncode != 0:
        fail(f"gh api {path}: {result.stderr.strip()}")
    return json.loads(result.stdout)


def check_run(options):
    if not re.fullmatch(r"[0-9]+", options.run_id):
        fail(f"binaries_run_id must be a run number: {options.run_id!r}")
    base = f"repos/{options.repo}/actions/runs/{options.run_id}"
    run = github_api(base)
    jobs = github_api(f"{base}/jobs?filter=all&per_page=100")["jobs"]
    problem = run_problem(run, jobs, options.repo, options.workflow, options.commit)
    if problem:
        fail(f"run {options.run_id} cannot lend its binaries: {problem}")
    print(f"Run {options.run_id} built {options.commit} with {options.workflow}: its binaries can be reused.")


# --- collect -----------------------------------------------------------------

def shipped_files(root, layout, with_reza):
    groups = [(layout["build"], layout["suite"])]
    if with_reza:
        groups.append((layout["reza_build"], layout["reza"]))
    files = set()
    for build, items in groups:
        for item in items:
            path = root / build / item
            if path.is_dir():
                files.update(p for p in path.rglob("*") if p.is_file() and p.suffix.lower() not in LEFTOVERS)
            elif path.is_file():
                files.add(path)
            else:
                fail(f"missing build output: {build}/{item}")
    return files


def windows_symbols(root, layout, with_reza):
    """The .pdb of every binary that the setup packs, wherever the linker left it."""
    pdbs = archive_pdbs()
    groups = [(layout["build"], layout["suite"])]
    if with_reza:
        groups.append((layout["reza_build"], layout["reza"][:1]))  # the kits tool is not shipped
    found = set()
    for build, items in groups:
        for item in items:
            path = root / build / item
            if path.suffix == ".vst3":
                path = path / "Contents" / "x86_64-win" / path.name
            if not path.is_file():
                fail(f"missing build output: {path}")
            found.add(pdbs.matching_pdb(path, pdbs.read_binary(path), root / build)[0])
    return found


def collect(options):
    layout = LAYOUT[options.platform]
    with_reza = options.reza_repo != "none"
    check_reza(options.reza_repo, options.reza_commit)
    files = shipped_files(options.root, layout, with_reza)
    if options.platform == "windows":
        files |= windows_symbols(options.root, layout, with_reza)

    options.out_dir.mkdir(parents=True, exist_ok=True)
    entries = []
    with tarfile.open(options.out_dir / "binaries.tar", "w") as tar:
        for path in sorted(files):
            data = path.read_bytes()
            name = path.relative_to(options.root).as_posix()
            mode = 0o755 if path.stat().st_mode & 0o111 else 0o644
            member = tarfile.TarInfo(name)
            member.size, member.mode = len(data), mode
            tar.addfile(member, io.BytesIO(data))
            entries.append({"path": name, "sha256": sha256(data), "mode": mode})
    manifest = {
        "schema": 1,
        "platform": options.platform,
        "commit": options.commit,
        "run_id": options.run_id,
        "run_attempt": options.run_attempt,
        "image": f"{os.environ.get('ImageOS', '')} {os.environ.get('ImageVersion', '')}".strip(),
        "reza_repo": options.reza_repo,
        "reza_commit": options.reza_commit if with_reza else "",
        "files": entries,
    }
    (options.out_dir / "binaries.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"Collected {len(entries)} files of {options.commit} into {options.out_dir}.")


# --- origin and restore ------------------------------------------------------

def read_manifest(options):
    manifest = json.loads((options.in_dir / "binaries.json").read_text(encoding="utf-8"))
    for key, expected in (("schema", 1), ("platform", options.platform), ("commit", options.commit),
                          ("run_id", options.run_id)):
        if manifest.get(key) != expected:
            fail(f"binaries.json has {key} {manifest.get(key)!r}, expected {expected!r}")
    check_reza(manifest["reza_repo"], manifest["reza_commit"])
    return manifest


def append(variable, lines):
    target = os.environ.get(variable)
    if target:
        with open(target, "a", encoding="utf-8", newline="\n") as handle:
            handle.writelines(f"{line}\n" for line in lines)


def origin(options):
    manifest = read_manifest(options)
    repo, commit = manifest["reza_repo"], manifest["reza_commit"]
    append("GITHUB_OUTPUT", [f"reza_repo={repo}", f"reza_commit={commit}"])
    append("GITHUB_ENV", [f"REZA_REPO={repo}"])
    print(f"Binaries of run {manifest['run_id']}, commit {manifest['commit']}, Reza {repo} {commit}".rstrip())


def restore(options):
    manifest = read_manifest(options)
    layout = LAYOUT[options.platform]
    listed = {entry["path"]: entry for entry in manifest["files"]}
    allowed = (layout["build"] + "/", layout["reza_build"] + "/")
    with tarfile.open(options.in_dir / "binaries.tar") as tar:
        members = tar.getmembers()
        if sorted(m.name for m in members) != sorted(listed):
            fail("binaries.tar and binaries.json do not list the same files")
        for member in members:
            name = member.name
            if not member.isfile() or not name.startswith(allowed) or ".." in PurePosixPath(name).parts \
                    or "\\" in name:
                fail(f"unexpected entry in binaries.tar: {name}")
            data = tar.extractfile(member).read()
            if sha256(data) != listed[name]["sha256"]:
                fail(f"SHA-256 mismatch: {name}")
            path = options.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
            path.chmod(listed[name]["mode"])
    print(f"Restored {len(members)} files of run {manifest['run_id']}.")


# --- build-info --------------------------------------------------------------

def build_info(options):
    manifest = json.loads(options.manifest.read_text(encoding="utf-8"))
    info = {
        "package": options.package,
        "commit": manifest["commit"],
        "reza_commit": manifest["reza_commit"],
        "binaries_run_id": manifest["run_id"],
        "binaries_run_attempt": manifest["run_attempt"],
        "binaries_image": manifest["image"],
        "packaging_run_id": os.environ.get("GITHUB_RUN_ID", ""),
        "pazo_wheel": {"name": options.wheel.name, "sha256": sha256(options.wheel.read_bytes())},
    }
    options.out.write_text(json.dumps(info, indent=2) + "\n", encoding="utf-8", newline="\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    commands = parser.add_subparsers(dest="command", required=True)

    command = commands.add_parser("check-run")
    for name in ("--run-id", "--repo", "--workflow", "--commit"):
        command.add_argument(name, required=True)
    command.set_defaults(action=check_run)

    for verb, action in (("collect", collect), ("origin", origin), ("restore", restore)):
        command = commands.add_parser(verb)
        command.add_argument("--platform", choices=sorted(LAYOUT), required=True)
        command.add_argument("--root", type=Path, default=Path("."))
        command.add_argument("--commit", required=True)
        command.add_argument("--run-id", required=True)
        command.set_defaults(action=action)
        if verb == "collect":
            command.add_argument("--out-dir", type=Path, required=True)
            command.add_argument("--run-attempt", default="1")
            command.add_argument("--reza-repo", required=True, help="'none' without Reza")
            command.add_argument("--reza-commit", default="")
        else:
            command.add_argument("--in-dir", type=Path, required=True)

    command = commands.add_parser("build-info")
    command.add_argument("--manifest", type=Path, required=True)
    command.add_argument("--wheel", type=Path, required=True)
    command.add_argument("--package", required=True)
    command.add_argument("--out", type=Path, required=True)
    command.set_defaults(action=build_info)

    options = parser.parse_args()
    options.action(options)


if __name__ == "__main__":
    main()
