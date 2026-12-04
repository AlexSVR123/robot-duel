"""Lightweight tests of the actual authoring functions and saved-asset scope (no Unreal).

Records graph API calls rather than emulating rendering. Shader compilation and native
close/far/destruction views still belong to the ASUS authoring job.
Run: python Tools/Alesino/test_weathering.py
"""
import ast
import importlib.util
import math
from pathlib import Path
from types import SimpleNamespace
import unittest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
SPEC = importlib.util.spec_from_file_location('alesino_weathering', HERE / 'weathering.py')
WEAR = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(WEAR)


class Value:
    def __init__(self, kind, path=''):
        self.kind, self.path, self.props = kind, path, {}
        self.nodes, self.outputs, self.inputs = [], {}, {}

    def set_editor_property(self, key, value): self.props[key] = value
    def get_editor_property(self, key): return self.props[key]
    def get_name(self): return self.path.rsplit('/', 1)[-1]
    def get_path_name(self): return self.path + '.' + self.get_name()


class Enum:
    def __getattr__(self, name): return name


class Recorder:
    def __init__(self, weather_only):
        self.assets, self.saved = {}, set()
        self.api = SimpleNamespace(
            set_material_instance_parent=lambda mi, parent: mi.props.update(parent=parent),
            set_material_instance_scalar_parameter_value=lambda mi, k, v: mi.props.setdefault('scalars', {}).update({k: v}),
            set_material_instance_vector_parameter_value=lambda mi, k, v: mi.props.setdefault('vectors', {}).update({k: v}),
            set_material_instance_texture_parameter_value=lambda mi, k, v: mi.props.setdefault('textures', {}).update({k: v}),
            connect_material_expressions=lambda src, pin, dest, key: dest.inputs.update({key: (src, pin)}),
            connect_material_property=lambda src, pin, prop: self.owner(src).outputs.update({prop: src}))
        source = ast.parse((HERE / 'import_alesino.py').read_text(encoding='utf-8'))
        names = {'instance_axes', 'weather_context', 'weather_parameters', 'kit_master', 'uv_master', 'road_master',
                 'paint_master', 'inst', 'surf', 'paint', 'instances', 'wire', 'const1', 'const3'}
        code = ast.Module(body=[n for n in source.body if isinstance(n, ast.FunctionDef) and n.name in names], type_ignores=[])
        unreal = SimpleNamespace(LinearColor=lambda *x: x, MaterialInstanceConstant='instance', MaterialInstanceConstantFactoryNew=lambda: None)
        # These are the graph node / enum names the real authoring code requests.
        for name in ('MaterialVectorCoordTransformSource', 'MaterialVectorCoordTransform', 'MaterialPositionTransformSource',
                     'MaterialPositionTransform', 'CustomMaterialOutputType', 'MaterialSamplerType', 'BlendMode'):
            setattr(unreal, name, Enum())
        for n in ast.walk(code):
            if isinstance(n, ast.Attribute) and isinstance(n.value, ast.Name) and n.value.id == 'unreal' and n.attr.startswith('MaterialExpression'):
                setattr(unreal, n.attr, n.attr)
        sets = next(ast.literal_eval(n.value) for n in source.body if isinstance(n, ast.Assign) and any(isinstance(t, ast.Name) and t.id == 'SETS' for t in n.targets))
        roofs = next(ast.literal_eval(n.value) for n in source.body if isinstance(n, ast.Assign) and any(isinstance(t, ast.Name) and t.id == 'ROOFS' for t in n.targets))
        help_code = next(ast.literal_eval(n.value) for n in source.body if isinstance(n, ast.Assign) and any(isinstance(t, ast.Name) and t.id == 'HELP' for t in n.targets))
        texture = lambda tid, slot: self.asset('/Game/Alesino/Textures/' + tid + '/' + slot)
        self.ns = dict(unreal=unreal, mel=self.api, eal=SimpleNamespace(load_asset=self.asset, does_asset_exist=lambda p: p in self.assets, save_asset=self.saved.add),
                       tools=SimpleNamespace(create_asset=lambda name, folder, *_: self.asset(folder + '/' + name)),
                       MATS='/Game/Alesino/Materials', TEX={tid: {s: texture(tid, s) for s in ('color', 'normal', 'arm')} for tid in sets},
                       WEATHER=vars(WEAR), WEATHER_ONLY=weather_only, SAVED_ASSETS=set(), ROOFS=roofs, HELP=help_code,
                       WS='View.MaterialTextureBilinearWrapedSampler', F1='float1', F3='float3', MP=Enum(),
                       new_material=self.material, node=self.node, custom=self.custom, scalar=self.scalar, vector=self.vector,
                       texobj=self.texobj, mpc=lambda m, name, x, y: self.node(m, 'MPC:' + name, x, y),
                       finish=lambda m: self.saved.add(m.path), log=lambda *a: None)
        exec(compile(code, '<actual Alesino authoring functions>', 'exec'), self.ns)

    def asset(self, path):
        path = path.split('.')[0]
        return self.assets.setdefault(path, Value('asset', path))

    def material(self, name, *args):
        m = self.asset('/Game/Alesino/Materials/' + name)
        m.nodes, m.outputs = [], {}
        return m

    def node(self, material, kind, *args):
        n = Value(kind)
        n.material = material
        material.nodes.append(n)
        return n

    def owner(self, node): return node.material

    def custom(self, material, code, inputs, output_type, *args):
        n = self.node(material, 'custom')
        n.props.update(code=code, parameters=inputs, output_type=output_type)
        return n

    def scalar(self, material, name, default, *args):
        n = self.node(material, 'scalar')
        n.props.update(parameter_name=name, default_value=default)
        return n

    def vector(self, material, name, default, *args): return self.scalar(material, name, default)
    def texobj(self, material, name, default, *args): return self.scalar(material, name, default)

    def build(self):
        f = self.ns
        kit = self.asset('/Game/Alesino/Materials/M_AL_Kit')
        if not f['WEATHER_ONLY']: kit = f['kit_master']()
        f['kit_master']('M_AL_KitWeathered', weathered=True)
        uv = self.asset('/Game/Alesino/Materials/M_AL_UV')
        uvw = self.asset('/Game/Alesino/Materials/M_AL_UVWind')
        pnt = self.asset('/Game/Alesino/Materials/M_AL_Paint')
        if not f['WEATHER_ONLY']:
            uv = f['uv_master']()
            pnt = f['paint_master']()
        f['uv_master']('M_AL_UVWeathered', weathered=True)
        f['paint_master']('M_AL_PaintWeathered', weathered=True)
        road = f['road_master']()
        f['instances'](kit, uv, uvw, road, pnt, self.asset('/Game/Alesino/Materials/M_AL_Glass'))
        return self


class WeatheringTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.targeted = Recorder(True).build()
        cls.full = Recorder(False).build()

    def test_targeted_regeneration_writes_exactly_requested_packages(self):
        expected = set(WEAR.INSTANCE_PROFILES) | set(WEAR.ROAD_PROFILES) | {
            'M_AL_KitWeathered', 'M_AL_Road', 'M_AL_UVWeathered', 'M_AL_PaintWeathered'}
        self.assertEqual(self.targeted.saved, {'/Game/Alesino/Materials/' + name for name in expected})

    def test_actual_custom_nodes_have_all_inputs_and_no_duplicates(self):
        count = 0
        for asset in self.targeted.assets.values():
            for n in asset.nodes:
                if n.kind != 'custom': continue
                count += 1
                declared = n.props['parameters']
                self.assertEqual(len(set(declared)), len(declared), asset.path)
                self.assertEqual(set(n.inputs), set(declared), asset.path)
                self.assertNotIn('{ws}', n.props['code'])
        self.assertGreater(count, 20)

    def test_actual_instance_parameters_exist_on_their_generated_parent(self):
        for asset in self.targeted.assets.values():
            if 'parent' not in asset.props: continue
            names = {n.props.get('parameter_name') for n in asset.props['parent'].nodes}
            for kind in ('scalars', 'vectors', 'textures'):
                self.assertTrue(set(asset.props.get(kind, {})) <= names, (asset.path, kind, set(asset.props.get(kind, {})) - names))

    def test_house_context_uses_identical_cpd_and_instance_indices(self):
        for name in ('M_AL_KitWeathered', 'M_AL_UVWeathered', 'M_AL_PaintWeathered'):
            nodes = self.targeted.asset('/Game/Alesino/Materials/' + name).nodes
            cpd = {n.props['primitive_data_index'] for n in nodes if n.props.get('use_custom_primitive_data')}
            picd = {n.props['data_index'] for n in nodes if n.kind == 'MaterialExpressionPerInstanceCustomData'}
            self.assertEqual(cpd, {0, 1, 2, 3})
            self.assertEqual(picd, cpd)

    def test_unrelated_instances_keep_their_original_parents(self):
        for name, parent in (('BarkBrown', 'M_AL_UV'), ('BarkBrownW', 'M_AL_UVWind'), ('Gold', 'M_AL_UV'),
                             ('CarPaint0', 'M_AL_Paint'), ('Lamp', 'M_AL_Paint'), ('Glass', 'M_AL_Glass')):
            mi = self.full.asset('/Game/Alesino/Materials/MI_AL_' + name)
            self.assertEqual(mi.props['parent'].get_name(), parent)
            self.assertNotIn('Age', mi.props.get('scalars', {}))
        for name in ('ChurchBlue', 'TrimWhite', 'TowerTank'):
            mi = self.full.asset('/Game/Alesino/Materials/MI_AL_' + name)
            self.assertIn('Weathered', mi.props['parent'].get_name())

    def test_material_family_controls_are_bounded_and_selective(self):
        for profile in WEAR.PROFILES.values():
            self.assertEqual(set(profile), set(WEAR.PARAMETERS))
            self.assertTrue(all(0. <= v <= 1. for v in profile.values()))
        self.assertEqual(WEAR.PROFILES['roof_fibre']['Rust'], 0.)
        self.assertGreater(WEAR.PROFILES['roof_fibre']['Moss'], WEAR.PROFILES['roof_steel']['Moss'])
        self.assertEqual(WEAR.PROFILES['siding']['Rust'], 0.)
        self.assertGreater(WEAR.PROFILES['roof_steel']['Rust'], .3)

    def test_curved_tower_uses_metric_mesh_uvs_and_keeps_splash(self):
        for name, metres in WEAR.METRIC_UV_INSTANCES.items():
            mi = self.targeted.asset('/Game/Alesino/Materials/' + name)
            self.assertEqual(mi.props['parent'].get_name(), 'M_AL_UVWeathered')
            self.assertEqual(mi.props['vectors']['TileUV'], (1. / metres, 1. / metres, 0, 0))
            self.assertNotIn('Tile', mi.props['scalars'])
            self.assertGreater(mi.props['scalars']['Splash'], .5)
            self.assertGreater(mi.props['scalars']['Stain'], .4)
        parent = self.targeted.asset('/Game/Alesino/Materials/M_AL_UVWeathered')
        roughness = parent.outputs['MP_ROUGHNESS'].props['code']
        self.assertIn('float3 s=C.rgb;', roughness)

    def test_wear_does_not_add_texture_samples_or_displace_buildings(self):
        for text in (WEAR.SURFACE_MASK, WEAR.SURFACE_COLOR, WEAR.SURFACE_ROUGHNESS, WEAR.ROAD_MASK):
            self.assertNotIn('Texture2D', text)
            self.assertNotIn('CK', text)
        for name in ('M_AL_KitWeathered', 'M_AL_UVWeathered', 'M_AL_PaintWeathered', 'M_AL_Road'):
            self.assertNotIn('MP_WORLD_POSITION_OFFSET', self.targeted.asset('/Game/Alesino/Materials/' + name).outputs)

    def test_manifest_is_deterministic_and_hashes_actual_recipe_sources(self):
        manifest = WEAR.manifest(ROOT, self.targeted.saved)
        self.assertEqual(manifest, WEAR.manifest(ROOT, reversed(sorted(self.targeted.saved))))
        self.assertEqual(manifest['assets'], sorted(self.targeted.saved))
        self.assertTrue(all(len(v) == 64 for v in manifest['sources_sha256'].values()))

    def test_roof_and_cap_corrosion_have_broken_two_dimensional_coverage(self):
        op = WEAR.NumericMath()
        for roof, slope in ((0., 0.), (1., .58)):
            rows = []
            for j in range(64):
                row = []
                for i in range(64):
                    x, y, seed = i * .16, j * .16, .41
                    z = 21.25 + x * slope
                    macro = op.fbm(x * .16 + z * .07 + seed * 27.3, y * .16 + z * .07 + seed * 27.3)
                    cross, down = (y, x) if roof else (x + y, z)
                    rivulet = op.smooth(.54, .79, op.noise(cross * 3.7 + seed * 11.1, down * .13))
                    fields = WEAR.sample_fields(x, y, z, seed, macro, rivulet, 1. / math.sqrt(1. + slope * slope),
                                               .85, .32, .09, .50, roof, .5, .5, 0., .35)
                    self.assertTrue(all(0. <= v <= 1. for v in fields.values()))
                    row.append(fields['rust'])
                rows.append(row)
            coverage = sum(v > .05 for row in rows for v in row) / 4096.
            self.assertGreater(coverage, .015)  # visible sparse damage, not zeroed rust
            self.assertLess(coverage, .45)      # preserves the painted roof/tank family
            # Old cap rust was constant along x-y: one diagonal's variation was zero.
            energies = [sum(abs(rows[j][i] - rows[j + dy][i + dx]) for j in range(1, 63) for i in range(1, 63))
                        for dx, dy in ((1, 0), (0, 1), (1, 1), (1, -1))]
            self.assertGreater(min(energies), 1.)
            self.assertLess(max(energies) / min(energies), 3.)

    def test_upward_caps_cannot_inherit_wall_runoff_bands(self):
        for x, y in ((.2, .7), (2.1, 1.3), (4.5, 3.2)):
            a = WEAR.sample_fields(x, y, 21., .41, .55, 0., .9, .85, .3, .05, .6, 0., .5, .5, 0., .62)
            b = WEAR.sample_fields(x, y, 21., .41, .55, 1., .9, .85, .3, .05, .6, 0., .5, .5, 0., .62)
            self.assertEqual(a['rust'], b['rust'])
            self.assertEqual(a['trail'], 0.)

    def test_porous_worn_roofs_stay_matte_without_flattening_clean_steel(self):
        for family in ('roof_tile', 'roof_fibre', 'roof_felt'):
            p = WEAR.PROFILES[family]
            for dry in (.3, .55, .8, .95):
                for wet in (0., .45, .8):
                    r = WEAR.post_wet_roughness(dry, wet, p['Age'] * .85, p['Roof'], 0., .15, .12, 0.)
                    self.assertGreaterEqual(r, .76, family)
                    self.assertLessEqual(r, 1.)
        clean = WEAR.post_wet_roughness(.65, .45, .85, 1., .35, 0., 0., 0.)
        self.assertAlmostEqual(clean, .65 + (.65 * .42 + .04 - .65) * .45)
        self.assertGreater(WEAR.post_wet_roughness(.65, .45, .85, 1., .35, .15, 0., .35), clean)

    def test_light_roof_patina_is_visible_and_regional(self):
        op = WEAR.NumericMath()
        for seed in (.1, .41, .8):
            changed = 0
            for j in range(48):
                for i in range(48):
                    x, y, z = i * .22, j * .22, 5. + i * .22 * .58
                    macro = op.fbm(x * .16 + z * .07 + seed * 27.3, y * .16 + z * .07 + seed * 27.3)
                    f = WEAR.sample_fields(x, y, z, seed, macro, .5, .86, .8, .30, .52, 0., 1., .5, .25, 0., 0.)
                    changed += f['moss'] > .08 or f['roofPatina'] > .3
                    self.assertEqual(f['rust'], 0.)
            self.assertGreater(changed / 2304., .15)
            self.assertLess(changed / 2304., .85)


if __name__ == '__main__': unittest.main(verbosity=2)
