"""Prepare immutable launcher releases; publish only after these checks pass."""
import argparse
import hashlib
import json
import re
import shutil
import subprocess
import tempfile
import zipfile
import time
from contextlib import contextmanager
from pathlib import Path

REPO = "AlexSVR123/robot-duel"
PREFIX = f"https://github.com/{REPO}/releases/download/"


def sha(path):
    with Path(path).open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def inventory(root):
    result = []
    for path in sorted(root.rglob("*")):
        if path.is_symlink():
            raise ValueError(f"Linked files are not supported: {path}")
        if path.is_file() and path.name != "build-manifest.json":
            result.append({"path": path.relative_to(root).as_posix(), "bytes": path.stat().st_size, "sha256": sha(path)})
    return result


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def asset(path, **extra):
    if path.stat().st_size >= 2 * 1024**3:
        raise ValueError(f"GitHub release asset must be under 2 GiB: {path}")
    return {"name": path.name, "bytes": path.stat().st_size, "sha256": sha(path), **extra}


@contextmanager
def stage(name):
    started = time.perf_counter()
    print(json.dumps({"stage": name, "state": "started"}), flush=True)
    try:
        yield
    finally:
        print(json.dumps({"stage": name, "seconds": round(time.perf_counter() - started, 3)}), flush=True)


def write_full_archive(tree, full):
    with zipfile.ZipFile(full, "x", zipfile.ZIP_DEFLATED, compresslevel=3) as archive:
        for path in sorted(tree.rglob("*")):
            if path.is_file():
                # IoStore data is already compressed. Re-deflating the real
                # 1.81 GB container saved under 1% while dominating ZIP time.
                method = zipfile.ZIP_STORED if path.suffix.lower() == ".ucas" else zipfile.ZIP_DEFLATED
                archive.write(path, path.relative_to(tree).as_posix(), compress_type=method)


def branch_id(branch):
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._/-]{0,199}", branch) or ".." in branch or any(
        not p or p.startswith(".") or p.endswith(".") or p.lower().endswith(".lock") for p in branch.split("/")
    ):
        raise ValueError("Invalid branch name")
    return "main" if branch == "main" else "branch-" + hashlib.sha256(branch.encode("utf-8")).hexdigest()[:16]


def prepare(game, output, version, commit, tools, previous=None, entry="RobotDuel.exe", branch="main"):
    branch_id(branch)
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,99}", version):
        raise ValueError("Invalid release version")
    if not re.fullmatch(r"[0-9a-fA-F]{40}", commit):
        raise ValueError("Use the exact 40-character source commit")
    if not (game / entry).is_file():
        raise ValueError(f"Game executable missing: {entry}")
    prior = None
    if previous:
        prior = json.loads((previous / "release-manifest.json").read_text(encoding="utf-8-sig"))
        if (prior.get("branch") or "main") != branch:
            raise ValueError("Cannot create patches between different branches")
        if prior["version"] == version:
            raise ValueError("A release cannot patch itself")
    output.mkdir(parents=True, exist_ok=False)
    tree = output / "game"
    with stage("copy_game"):
        shutil.copytree(game, tree, ignore=shutil.ignore_patterns("Saved", "*.pdb", "*.debug"))
    with stage("hash_game"):
        build = {"schema": 1, "version": version, "commit": commit, "branch": branch, "entryPoint": entry, "files": inventory(tree)}
    write_json(tree / "build-manifest.json", build)
    full = output / f"RobotDuel-{version}-Win64.zip"
    with stage("archive_game"):
        write_full_archive(tree, full)
    with stage("hash_archive"):
        release = {**build, "full": asset(full), "previousManifestUrl": None, "patch": None}
    if prior:
        with stage("verify_previous"):
            if inventory(previous / "game") != prior["files"]:
                raise ValueError("Previous release was modified; refusing to build a delta")
        patch = output / f"RobotDuel-{prior['version']}-to-{version}.hdiff"
        with stage("create_patch"):
            subprocess.run([str(tools / "hdiffz.exe"), "-WD", "-s-64", "-c-zstd-3", "-p-4", str(previous / "game"), str(tree), str(patch)], check=True)
        # Reconstruct the entire tree before advertising the patch to players.
        with stage("verify_patch"), tempfile.TemporaryDirectory(prefix="RobotDuelPatchVerify-") as scratch:
            rebuilt = Path(scratch) / "game"
            subprocess.run([str(tools / "hpatchz.exe"), "-C-all", str(previous / "game"), str(patch), str(rebuilt)], check=True)
            if inventory(rebuilt) != build["files"] or sha(rebuilt / "build-manifest.json") != sha(tree / "build-manifest.json"):
                raise ValueError("Patch reconstruction differs from packaged game")
        release["previousManifestUrl"] = PREFIX + prior["version"] + "/release-manifest.json"
        # If a delta is larger, the launcher should download the cheaper complete build.
        if patch.stat().st_size < full.stat().st_size:
            release["patch"] = asset(patch, baseVersion=prior["version"])
        else:
            patch.unlink()
    write_json(output / "release-manifest.json", release)
    print(json.dumps({"version": version, "fullBytes": release["full"]["bytes"], "patchBytes": release["patch"]["bytes"] if release["patch"] else None}))
    return release


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--version", required=True)
    parser.add_argument("--commit", required=True)
    parser.add_argument("--tools", type=Path, required=True)
    parser.add_argument("--previous", type=Path)
    parser.add_argument("--entry", default="RobotDuel.exe")
    parser.add_argument("--branch", default="main")
    args = parser.parse_args()
    prepare(args.game, args.output, args.version, args.commit, args.tools, args.previous, args.entry, args.branch)
