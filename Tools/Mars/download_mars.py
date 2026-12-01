"""MARS 2230 asset download (plain Python 3, no Unreal needed).

Fetches the CC0 Poly Haven texture sets and models used by the Mars map into Saved/MarsDownloads,
verifies each file against the MD5 published by the Poly Haven API and writes manifest.csv.
Nothing downloaded is executed: the importer (import_mars.py) only reads images and glTF files.

  python -I Tools/Mars/download_mars.py
"""
import csv, hashlib, json, os, sys, time, urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'Saved', 'MarsDownloads')
API = 'https://api.polyhaven.com/files/'
UA = {'User-Agent': 'RobotDuel-asset-fetch/1.0'}

# texture sets: terrain layers, rock strata, structure surfaces
TEXTURES = ['cracked_red_ground', 'red_sand', 'red_laterite_soil_stones', 'tiger_rock', 'rock_wall_10',
            'damaged_concrete_floor', 'rusty_painted_metal', 'painted_metal_shutter', 'metal_plate_02',
            'rusty_corrugated_iron', 'concrete_panels', 'metal_grate_rusty', 'sandstone_cracks']
# scanned models: layered cliffs and boulders, regolith rocks, a few industrial pieces
MODELS = ['namaqualand_cliff_01', 'namaqualand_cliff_02', 'namaqualand_boulder_02', 'namaqualand_boulder_04',
          'namaqualand_boulder_05', 'namaqualand_rocks_01', 'namaqualand_stones_01', 'moon_rock_01', 'moon_rock_03',
          'moon_rock_05', 'modular_industrial_pipes_01', 'concrete_road_barrier', 'utility_box_01', 'flood_lights',
          'barrel_03', 'modular_airduct_circular_01']
RES = '2k'


def get(url, tries=4):
    for i in range(tries):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=120) as r:
                return r.read()
        except Exception as e:
            if i == tries - 1: raise
            time.sleep(2 * (i + 1))


def fetch(url, md5, path, rows, aid):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if os.path.exists(path) and md5 and hashlib.md5(open(path, 'rb').read()).hexdigest() == md5:
        rows.append((aid, url, os.path.relpath(path, OUT), md5, 'cached')); return
    data = get(url)
    got = hashlib.md5(data).hexdigest()
    if md5 and got != md5: raise RuntimeError('md5 mismatch ' + url)
    open(path, 'wb').write(data)
    rows.append((aid, url, os.path.relpath(path, OUT), got, 'ok'))


def texture(aid, rows):
    files = json.loads(get(API + aid))
    d = os.path.join(OUT, 'textures', aid)
    for key, slot in (('Diffuse', 'diff'), ('nor_dx', 'nor_dx'), ('arm', 'arm')):
        e = files.get(key, {}).get(RES, {}).get('jpg')
        if not e:
            print('  no', key, 'for', aid); continue
        fetch(e['url'], e.get('md5'), os.path.join(d, '%s_%s_%s.jpg' % (aid, slot, RES)), rows, aid)


def model(aid, rows):
    files = json.loads(get(API + aid))
    e = files.get('gltf', {}).get(RES, {}).get('gltf')
    if not e: print('  no gltf for', aid); return
    d = os.path.join(OUT, 'models', aid)
    fetch(e['url'], e.get('md5'), os.path.join(d, os.path.basename(e['url'])), rows, aid)
    for rel, inc in (e.get('include') or {}).items():
        fetch(inc['url'], inc.get('md5'), os.path.join(d, rel.replace('/', os.sep)), rows, aid)


def main():
    rows = []
    for kind, ids, fn in (('texture', TEXTURES, texture), ('model', MODELS, model)):
        for aid in ids:
            print(kind, aid); sys.stdout.flush()
            try: fn(aid, rows)
            except Exception as ex: print('  FAILED', aid, ex)
    with open(os.path.join(OUT, 'manifest.csv'), 'w', newline='') as f:
        w = csv.writer(f); w.writerow(('asset', 'url', 'file', 'md5', 'status')); w.writerows(rows)
    print('files', len(rows))


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    main()
