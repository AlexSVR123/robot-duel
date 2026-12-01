"""Frostpeak Pass asset download (plain Python 3, no Unreal needed).

Fetches the CC0 Poly Haven texture sets and models used by the winter map into Saved/WinterDownloads,
verifies each file against the MD5 published by the Poly Haven API and writes manifest.csv.
Nothing downloaded is executed: the importer (import_winter.py) only reads images and glTF files.

  python -I Tools/Winter/download_winter.py
"""
import csv, hashlib, json, os, sys, time, urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'Saved', 'WinterDownloads')
API = 'https://api.polyhaven.com/files/'
UA = {'User-Agent': 'RobotDuel-asset-fetch/1.0'}

# texture sets: snow and ice ground, cliff rock and scree, bark, station surfaces
TEXTURES = ['snow_02', 'snow_04', 'snow_field_aerial', 'asphalt_snow', 'rock_face_03', 'cliff_side', 'rock_wall_08',
            'rocky_terrain_02', 'pine_bark', 'corrugated_iron_02', 'worn_corrugated_iron', 'rusty_metal_sheet',
            'green_metal_rust', 'blue_metal_plate', 'factory_wall', 'concrete_wall_008', 'weathered_planks',
            'rusty_metal_grid', 'metal_plate']
# scanned models: cliff faces and boulders, forest floor wood, station props
MODELS = ['rock_face_01', 'rock_face_02', 'rock_07', 'rock_09', 'stone_01', 'mountainside', 'boulder_01',
          'dead_tree_trunk', 'tree_stump_01', 'tree_stump_02', 'fir_sapling', 'pine_sapling_small',
          'modular_pipes', 'modular_electricity_poles', 'modular_fire_escape', 'rollershutter_door', 'Barrel_01',
          'propane_tank', 'industrial_storage_cart', 'concrete_road_barrier_02', 'security_light', 'utility_box_02',
          'old_tyre', 'modular_chainlink_fence']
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
