"""Draws the sculpted grenades and mortar bombs without the engine: python -I Tools/Shells/preview.py [model names...]

Builds Tools/Shells/preview.cpp with the C++ compiler on PATH (cl, clang++ or g++) and writes Saved/Shells/shells.ppm
(and shells.png when Pillow is installed). Models: grenade cluster firebomb carpet mortar heavyMortar thunder
earthshaker barrage bomblet."""
import os, shutil, subprocess, sys

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
out = os.path.join(root, "Saved", "Shells")
os.makedirs(out, exist_ok=True)
src = os.path.join(root, "Tools", "Shells", "preview.cpp")
exe = os.path.join(out, "preview.exe" if os.name == "nt" else "preview")
if shutil.which("cl"):
    subprocess.check_call(["cl", "/nologo", "/O2", "/EHsc", "/std:c++17", "/Fo" + out + os.sep, "/Fe" + exe, src])
else:
    subprocess.check_call([shutil.which("clang++") or "g++", "-O2", "-std=c++17", "-o", exe, src])
ppm = os.path.join(out, "shells.ppm")
subprocess.check_call([exe, ppm] + sys.argv[1:])
try:
    from PIL import Image
    Image.open(ppm).save(os.path.join(out, "shells.png"))
except ImportError:
    pass
