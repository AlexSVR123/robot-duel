"""Draws the sculpted guns without the engine: python -I Tools/Guns/preview.py [weapon ids...]

Builds Tools/Guns/preview.cpp with the C++ compiler on PATH (cl, clang++ or g++), feeds it every weapon in
Content/Data/RobotDuelData.json and writes Saved/Guns/guns.ppm (and guns.png when Pillow is installed)."""
import json, os, shutil, subprocess, sys

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
out = os.path.join(root, "Saved", "Guns")
os.makedirs(out, exist_ok=True)
with open(os.path.join(root, "Content", "Data", "RobotDuelData.json"), encoding="utf-8") as f:
    weapons = json.load(f)["weapons"]
specs = os.path.join(out, "specs.txt")
with open(specs, "w", encoding="utf-8") as f:
    for wid, w in weapons.items():
        f.write("%s %s %s %s %s %s %d %d %d\n" % (wid, w.get("kind", "bullet"), w.get("fx") or "-", w.get("damage", 1), w.get("fireRate", 1),
                                                  w.get("range", 40), w.get("pellets", 1), w.get("salvo", 1), w.get("fuseTier", 0)))
src = os.path.join(root, "Tools", "Guns", "preview.cpp")
exe = os.path.join(out, "preview.exe" if os.name == "nt" else "preview")
if shutil.which("cl"):
    subprocess.check_call(["cl", "/nologo", "/O2", "/EHsc", "/std:c++17", "/Fo" + out + os.sep, "/Fe" + exe, src])
else:
    subprocess.check_call([shutil.which("clang++") or "g++", "-O2", "-std=c++17", "-o", exe, src])
ppm = os.path.join(out, "guns.ppm")
subprocess.check_call([exe, specs, ppm] + sys.argv[1:])
try:
    from PIL import Image
    Image.open(ppm).save(os.path.join(out, "guns.png"))
except ImportError:
    pass
