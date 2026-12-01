"""Coral Cove fix-up pass (headless): re-imports the generated palm parts, enables Nanite on the imported rock,
prop and tree meshes and turns on complex collision for the solid ones. Run like import_tropical.py."""
import os
import unreal

PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
GEN = os.path.join(PROJ, 'Saved', 'TropicalGenerated')
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
ALWAYS = unreal.PropertyAccessChangeNotifyMode.ALWAYS
SOLID = ('rock', 'cliff', 'boulder', 'pier', 'crate', 'barrel', 'trunk', 'Trunk', 'bucket', 'root')
# masked foliage with world-position-offset wind stays on the classic path (the fronds); scanned plants go Nanite
NO_NANITE = ('SM_TC_PalmFrond',)


def log(*a): unreal.log('TROPICAL_FIX: ' + ' '.join(str(x) for x in a))


def import_file(f, dest, name):
    t = unreal.AssetImportTask()
    for k, v in (('filename', f), ('destination_path', dest), ('destination_name', name), ('automated', True), ('replace_existing', True), ('save', True)):
        t.set_editor_property(k, v)
    tools.import_asset_tasks([t])


if os.environ.get('TROPICAL_REIMPORT_PALM', '1') == '1':
    for f, n in (('palm_trunk.obj', 'SM_TC_PalmTrunk'), ('palm_frond.obj', 'SM_TC_PalmFrond')):
        import_file(os.path.join(GEN, f), '/Game/Tropical/Meshes/palm', n)

# foliage cards: Nanite must keep their area or leaves thin out to nothing at a distance
FOLIAGE = ('island_tree', 'fern', 'pachira', 'calathea', 'anthurium', 'Frond', 'root_cluster')
for p in eal.list_assets('/Game/Tropical/Meshes', recursive=True):
    a = eal.load_asset(p)
    if '/Materials/' in p: log('material asset', p, type(a).__name__, a.get_editor_property('used_with_instanced_static_meshes') if isinstance(a, unreal.Material) else '-')
    # the imported glTF materials are used on instanced plants and props
    if isinstance(a, unreal.Material):
        if not a.get_editor_property('used_with_instanced_static_meshes'):
            a.set_editor_property('used_with_instanced_static_meshes', True, ALWAYS)
            unreal.MaterialEditingLibrary.recompile_material(a)
            eal.save_asset(p.split('.')[0])
            log('usage flag', a.get_name())
for p in eal.list_assets('/Game/Tropical/Meshes', recursive=True):
    sm = eal.load_asset(p)
    if not isinstance(sm, unreal.StaticMesh): continue
    name = sm.get_name()
    changed = False
    if not any(k in name for k in NO_NANITE):
        ns = sm.get_editor_property('nanite_settings')
        want_area = any(k in p for k in FOLIAGE)
        # UE 5.8: 'shape_preservation' (PRESERVE_AREA); older engines: 'preserve_area'
        def has_area():
            try: return ns.get_editor_property('shape_preservation') == unreal.NaniteShapePreservation.PRESERVE_AREA
            except Exception:
                try: return ns.get_editor_property('preserve_area')
                except Exception: return True
        def set_area():
            try: ns.set_editor_property('shape_preservation', unreal.NaniteShapePreservation.PRESERVE_AREA)
            except Exception:
                try: ns.set_editor_property('preserve_area', True)
                except Exception as e: log('no preserve-area setting', e)
        if not ns.get_editor_property('enabled') or (want_area and not has_area()):
            ns.set_editor_property('enabled', True)
            if want_area: set_area()
            sm.set_editor_property('nanite_settings', ns, ALWAYS)
            changed = True
    if any(k in p for k in SOLID):
        bs = sm.get_editor_property('body_setup')
        if bs and bs.get_editor_property('collision_trace_flag') != unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE:
            bs.set_editor_property('collision_trace_flag', unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE, ALWAYS)
            changed = True
    if changed:
        eal.save_asset(p.split('.')[0])
    b = sm.get_bounding_box()
    log(name, 'nanite', sm.get_editor_property('nanite_settings').get_editor_property('enabled'), 'size', round(b.max.x - b.min.x), round(b.max.y - b.min.y), round(b.max.z - b.min.z))
log('done')
