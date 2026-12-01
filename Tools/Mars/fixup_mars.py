"""MARS 2230 fix-up pass (headless, like import_mars.py): turns Nanite on for the scanned rocks and props
(the import's editor-subsystem call is unavailable in a commandlet) and logs triangle counts."""
import unreal
eal = unreal.EditorAssetLibrary


def log(*a): unreal.log('MARS_FIX: ' + ' '.join(str(x) for x in a))


for p in eal.list_assets('/Game/Mars/Meshes', recursive=True):
    a = eal.load_asset(p)
    if not isinstance(a, unreal.StaticMesh): continue
    try:
        ns = a.get_editor_property('nanite_settings')
        ns.set_editor_property('enabled', True)
        try: ns.set_editor_property('preserve_area', True)
        except Exception: pass
        a.set_editor_property('nanite_settings', ns)
        try:
            bs = a.get_editor_property('body_setup')
            if bs and any(s in p for s in ('cliff', 'boulder', 'rock', 'barrier', 'utility', 'barrel', 'pipes')):
                bs.set_editor_property('collision_trace_flag', unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        except Exception as e: log('collision', a.get_name(), e)
        a.modify(); a.post_edit_change()
        eal.save_asset(p.split('.')[0])
        log('nanite', a.get_name(), a.get_num_triangles(0) if hasattr(a, 'get_num_triangles') else '')
    except Exception as e:
        log('failed', a.get_name(), e)
log('done')
