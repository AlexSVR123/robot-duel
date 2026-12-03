"""Integration checks for the compiled Windows launcher, using binary fixtures."""
import argparse
import importlib.util
import os
from pathlib import Path
import random
import shutil
import subprocess
import tempfile
import zipfile


def run(validation):
    launcher = Path(__file__).resolve().parents[1]
    spec = importlib.util.spec_from_file_location("release", launcher / "Source/prepare_release.py")
    release = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(release)
    with tempfile.TemporaryDirectory(prefix="RobotDuelLauncherTest-") as scratch:
        fixtures = Path(scratch)
        game = fixtures / "source-game"
        (game / "Content/Paks").mkdir(parents=True)
        data = bytearray(random.Random(93452).randbytes(4 * 1024 * 1024))
        (game / "Content/Paks/game.ucas").write_bytes(data)
        (game / "RobotDuel.exe").write_bytes(b"MZ fixture v1 - do not execute")
        tools = launcher / "ThirdParty/HDiffPatch/windows64"
        a = release.prepare(game, fixtures / "v1", "v1", "a" * 40, tools)
        with zipfile.ZipFile(fixtures / "v1" / a["full"]["name"]) as archive:
            assert archive.getinfo("Content/Paks/game.ucas").compress_type == zipfile.ZIP_STORED
            assert archive.getinfo("RobotDuel.exe").compress_type == zipfile.ZIP_DEFLATED
        data[100000:101024] = b"x" * 1024
        (game / "Content/Paks/game.ucas").write_bytes(data)
        (game / "RobotDuel.exe").write_bytes(b"MZ fixture v2 - do not execute")
        b = release.prepare(game, fixtures / "v2", "v2", "b" * 40, tools, fixtures / "v1")
        data[400000:402048] = b"y" * 2048
        (game / "Content/Paks/game.ucas").write_bytes(data)
        (game / "RobotDuel.exe").write_bytes(b"MZ fixture v3 - do not execute")
        c = release.prepare(game, fixtures / "v3", "v3", "c" * 40, tools, fixtures / "v2")
        assert b["patch"]["bytes"] + c["patch"]["bytes"] < c["full"]["bytes"]
        branch = "feature/menu-war-audio"
        (fixtures / "branch-name.txt").write_bytes(branch.encode("utf-8"))
        preview_tag = "preview-" + release.branch_id(branch)
        p1 = release.prepare(game, fixtures / "p1", preview_tag + "-1-aabbcc", "d" * 40, tools, branch=branch)
        data[2000:3000] = b"z" * 1000
        (game / "Content/Paks/game.ucas").write_bytes(data)
        p2 = release.prepare(game, fixtures / "p2", preview_tag + "-2-ddeeff", "e" * 40, tools, fixtures / "p1", branch=branch)
        assert p2["patch"] and p2["branch"] == branch
        try:
            release.prepare(game, fixtures / "crossed", "crossed", "f" * 40, tools, fixtures / "v3", branch=branch)
        except ValueError as error:
            assert "different branches" in str(error) and not (fixtures / "crossed").exists()
        else:
            raise AssertionError("Publisher accepted a cross-branch patch baseline")
        compiler = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
        binaries = fixtures / "bin"
        binaries.mkdir()
        for name in ("RobotDuelLauncher.exe", "hpatchz.exe"):
            shutil.copy2(launcher / "Windows" / name, binaries / name)
        test = binaries / "LauncherTests.exe"
        subprocess.run([str(compiler), "/nologo", "/target:exe", "/platform:x64", f"/out:{test}",
                        f"/reference:{binaries / 'RobotDuelLauncher.exe'}", "/reference:System.Core.dll",
                        "/reference:System.Net.Http.dll",
                        "/reference:System.IO.Compression.dll", "/reference:System.IO.Compression.FileSystem.dll",
                        str(launcher / "Source/LauncherTests.cs")], check=True)
        result = subprocess.run([str(test), str(fixtures)], text=True, capture_output=True)
        report = result.stdout + result.stderr
        if validation:
            validation.parent.mkdir(parents=True, exist_ok=True)
            validation.write_text(report, encoding="utf-8")
        print(report)
        return result.returncode


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--validation", type=Path)
    raise SystemExit(run(parser.parse_args().validation))
