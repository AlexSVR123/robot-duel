"""Alesino (Village) asset download (plain Python 3, no Unreal needed).

Fetches the CC0 Poly Haven texture sets used by the autumn village into Saved/AlesinoDownloads, verifies each file
against the MD5 published by the Poly Haven API and writes manifest.csv. Nothing downloaded is executed: the
importer (import_alesino.py) only reads the images.

  python -I Tools/Alesino/download_alesino.py
"""
import csv, hashlib, json, os, sys, time, urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'Saved', 'AlesinoDownloads')
API = 'https://api.polyhaven.com/files/'
UA = {'User-Agent': 'RobotDuel-asset-fetch/1.0'}

# texture sets and the resolution each is used at (surfaces seen close up at 2k, the rest at 1k)
TEXTURES = {
    # walls
    'red_brick_03': '2k', 'red_bricks_04': '1k', 'yellow_brick': '2k', 'white_rough_plaster': '1k', 'grey_plaster': '1k',
    'white_planks_clean': '1k', 'weathered_plank_siding': '2k', 'blue_painted_planks': '1k', 'green_rough_planks': '1k',
    'beam_wall_01': '2k', 'weathered_brown_planks': '1k',
    # roofs
    'box_profile_metal_sheet': '2k', 'asbestos_sheet_02': '1k', 'grey_roof_01': '1k', 'bitumen': '1k', 'corrugated_iron_02': '1k',
    # ground
    'asphalt_04': '2k', 'gravel_road': '2k', 'muddy_tracks': '2k', 'brown_mud_03': '1k', 'farm_soil': '1k', 'withered_grass': '2k',
    'sparse_grass': '2k', 'forest_leaves_03': '2k', 'dry_decay_leaves': '1k', 'brown_mud_leaves_01': '2k', 'concrete_pavement_02': '1k',
    'leafy_grass': '2k', 'forrest_ground_01': '2k',
    # bark, straw
    'bark_brown_02': '1k', 'bark_willow_02': '1k', 'thatch_roof_angled': '1k',
}


def get(url, tries=4):
    for i in range(tries):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=120) as r:
                return r.read()
        except Exception:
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


def texture(aid, res, rows):
    files = json.loads(get(API + aid))
    d = os.path.join(OUT, 'textures', aid)
    for key, slot in (('Diffuse', 'diff'), ('nor_dx', 'nor_dx'), ('arm', 'arm')):
        e = files.get(key, {}).get(res, {}).get('jpg')
        if not e:
            print('  no', key, 'for', aid); continue
        fetch(e['url'], e.get('md5'), os.path.join(d, '%s_%s.jpg' % (aid, slot)), rows, aid)


def main():
    rows = []
    for aid, res in TEXTURES.items():
        print('texture', aid, res); sys.stdout.flush()
        try: texture(aid, res, rows)
        except Exception as ex: print('  FAILED', aid, ex)
    with open(os.path.join(OUT, 'manifest.csv'), 'w', newline='') as f:
        w = csv.writer(f); w.writerow(('asset', 'url', 'file', 'md5', 'status')); w.writerows(rows)
    print('files', len(rows), 'bytes', sum(os.path.getsize(os.path.join(OUT, r[2])) for r in rows))


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    main()
