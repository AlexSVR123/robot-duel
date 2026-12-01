"""Frostpeak Pass fix-up (headless): Nanite on the scanned rocks, complex-as-simple collision on everything solid."""
import unreal
eal = unreal.EditorAssetLibrary
ROCKS = ('rock', 'stone', 'mountainside', 'boulder')
n = 0
for p in eal.list_assets('/Game/Winter/Meshes', recursive=True):
    a = eal.load_asset(p)
    if not isinstance(a, unreal.StaticMesh): continue
    name = a.get_name()
    try:
        if any(s in p for s in ROCKS):
            ns = a.get_editor_property('nanite_settings')
            ns.set_editor_property('enabled', True)
            a.set_editor_property('nanite_settings', ns)
        if 'needles' not in name and 'snow' not in name:
            bs = a.get_editor_property('body_setup')
            if bs: bs.set_editor_property('collision_trace_flag', unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        a.modify()
        eal.save_asset(p.split('.')[0], only_if_is_dirty=False)
        n += 1
    except Exception as e:
        unreal.log('WINTER_FIX: failed %s %s' % (name, e))
unreal.log('WINTER_FIX: done %d' % n)
