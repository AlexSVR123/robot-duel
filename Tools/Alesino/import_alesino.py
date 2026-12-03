"""Alesino (Village) texture import and materials (run headless):
  UnrealEditor-Cmd.exe RobotDuel.uproject -run=pythonscript -script="<this file>"
Reads the CC0 downloads in Saved/AlesinoDownloads (download_alesino.py) and the generated textures in
Saved/AlesinoGenerated/textures (make_foliage_tex.py), imports them into /Game/Alesino and builds the materials.
The wind, the gusts and the wetness reach every material through one parameter collection, MPC_Autumn, which
ARobotAutumnWind drives. ALESINO_STEPS=materials rebuilds only the materials from what an earlier run imported.
ALESINO_STEPS=weathering rebuilds only the existing building/road masters and weathered instances, without
reimporting textures, meshes, foliage, wind, glass or terrain. Saved/AlesinoImport/weathering.json records provenance.
The meshes are built afterwards by the game module: -ExecCmds="rd.AlesinoImport quit"."""
import json, os, traceback
import unreal

PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
_src = open(os.path.join(PROJ, 'Tools/Tropical/import_tropical.py'), encoding='utf-8').read()
exec(compile(_src[:_src.index('MATERIALS_ONLY =')], '<tropical-helpers>', 'exec'))

ROOT = '/Game/Alesino'
MATS = ROOT + '/Materials'
DL = os.path.join(PROJ, 'Saved', 'AlesinoDownloads')
GEN = os.path.join(PROJ, 'Saved', 'AlesinoGenerated', 'textures')
OUT = os.path.join(PROJ, 'Saved', 'AlesinoImport')
os.makedirs(OUT, exist_ok=True)
TEX = {}
LOG = []
WEATHER = {}
exec(compile(open(os.path.join(PROJ, 'Tools/Alesino/weathering.py'), encoding='utf-8').read(), '<alesino-weathering>', 'exec'), WEATHER)
WEATHER_ONLY = os.environ.get('ALESINO_STEPS', '') == 'weathering'
SAVED_ASSETS = set()
_finish_material = finish


def finish(m):
    _finish_material(m)
    SAVED_ASSETS.add(m.get_path_name().split('.')[0])


def log(*a):
    s = ' '.join(str(x) for x in a)
    LOG.append(s)
    unreal.log('ALESINO: ' + s)


SETS = ['red_brick_03', 'red_bricks_04', 'yellow_brick', 'white_rough_plaster', 'grey_plaster', 'white_planks_clean', 'weathered_plank_siding',
        'blue_painted_planks', 'green_rough_planks', 'beam_wall_01', 'weathered_brown_planks', 'box_profile_metal_sheet', 'asbestos_sheet_02',
        'grey_roof_01', 'bitumen', 'corrugated_iron_02', 'asphalt_04', 'gravel_road', 'muddy_tracks', 'brown_mud_03', 'farm_soil', 'withered_grass',
        'sparse_grass', 'forest_leaves_03', 'dry_decay_leaves', 'brown_mud_leaves_01', 'concrete_pavement_02', 'bark_brown_02', 'bark_willow_02',
        'thatch_roof_angled', 'leafy_grass', 'forrest_ground_01']
# generated: name -> kind (data = linear RGBA with alpha kept in the mips; color; normal; alpha = sRGB with alpha)
GENERATED = {'T_AL_LeafAtlas': 'data', 'T_AL_LeafAtlasN': 'normal', 'T_AL_LeafSingles': 'data', 'T_AL_LeafSinglesN': 'normal', 'T_AL_LeafLitter': 'data',
             'T_AL_LeafLitterN': 'normal', 'T_AL_GrassAtlas': 'data', 'T_AL_BirchBark': 'color', 'T_AL_BirchBarkN': 'normal', 'T_AL_GoldScale': 'color',
             'T_AL_GoldScaleN': 'normal', 'T_AL_Poly': 'mask', 'T_AL_PolyN': 'normal', 'T_AL_Mesh': 'alpha'}


def tex_data(path, kind):
    t = eal.load_asset(path)
    if not t: return None
    if kind == 'data':
        t.set_editor_property('srgb', False)
        t.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_BC7)
        try: t.set_editor_property('alpha_coverage_thresholds', unreal.Vector4(0.0, 0.0, 0.0, 0.38))
        except Exception as e: log('alpha coverage', e)
    elif kind == 'alpha':
        try: t.set_editor_property('alpha_coverage_thresholds', unreal.Vector4(0.0, 0.0, 0.0, 0.4))
        except Exception as e: log('alpha coverage', e)
    eal.save_asset(path)
    return t


def import_textures(only_new=False):
    """only_new (ALESINO_STEPS=add): import the sets that are not in the project yet and load the rest as they are"""
    for tid in SETS:
        d = os.path.join(DL, 'textures', tid)
        dest = ROOT + '/Textures/' + tid
        if only_new and eal.does_asset_exist(dest + '/T_' + tid + '_color'): continue
        out = {}
        for slot, fn in (('color', tid + '_diff.jpg'), ('normal', tid + '_nor_dx.jpg'), ('arm', tid + '_arm.jpg')):
            full = os.path.join(d, fn)
            if not os.path.exists(full): log('missing', full); continue
            name = 'T_' + tid + '_' + slot
            if import_files([full], dest, name):
                out[slot] = tex(dest + '/' + name, 'color' if slot == 'color' else 'normal' if slot == 'normal' else 'mask')
        TEX[tid] = out
        log('textures', tid, sorted(out.keys()))
    for name, kind in GENERATED.items():
        full = os.path.join(GEN, name + '.png')
        if not os.path.exists(full): log('missing', full); continue
        dest = ROOT + '/Textures/gen'
        if only_new and eal.does_asset_exist(dest + '/' + name): continue
        if import_files([full], dest, name):
            TEX[name] = tex(dest + '/' + name, kind) if kind in ('color', 'normal', 'mask') else tex_data(dest + '/' + name, kind)
    if only_new:
        fresh = dict(TEX)
        load_textures()
        for k, v in fresh.items():
            if isinstance(v, dict): TEX.setdefault(k, {}).update(v)
            else: TEX[k] = v
    log('generated', sorted(k for k in TEX if k.startswith('T_AL_')))


def load_textures():
    for p in eal.list_assets(ROOT + '/Textures', recursive=True):
        n = p.split('.')[-1]
        if n in GENERATED: TEX[n] = eal.load_asset(p); continue
        for slot in ('color', 'normal', 'arm'):
            if n.startswith('T_') and n.endswith('_' + slot):
                TEX.setdefault(n[2:-len(slot) - 1], {})[slot] = eal.load_asset(p)


# ------------------------------------------------------------------ the wind's parameter collection
MPC = None
MPC_SCALARS = (('WindX', 0.86), ('WindY', 0.5), ('WindBase', 0.3), ('Clock', 0.0), ('GustA0', 0.0), ('GustT0', -100.0), ('GustD0', 5.0),
               ('GustA1', 0.0), ('GustT1', -100.0), ('GustD1', 5.0), ('GustSpeed', 1200.0), ('Wet', 0.55))


def collection():
    global MPC
    path = MATS + '/MPC_Autumn'
    MPC = eal.load_asset(path) if eal.does_asset_exist(path) else \
        tools.create_asset('MPC_Autumn', MATS, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    have = [str(p.get_editor_property('parameter_name')) for p in MPC.get_editor_property('scalar_parameters')]
    ps = list(MPC.get_editor_property('scalar_parameters'))
    for n, v in MPC_SCALARS:
        if n in have: continue
        p = unreal.CollectionScalarParameter()
        p.set_editor_property('parameter_name', n)
        p.set_editor_property('default_value', v)
        ps.append(p)
    MPC.set_editor_property('scalar_parameters', ps)
    eal.save_asset(path)
    log('collection', [str(p.get_editor_property('parameter_name')) for p in MPC.get_editor_property('scalar_parameters')])


def mpc(m, name, x, y):
    n = node(m, unreal.MaterialExpressionCollectionParameter, x, y)
    n.set_editor_property('collection', MPC)
    n.set_editor_property('parameter_name', name)
    return n


def wire(m, c, pairs):
    for nm, nd, pin in pairs: mel.connect_material_expressions(nd, pin, c, nm)


def const3(m, v, x, y):
    n = node(m, unreal.MaterialExpressionConstant3Vector, x, y)
    n.set_editor_property('constant', unreal.LinearColor(v[0], v[1], v[2], 1.0))
    return n


def const1(m, v, x, y):
    n = node(m, unreal.MaterialExpressionConstant, x, y)
    n.set_editor_property('r', v)
    return n


def instance_axes(m, x, y):
    """the piece's own axes in world space (their lengths are its scale), and its origin"""
    out = []
    for i, v in enumerate(((1, 0, 0), (0, 1, 0), (0, 0, 1))):
        c = const3(m, v, x - 260, y + i * 110)
        t = node(m, unreal.MaterialExpressionTransform, x, y + i * 110)
        t.set_editor_property('transform_source_type', unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE)
        t.set_editor_property('transform_type', unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        mel.connect_material_expressions(c, '', t, '')
        out.append(t)
    z = const3(m, (0, 0, 0), x - 260, y + 330)
    o = node(m, unreal.MaterialExpressionTransformPosition, x, y + 330)
    o.set_editor_property('transform_source_type', unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_INSTANCE)
    o.set_editor_property('transform_type', unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
    mel.connect_material_expressions(z, '', o, '')
    return out[0], out[1], out[2], o


def weather_context(m, x, y):
    """The same house context for breakable components and batched distant pieces; no per-house MIDs."""
    cp, ip = [], []
    for i, name in enumerate(('WeatherBaseZ', 'WeatherEaveZ', 'WeatherSeed', 'WeatherValid')):
        p = scalar(m, name, 0.0, x, y + i * 90)
        p.set_editor_property('use_custom_primitive_data', True)
        p.set_editor_property('primitive_data_index', i)
        cp.append(p)
        d = node(m, unreal.MaterialExpressionPerInstanceCustomData, x + 230, y + i * 90)
        d.set_editor_property('data_index', i)
        d.set_editor_property('const_default_value', 0.0)
        ip.append(d)
    c = custom(m, 'return I3>0.5?float4(I0,I1,I2,I3):float4(C0,C1,C2,C3);',
               ['C0', 'C1', 'C2', 'C3', 'I0', 'I1', 'I2', 'I3'], unreal.CustomMaterialOutputType.CMOT_FLOAT4, x + 500, y)
    for i in range(4):
        mel.connect_material_expressions(cp[i], '', c, 'C%d' % i)
        mel.connect_material_expressions(ip[i], '', c, 'I%d' % i)
    return c


def weather_parameters(m, x, y):
    keys = ('Ag', 'Fd', 'Du', 'Mo', 'Ru', 'Rp', 'Rf', 'Wl')
    return {key: scalar(m, name, 0.0, x, y + i * 80) for i, (key, name) in enumerate(zip(keys, WEATHER['PARAMETERS']))}


HELP = ('struct FAN{ float h2(float2 p){return frac(sin(dot(p,float2(127.1,311.7)))*43758.5453);} '
        'float vn(float2 p){float2 i=floor(p),f=frac(p);f=f*f*(3-2*f);'
        'return lerp(lerp(h2(i),h2(i+float2(1,0)),f.x),lerp(h2(i+float2(0,1)),h2(i+1),f.x),f.y);} '
        'float fbm(float2 p){return vn(p)*.55+vn(p*2.13+3.1)*.3+vn(p*4.7+7.7)*.15;} '
        'float3 ramp(float t){t=saturate(t); float3 c=float3(0.20,0.32,0.07);'
        'c=lerp(c,float3(0.50,0.52,0.09),saturate((t-0.0)/0.30)); c=lerp(c,float3(0.86,0.66,0.10),saturate((t-0.30)/0.20));'
        'c=lerp(c,float3(0.88,0.40,0.07),saturate((t-0.50)/0.20)); c=lerp(c,float3(0.62,0.17,0.06),saturate((t-0.70)/0.18));'
        'c=lerp(c,float3(0.33,0.19,0.09),saturate((t-0.88)/0.12)); return c;} '
        'float gust(float t,float a,float d){return a*smoothstep(0.0,1.3,t)*(1-smoothstep(d-2.2,d,t))*step(0.0,t);} }; FAN fan; ')
WS = 'View.MaterialTextureBilinearWrapedSampler'

# the wind every moving thing shares: w = strength at this point now (0 calm .. 1 a full gust), the front crossing the map
WIND = ('float dl=dot(P.xy,float2(WX,WY))/max(GS,1.0);'
        'float w=(WB+max(fan.gust(CK-T0-dl,A0,D0),fan.gust(CK-T1-dl,A1,D1)))*(1.0-0.75*saturate(SH));')
WIND_IN = ['WX', 'WY', 'WB', 'CK', 'A0', 'T0', 'D0', 'A1', 'T1', 'D1', 'GS']
WIND_MPC = ['WindX', 'WindY', 'WindBase', 'Clock', 'GustA0', 'GustT0', 'GustD0', 'GustA1', 'GustT1', 'GustD1', 'GustSpeed']


def wind_nodes(m, x, y): return [(k, mpc(m, n, x, y + i * 70)) for i, (k, n) in enumerate(zip(WIND_IN, WIND_MPC))]


# ------------------------------------------------------------------ the kit surface: mapped in the piece's own frame
def kit_master(name='M_AL_Kit', weathered=False):
    """PBR for everything built from scaled unit pieces (and anything else without usable UVs). The texture is laid in
    metres in the piece's own rotated frame taken from the world position, so it does not stretch with the piece's
    scale and runs on unbroken from one wall panel to the next. Params: BaseTex / NormalTex / ARMTex, Tile (metres
    per repeat), Turn (1 = quarter turn), Tint, Desat, Bright, Flat (0..1 pulls the colour toward its mean), Metal,
    RoughScale, RoughAdd, Wet (how much it shows the rain), Splash (earth splashed up its foot), Stain (streaks)."""
    m = new_material(name, MATS)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    m.set_editor_property('tangent_space_normal', False)
    d0 = TEX.get('yellow_brick', {})
    bc = texobj(m, 'BaseTex', d0.get('color'), -1700, -500)
    nt = texobj(m, 'NormalTex', d0.get('normal'), -1700, -360)
    at = texobj(m, 'ARMTex', d0.get('arm'), -1700, -220)
    P = {
        'Tl': scalar(m, 'Tile', 2.0, -1700, 0), 'Tu': scalar(m, 'Turn', 0.0, -1700, 80), 'K': vector(m, 'Tint', (1, 1, 1, 1), -1700, 160),
        'Ds': scalar(m, 'Desat', 0.0, -1700, 260), 'Br': scalar(m, 'Bright', 1.0, -1700, 340), 'Fl': scalar(m, 'Flat', 0.0, -1700, 420),
        'Mt': scalar(m, 'Metal', 0.0, -1700, 500), 'Rs': scalar(m, 'RoughScale', 1.0, -1700, 580), 'Ra': scalar(m, 'RoughAdd', 0.0, -1700, 660),
        'Wt': scalar(m, 'Wet', 0.6, -1700, 740), 'Sp': scalar(m, 'Splash', 0.0, -1700, 820), 'St': scalar(m, 'Stain', 0.25, -1700, 900),
        'Wet': mpc(m, 'Wet', -1700, 980),
    }
    if weathered:
        P.update(weather_parameters(m, -2200, 0))
        P['CX'] = weather_context(m, -2500, 1800)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1700, 1060)
    wn = node(m, unreal.MaterialExpressionVertexNormalWS, -1700, 1140)
    ax, ay, az, org = instance_axes(m, -1700, 1240)
    ins = ['TX', 'P', 'N', 'AX', 'AY', 'AZ', 'O'] + list(P.keys())
    pro = ('float sx=max(length(AX),1e-4), sy=max(length(AY),1e-4), sz=max(length(AZ),1e-4);'
           'float3 ux=AX/sx, uy=AY/sy, uz=AZ/sz;'
           'float3 p=float3(dot(P,ux),dot(P,uy),dot(P,uz))*0.01; float3 n=float3(dot(N,ux),dot(N,uy),dot(N,uz)); float3 an=abs(n);'
           'float3 dpx=ddx(p), dpy=ddy(p); float2 uv, gx, gy; float3 T, B;'
           'if(an.x>=an.y && an.x>=an.z){uv=float2(p.y,-p.z); gx=float2(dpx.y,-dpx.z); gy=float2(dpy.y,-dpy.z); T=uy; B=-uz;}'
           'else if(an.y>=an.z){uv=float2(p.x,-p.z); gx=float2(dpx.x,-dpx.z); gy=float2(dpy.x,-dpy.z); T=ux; B=-uz;}'
           'else{uv=float2(p.x,p.y); gx=dpx.xy; gy=dpy.xy; T=ux; B=uy;}'
           'if(Tu>0.5){uv=float2(-uv.y,uv.x); gx=float2(-gx.y,gx.x); gy=float2(-gy.y,gy.x); float3 t2=T; T=-B; B=t2;}'
           'float it=1.0/max(Tl,0.01); float4 s=Texture2DSampleGrad(TX,TXSampler,uv*it,gx*it,gy*it);'
           'float hloc=dot(P-O,uz)*0.01+sz*0.5;'                                   # metres above the piece's own foot
           'float n1=fan.fbm(float2(dot(p.xy,float2(0.7,0.7)),p.z*0.35)*0.9), n2=fan.vn(float2(p.x+p.y,p.z*0.12)*2.3);'
           'float up=saturate(N.z); float wet=saturate(Wet*Wt)*(0.35+0.65*up);'
           'float splash=saturate(Sp)*saturate(1.0-hloc/0.55)*(0.45+0.55*n1);'
           'float stain=saturate(St)*saturate(n2*1.6-0.75)*(1.0-up);')
    if weathered: pro += WEATHER['SURFACE_MASK']
    def mk(code, out_t, x, y, tx):
        c = custom(m, HELP + pro + code, ins, out_t, x, y)
        mel.connect_material_expressions(tx, '', c, 'TX')
        wire(m, c, (('P', wp, ''), ('N', wn, ''), ('AX', ax, ''), ('AY', ay, ''), ('AZ', az, ''), ('O', org, '')))
        for k, v in P.items(): mel.connect_material_expressions(v, '', c, k)
        return c
    col = mk('float3 c=s.rgb; float l=dot(c,float3(.3,.59,.11)); c=lerp(c,l.xxx,Ds); c=lerp(c,float3(0.5,0.5,0.5)*(0.6+0.8*l),Fl*0.6);'
             'c*=K.rgb*Br; c*=lerp(0.9,1.07,n1);' + (WEATHER['SURFACE_COLOR'] if weathered else
             'c=lerp(c,c*float3(0.62,0.58,0.52),stain*0.5); c=lerp(c,float3(0.11,0.085,0.06),splash*0.75); c*=lerp(1.0,0.74,wet); return c;'), F3, -800, -500, bc)
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    nrm = mk('float2 nxy=(s.rg*2-1)*(1.0-0.5*wet*up)' + ('*(1.0-coating*0.12)' if weathered else '') + '; return normalize(T*nxy.x+B*nxy.y+N*sqrt(saturate(1-dot(nxy,nxy))));', F3, -800, -200, nt)
    mel.connect_material_property(nrm, '', MP.MP_NORMAL)
    rgh = mk(WEATHER['SURFACE_ROUGHNESS'] if weathered else 'float r=saturate(s.g*Rs+Ra); r=lerp(r,r*0.42+0.04,wet); return lerp(r,0.9,splash);', F1, -800, 100, at)
    mel.connect_material_property(rgh, '', MP.MP_ROUGHNESS)
    met = mk('return Mt*saturate(s.b+0.35)' + ('*(1.0-saturate(splash+rust+moss+dust*0.65));' if weathered else '*(1-splash);'), F1, -800, 350, at)
    mel.connect_material_property(met, '', MP.MP_METALLIC)
    ao = mk('return s.r;', F1, -800, 600, at)
    mel.connect_material_property(ao, '', MP.MP_AMBIENT_OCCLUSION)
    finish(m)
    log('material', name)
    return m


def uv_master(name='M_AL_UV', wind=False, weathered=False):
    """the same surface on meshes that carry real UVs (roofs of the church, domes, bark, poles). wind = branches that
    bend with the trees (vertex colour R weight, G phase; per-instance data 3 = shelter)."""
    m = new_material(name, MATS)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    d0 = TEX.get('box_profile_metal_sheet', {})
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -1700, -700)
    tl = vector(m, 'TileUV', (1, 1, 0, 0), -1700, -620)
    uvc = custom(m, 'return UV*TL.xy;', ['UV', 'TL'], unreal.CustomMaterialOutputType.CMOT_FLOAT2, -1450, -660)
    wire(m, uvc, (('UV', tc, ''), ('TL', tl, '')))
    S = {}
    for i, (key, slot, stype) in enumerate((('BaseTex', 'color', unreal.MaterialSamplerType.SAMPLERTYPE_COLOR), ('NormalTex', 'normal', unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL),
                                            ('ARMTex', 'arm', unreal.MaterialSamplerType.SAMPLERTYPE_MASKS))):
        t = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1200, -700 + i * 240)
        t.set_editor_property('parameter_name', key)
        if d0.get(slot): t.set_editor_property('texture', d0[slot])
        t.set_editor_property('sampler_type', stype)
        mel.connect_material_expressions(uvc, '', t, 'UVs')
        S[key] = t
    P = {'K': vector(m, 'Tint', (1, 1, 1, 1), -1700, 0), 'Ds': scalar(m, 'Desat', 0.0, -1700, 100), 'Br': scalar(m, 'Bright', 1.0, -1700, 180),
         'Mt': scalar(m, 'Metal', 0.0, -1700, 260), 'Rs': scalar(m, 'RoughScale', 1.0, -1700, 340), 'Ra': scalar(m, 'RoughAdd', 0.0, -1700, 420),
         'Wt': scalar(m, 'Wet', 0.6, -1700, 500), 'Ns': scalar(m, 'NormalScale', 1.0, -1700, 580), 'Wet': mpc(m, 'Wet', -1700, 660)}
    wn = node(m, unreal.MaterialExpressionVertexNormalWS, -1700, 740)
    if weathered:
        P.update(weather_parameters(m, -2200, 0))
        P['CX'] = weather_context(m, -2500, 1800)
        P['P'] = node(m, unreal.MaterialExpressionWorldPosition, -1700, 900)
        P['AX'], P['AY'], P['AZ'], P['O'] = instance_axes(m, -1700, 1100)
        P['Sp'] = scalar(m, 'Splash', 0.0, -2200, 760)
        P['St'] = scalar(m, 'Stain', 0.15, -2200, 840)
    ins = ['C', 'N'] + list(P.keys())
    def mk(code, out_t, x, y, src, pin=''):
        c = custom(m, code, ins, out_t, x, y)
        mel.connect_material_expressions(src, pin, c, 'C'); mel.connect_material_expressions(wn, '', c, 'N')
        for k, v in P.items(): mel.connect_material_expressions(v, '', c, k)
        return c
    wet = (HELP + WEATHER['SURFACE_FRAME'] + WEATHER['SURFACE_MASK']) if weathered else 'float up=saturate(N.z); float wet=saturate(Wet*Wt)*(0.35+0.65*up);'
    col = mk(wet + 'float3 c=C.rgb; float l=dot(c,float3(.3,.59,.11)); c=lerp(c,l.xxx,Ds)*K.rgb*Br;' +
             (WEATHER['SURFACE_COLOR'] if weathered else 'return c*lerp(1.0,0.76,wet);'), F3, -700, -700, S['BaseTex'])
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    nr = mk('return normalize(float3(C.xy*Ns,C.z));', F3, -700, -450, S['NormalTex'])
    mel.connect_material_property(nr, '', MP.MP_NORMAL)
    rg = mk(wet + ('float3 s=C.rgb;' + WEATHER['SURFACE_ROUGHNESS'] if weathered else 'float r=saturate(C.g*Rs+Ra); return lerp(r,r*0.42+0.04,wet);'), F1, -700, -200, S['ARMTex'])
    mel.connect_material_property(rg, '', MP.MP_ROUGHNESS)
    mt = mk((wet + 'return Mt*saturate(C.b+0.35)*(1.0-saturate(rust+moss+dust*0.65));') if weathered else 'return Mt*saturate(C.b+0.35);', F1, -700, 0, S['ARMTex'])
    mel.connect_material_property(mt, '', MP.MP_METALLIC)
    ao = mk('return C.r;', F1, -700, 200, S['ARMTex'])
    mel.connect_material_property(ao, '', MP.MP_AMBIENT_OCCLUSION)
    if wind:
        wp = node(m, unreal.MaterialExpressionWorldPosition, -1700, 900)
        vc = node(m, unreal.MaterialExpressionVertexColor, -1700, 980)
        _, _, _, org = instance_axes(m, -1700, 1100)
        sh = node(m, unreal.MaterialExpressionPerInstanceCustomData, -1700, 1560); sh.set_editor_property('data_index', 3); sh.set_editor_property('const_default_value', 0.0)
        wn_ = wind_nodes(m, -1400, 900)
        wpo = custom(m, HELP + WIND + TREE_WPO.replace('VC.b', '0.0'), ['P', 'O', 'VC', 'SH'] + WIND_IN, F3, -700, 900)
        wire(m, wpo, [('P', wp, ''), ('O', org, ''), ('VC', vc, ''), ('SH', sh, '')] + [(k, n, '') for k, n in wn_])
        mel.connect_material_property(wpo, '', MP.MP_WORLD_POSITION_OFFSET)
    finish(m)
    log('material', name)
    return m


# the crown's motion: the whole crown leans downwind (more with height), every limb swings on its own phase (more
# toward the twig tips), the leaves flutter at their free edges. Amplitudes follow the wind, frequencies stay fixed.
TREE_WPO = ('float h=saturate((P.z-O.z)/1300.0); float3 dir=float3(WX,WY,0); float ph=dot(O.xy,float2(0.0031,0.0047));'
            'float sway=sin(CK*1.15+ph)*0.6+sin(CK*0.61+ph*1.9)*0.4;'
            'float3 off=dir*(h*h*(7.0+34.0*w)*w*(0.72+0.28*sway));'
            'float lp=VC.g*6.2832+ph*3.0;'
            'off+=(dir*sin(CK*1.9+lp)+float3(-WY,WX,0)*cos(CK*1.47+lp*1.3)*0.7+float3(0,0,1)*sin(CK*2.3+lp*0.7)*0.4)*(VC.r*VC.r*(1.5+15.0*w));'
            'float fl=sin(CK*11.0+dot(P,float3(0.047,0.039,0.053)));'
            'off+=float3(fl*0.6,cos(CK*9.3+P.x*0.05)*0.6,fl)*(VC.b*(0.35+3.0*w));'
            'return off;')


def foliage_material():
    """Leaf cards. The atlas is data: R shade, G a tone id per leaf, B wood, A coverage. Per-instance data:
    0 = leaves lost (0..1), 1 = how far the tree has turned (0 green .. 1 brown), 2 = how mixed its leaves are,
    3 = shelter from the wind. A leaf's own tone id picks its colour round the tree's stage and its turn to fall.
    uv1 = height in the crown, distance from the trunk: the top and the outside turn first."""
    m = new_material('M_AL_Foliage', MATS)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    m.set_editor_property('opacity_mask_clip_value', 0.4)
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -1500, -500)
    t1 = node(m, unreal.MaterialExpressionTextureCoordinate, -1500, -420); t1.set_editor_property('coordinate_index', 1)
    tx = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1250, -500)
    tx.set_editor_property('parameter_name', 'Atlas'); tx.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    if TEX.get('T_AL_LeafAtlas'): tx.set_editor_property('texture', TEX['T_AL_LeafAtlas'])
    mel.connect_material_expressions(tc, '', tx, 'UVs')
    tn = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1250, -250)
    tn.set_editor_property('parameter_name', 'AtlasN'); tn.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    if TEX.get('T_AL_LeafAtlasN'): tn.set_editor_property('texture', TEX['T_AL_LeafAtlasN'])
    mel.connect_material_expressions(tc, '', tn, 'UVs')
    D = []
    for i, dv in enumerate((0.0, 0.5, 0.45, 0.0)):
        d = node(m, unreal.MaterialExpressionPerInstanceCustomData, -1500, -100 + i * 90)
        d.set_editor_property('data_index', i); d.set_editor_property('const_default_value', dv)
        D.append(d)
    br = scalar(m, 'Bright', 1.15, -1500, 300)
    wood = vector(m, 'WoodColor', (0.16, 0.12, 0.09, 1), -1500, 380)
    col = custom(m, HELP + 'float st=saturate(ST+(T.g-0.5)*SP+(U1.x-0.5)*0.24+(U1.y-0.5)*0.1); float3 c=fan.ramp(st)*T.r*BR;'
                 'return lerp(c,WD.rgb*(0.5+T.r),saturate(T.b*2.0));', ['T', 'U1', 'ST', 'SP', 'BR', 'WD'], F3, -700, -500)
    wire(m, col, (('T', tx, ''), ('U1', t1, ''), ('ST', D[1], ''), ('SP', D[2], ''), ('BR', br, ''), ('WD', wood, '')))
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    msk = custom(m, 'float keep=T.b>0.5?1.0:step(LS,frac(T.g*7.31+0.137)); return TA*keep;', ['T', 'TA', 'LS'], F1, -700, -300)
    wire(m, msk, (('T', tx, ''), ('TA', tx, 'A'), ('LS', D[0], '')))
    mel.connect_material_property(msk, '', MP.MP_OPACITY_MASK)
    sss = custom(m, 'return C*float3(1.0,0.86,0.42)*0.85*(1.0-saturate(T.b*2.0));', ['C', 'T'], F3, -400, -420)
    wire(m, sss, (('C', col, ''), ('T', tx, '')))
    mel.connect_material_property(sss, '', MP.MP_SUBSURFACE_COLOR)
    nr = custom(m, 'return normalize(float3(C.xy*0.7,C.z));', ['C'], F3, -700, -150)
    mel.connect_material_expressions(tn, '', nr, 'C')
    mel.connect_material_property(nr, '', MP.MP_NORMAL)
    r = const1(m, 0.62, -700, 0); mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    sp = const1(m, 0.25, -700, 80); mel.connect_material_property(sp, '', MP.MP_SPECULAR)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1500, 500)
    vc = node(m, unreal.MaterialExpressionVertexColor, -1500, 580)
    _, _, _, org = instance_axes(m, -1500, 700)
    wn_ = wind_nodes(m, -1200, 500)
    wpo = custom(m, HELP + WIND + TREE_WPO, ['P', 'O', 'VC', 'SH'] + WIND_IN, F3, -700, 500)
    wire(m, wpo, [('P', wp, ''), ('O', org, ''), ('VC', vc, ''), ('SH', D[3], '')] + [(k, n, '') for k, n in wn_])
    mel.connect_material_property(wpo, '', MP.MP_WORLD_POSITION_OFFSET)
    finish(m)
    log('material M_AL_Foliage')


def card_material(name, tex_key, nrm_key, particle=False):
    """leaves lying on the ground (per-instance data 0 = stage, 1 = spread, 2 = fade) and the flying leaves (the
    particle's colour is the leaf's colour, its alpha fades it in and out)"""
    m = new_material(name, MATS)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    m.set_editor_property('opacity_mask_clip_value', 0.4)
    if particle: m.set_editor_property('used_with_niagara_mesh_particles', True)
    else: m.set_editor_property('used_with_instanced_static_meshes', True)
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -1300, -300)
    tx = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1050, -300)
    tx.set_editor_property('parameter_name', 'Atlas'); tx.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    if TEX.get(tex_key): tx.set_editor_property('texture', TEX[tex_key])
    mel.connect_material_expressions(tc, '', tx, 'UVs')
    tn = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1050, -50)
    tn.set_editor_property('parameter_name', 'AtlasN'); tn.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    if TEX.get(nrm_key): tn.set_editor_property('texture', TEX[nrm_key])
    mel.connect_material_expressions(tc, '', tn, 'UVs')
    if particle:
        pc = node(m, unreal.MaterialExpressionParticleColor, -1300, 200)
        col = custom(m, 'return PC.rgb*(0.45+0.75*T.r);', ['T', 'PC'], F3, -600, -300)
        wire(m, col, (('T', tx, ''), ('PC', pc, '')))
        msk = custom(m, 'return TA*step(0.5,PA);', ['TA', 'PA'], F1, -600, -100)
        wire(m, msk, (('TA', tx, 'A'), ('PA', pc, 'A')))
    else:
        D = []
        for i, dv in enumerate((0.55, 0.5, 1.0)):
            d = node(m, unreal.MaterialExpressionPerInstanceCustomData, -1300, 200 + i * 90)
            d.set_editor_property('data_index', i); d.set_editor_property('const_default_value', dv)
            D.append(d)
        wetp = mpc(m, 'Wet', -1300, 500)
        col = custom(m, HELP + 'float3 c=fan.ramp(saturate(ST+(T.g-0.5)*SP))*T.r*0.95; return c*lerp(1.0,0.7,saturate(Wet));', ['T', 'ST', 'SP', 'Wet'], F3, -600, -300)
        wire(m, col, (('T', tx, ''), ('ST', D[0], ''), ('SP', D[1], ''), ('Wet', wetp, '')))
        msk = custom(m, 'return TA*step(frac(T.g*5.71+0.31),FD);', ['T', 'TA', 'FD'], F1, -600, -100)
        wire(m, msk, (('T', tx, ''), ('TA', tx, 'A'), ('FD', D[2], '')))
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(msk, '', MP.MP_OPACITY_MASK)
    sss = custom(m, 'return C*float3(1.0,0.85,0.4)*0.6;', ['C'], F3, -300, -220)
    mel.connect_material_expressions(col, '', sss, 'C')
    mel.connect_material_property(sss, '', MP.MP_SUBSURFACE_COLOR)
    mel.connect_material_property(tn, '', MP.MP_NORMAL)
    r = const1(m, 0.5 if not particle else 0.6, -600, 100); mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    finish(m)
    log('material', name)


def leaf_particle_material():
    """A leaf in the air (Niagara mesh particles, NS_AL_Leaves). Niagara only carries it along with the wind; what
    makes it a leaf is here: it tumbles about an axis that wanders, at a rate that changes with the eddy it is in
    (noise of where it is, so neighbours differ and nothing spins in step), it side-slips as it glides, grows in
    from nothing and shrinks away at the end of its life, and when it comes down to the ground it lies flat on it.
    Particle colour: rgb = the leaf's colour; alpha = the ground's height under its emitter, (z + 5000) / 10000."""
    m = new_material('M_AL_LeafParticle', MATS)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    m.set_editor_property('opacity_mask_clip_value', 0.4)
    m.set_editor_property('used_with_niagara_mesh_particles', True)
    m.set_editor_property('tangent_space_normal', False)
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -1500, -500)
    tx = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1250, -500)
    tx.set_editor_property('parameter_name', 'Atlas'); tx.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    if TEX.get('T_AL_LeafSingles'): tx.set_editor_property('texture', TEX['T_AL_LeafSingles'])
    mel.connect_material_expressions(tc, '', tx, 'UVs')
    pc = node(m, unreal.MaterialExpressionParticleColor, -1500, -250)
    pp = node(m, unreal.MaterialExpressionParticlePositionWS, -1500, -100)
    rt = node(m, unreal.MaterialExpressionParticleRelativeTime, -1500, 0)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1500, 100)
    vn = node(m, unreal.MaterialExpressionVertexNormalWS, -1500, 200)
    wx = mpc(m, 'WindX', -1500, 300); wy = mpc(m, 'WindY', -1500, 380)
    pre = ('float3 c=PP; float zg=(PA-0.5)*10000.0; float n1=fan.vn(c.xy*0.011+3.1), n2=fan.vn(c.xy*0.017+c.z*0.013+7.7);'
           'float land=saturate((zg+6.0-c.z)/30.0);'
           'float a1=(RT*34.0*(0.55+0.9*n1)+n2*6.2832)*(1.0-land)+land*(n1*0.5-0.25);'
           'float a2=RT*10.5*(0.5+n2)+n1*6.2832;'
           'float3 ax=normalize(lerp(float3(cos(a2),sin(a2),0.45*sin(a2*1.7+1.3)),float3(cos(a2),sin(a2),0.0),land));'
           'float s1=sin(a1), c1=cos(a1);')
    ins = ['PP', 'PA', 'RT', 'P', 'N', 'WX', 'WY']
    def mk(code, t, x, y):
        cc = custom(m, HELP + pre + code, ins, t, x, y)
        wire(m, cc, (('PP', pp, ''), ('PA', pc, 'A'), ('RT', rt, ''), ('P', wp, ''), ('N', vn, ''), ('WX', wx, ''), ('WY', wy, '')))
        return cc
    wpo = mk('float3 r=P-c; float3 rr=r*c1+cross(ax,r)*s1+ax*dot(ax,r)*(1.0-c1);'
             'float grow=smoothstep(0.0,0.07,RT)*(1.0-smoothstep(0.9,1.0,RT));'
             'float3 p=c+rr*grow+float3(-WY,WX,0)*sin(RT*9.0+n1*6.2832)*14.0*(1.0-land);'
             'p.z=max(p.z,zg+1.5+n2*2.0); return p-P;', F3, -700, 100)
    mel.connect_material_property(wpo, '', MP.MP_WORLD_POSITION_OFFSET)
    nrm = mk('float3 nn=N*c1+cross(ax,N)*s1+ax*dot(ax,N)*(1.0-c1); return normalize(lerp(nn,float3(0,0,1),land*0.8));', F3, -700, 300)
    mel.connect_material_property(nrm, '', MP.MP_NORMAL)
    col = custom(m, 'return PC.rgb*(0.45+0.75*T.r);', ['T', 'PC'], F3, -700, -500)
    wire(m, col, (('T', tx, ''), ('PC', pc, '')))
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(tx, 'A', MP.MP_OPACITY_MASK)
    sss = custom(m, 'return C*float3(1.0,0.85,0.4)*0.6;', ['C'], F3, -400, -420)
    mel.connect_material_expressions(col, '', sss, 'C')
    mel.connect_material_property(sss, '', MP.MP_SUBSURFACE_COLOR)
    r = const1(m, 0.6, -700, -300); mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    finish(m)
    log('material M_AL_LeafParticle')


def grass_material():
    """autumn grass cards: atlas R shade, G dryness, A coverage; vertex colour = height in the tuft (bends with the
    wind and under the gusts); per-instance random picks the tuft and tints it"""
    m = new_material('M_AL_Grass', MATS)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    m.set_editor_property('opacity_mask_clip_value', 0.38)
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -1500, -400)
    pir = node(m, unreal.MaterialExpressionPerInstanceRandom, -1500, -300)
    uv = custom(m, 'return float2((UV.x+floor(R*3.999))*0.25,UV.y);', ['UV', 'R'], unreal.CustomMaterialOutputType.CMOT_FLOAT2, -1250, -360)
    wire(m, uv, (('UV', tc, ''), ('R', pir, '')))
    tx = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1000, -400)
    tx.set_editor_property('parameter_name', 'Atlas'); tx.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    if TEX.get('T_AL_GrassAtlas'): tx.set_editor_property('texture', TEX['T_AL_GrassAtlas'])
    mel.connect_material_expressions(uv, '', tx, 'UVs')
    ca = vector(m, 'Green', (0.14, 0.2, 0.05, 1), -1500, -100); cb = vector(m, 'Straw', (0.42, 0.34, 0.14, 1), -1500, 0)
    wetp = mpc(m, 'Wet', -1500, 100)
    col = custom(m, 'float d=saturate(T.g*0.75+(R-0.5)*0.6-0.14); float3 c=lerp(GA.rgb,GB.rgb,d)*(0.55+0.75*T.r); return c*lerp(1.0,0.82,saturate(Wet));', ['T', 'R', 'GA', 'GB', 'Wet'], F3, -600, -400)
    wire(m, col, (('T', tx, ''), ('R', pir, ''), ('GA', ca, ''), ('GB', cb, ''), ('Wet', wetp, '')))
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(tx, 'A', MP.MP_OPACITY_MASK)
    sss = custom(m, 'return C*float3(0.9,1.0,0.45)*0.7;', ['C'], F3, -300, -320)
    mel.connect_material_expressions(col, '', sss, 'C')
    mel.connect_material_property(sss, '', MP.MP_SUBSURFACE_COLOR)
    r = const1(m, 0.7, -600, -100); mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    up = const3(m, (0, 0, 1), -600, 0); mel.connect_material_property(up, '', MP.MP_NORMAL)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1500, 300)
    vc = node(m, unreal.MaterialExpressionVertexColor, -1500, 380)
    sh0 = const1(m, 0.0, -1500, 460)
    wn_ = wind_nodes(m, -1200, 300)
    wpo = custom(m, HELP + 'float SH=S0;' + WIND + 'float k=VC.r*VC.r; float3 dir=float3(WX,WY,0);'
                 'float rip=sin(CK*2.6+dot(P.xy,float2(0.011,0.017)))*0.5+sin(CK*4.1+dot(P.xy,float2(-0.023,0.013)))*0.5;'
                 'return (dir*(6.0+26.0*w)*w*(0.7+0.3*rip)+float3(-WY,WX,0)*rip*(1.0+4.0*w)+float3(0,0,-1)*(3.0*w+9.0*w*w))*k;', ['P', 'VC', 'S0'] + WIND_IN, F3, -600, 300)
    wire(m, wpo, [('P', wp, ''), ('VC', vc, ''), ('S0', sh0, '')] + [(k, n, '') for k, n in wn_])
    mel.connect_material_property(wpo, '', MP.MP_WORLD_POSITION_OFFSET)
    finish(m)
    log('material M_AL_Grass')


def terrain_material():
    """The village ground after rain in October. Vertex colour: R worn / dry grass, G bare wet earth, B cavity shade,
    A fallen leaves. UV1: x = standing water (puddles form where it is high), y = gravel. Layers blend by their own
    relief; puddles are flat, dark and mirror the sky; leaves lie in drifts, thick where A says so."""
    m = new_material('M_AL_Terrain', MATS)
    m.set_editor_property('tangent_space_normal', False)
    objs = []
    y = -1100
    for key, tid, slot in (('GrC', 'sparse_grass', 'color'), ('GrN', 'forrest_ground_01', 'normal'), ('DrC', 'withered_grass', 'color'), ('MuC', 'muddy_tracks', 'color'),
                           ('MuN', 'brown_mud_03', 'normal'), ('M2C', 'brown_mud_03', 'color'), ('LfC', 'dry_decay_leaves', 'color'), ('L2C', 'forest_leaves_03', 'color'),
                           ('LfN', 'forest_leaves_03', 'normal'), ('GvC', 'gravel_road', 'color'), ('GfC', 'forrest_ground_01', 'color'), ('GlC', 'leafy_grass', 'color')):
        objs.append((key, texobj(m, key, TEX.get(tid, {}).get(slot), -1700, y))); y += 120
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1700, y)
    vc = node(m, unreal.MaterialExpressionVertexColor, -1700, y + 110)
    vn = node(m, unreal.MaterialExpressionVertexNormalWS, -1700, y + 220)
    t1 = node(m, unreal.MaterialExpressionTextureCoordinate, -1700, y + 330); t1.set_editor_property('coordinate_index', 1)
    wetp = mpc(m, 'Wet', -1700, y + 440); ck = mpc(m, 'Clock', -1700, y + 520); wx = mpc(m, 'WindX', -1700, y + 600); wy = mpc(m, 'WindY', -1700, y + 680)
    names = [k for k, _ in objs] + ['P', 'W', 'WA', 'N', 'U1', 'Wet', 'CK', 'WX', 'WY']
    pro = ('float2 xy=P.xy*0.01; float m1=fan.fbm(xy*0.045), m2=fan.vn(xy*0.31+3.1), m3=fan.vn(xy*1.9+1.7), m4=fan.fbm(xy*0.6+9.2);'
           # the grass of an October yard: still green, mown short, twigs and the first leaves in it (two scales, so it does not tile)
           'float3 cg=lerp(Texture2DSample(GfC,{ws},xy/3.1).rgb,Texture2DSample(GfC,{ws},xy/11.7+0.37).rgb,0.4);'
           'float3 cgl=Texture2DSample(GlC,{ws},xy/2.6+0.11).rgb; float3 csp=Texture2DSample(GrC,{ws},xy/2.7).rgb;'
           'float3 cd=Texture2DSample(DrC,{ws},xy/3.1).rgb; float3 cm=lerp(Texture2DSample(MuC,{ws},xy/2.3).rgb,Texture2DSample(M2C,{ws},xy/2.9+0.21).rgb,saturate(m2*1.3-0.1));'
           'float3 cl=lerp(Texture2DSample(LfC,{ws},xy/1.6).rgb,Texture2DSample(L2C,{ws},xy/1.9+0.43).rgb,saturate(m4*1.5-0.35)); float3 cv=Texture2DSample(GvC,{ws},xy/2.1).rgb;'
           'cg=cg*float3(0.9,1.0,0.74)*lerp(0.78,1.08,m1); cgl=cgl*float3(0.96,0.98,0.76); csp=csp*float3(1.1,1.12,0.9);'
           'cd=cd*float3(0.8,0.76,0.56)*lerp(0.8,1.05,m2); cv=lerp(dot(cv,float3(.3,.59,.11)).xxx,cv,0.35)*float3(0.74,0.72,0.68);'
           'cm=cm*float3(0.62,0.56,0.5); cl=cl*float3(1.25,1.02,0.74);'
           'float lg=dot(cg,float3(.3,.59,.11)), ll=dot(cl,float3(.3,.59,.11));'
           # yellowed patches only where the ground says it is worn or dry; thin grass on soil where it is trodden
           'float dry=saturate(W.r*1.25+(m1-0.5)*0.7-0.42); float mud=saturate(W.g*1.6+(m3-0.5)*0.7*W.g-lg*0.6*(1-W.g)); float grv=saturate(U1.y*1.5+(m3-0.5)*0.6*U1.y);'
           'float thin=saturate(W.g*3.2+(m3-0.5)*0.5)*(1.0-mud); float fewl=saturate(WA*3.0+(m4-0.5)*0.5*saturate(WA*6.0));'
           # leaves: a thin scatter everywhere under and downwind of trees, closing into a carpet where A is high
           'float lf=saturate(WA*2.4+(m4-0.55)*1.5*saturate(WA*4.0)+(ll-0.3)*0.8*saturate(WA*3.0));'
           'float pud=saturate((U1.x+(m4-0.5)*0.55+(m3-0.5)*0.2-0.62)*7.0);'
           'float damp=saturate(Wet)*(0.45+0.55*saturate(U1.x*1.5+mud*0.6));').format(ws=WS)
    col = (pro + 'float3 c=lerp(cg,cgl,fewl*0.85); c=lerp(c,cd,dry*0.8); c=lerp(c,csp,thin*0.8); c=lerp(c,cv,grv); c=lerp(c,cm,mud); c=lerp(c,cl,lf); c*=W.b; c*=lerp(1.0,0.72,damp);'
           'c=lerp(c,float3(0.035,0.03,0.022),pud*0.88); return c;')
    nrm = (pro + 'float2 gn=(Texture2DSample(GrN,{ws},xy/2.7).rg*2-1)*0.8, mn=(Texture2DSample(MuN,{ws},xy/2.9+0.21).rg*2-1)*1.1, ln=(Texture2DSample(LfN,{ws},xy/1.9+0.43).rg*2-1)*0.9;'
           'float2 t=lerp(gn,mn,saturate(mud+grv*0.5)); t=lerp(t,ln,lf);'
           'float2 rp=float2(fan.vn(xy*3.1+float2(WX,WY)*CK*0.35)-0.5,fan.vn(xy*3.7-float2(WX,WY)*CK*0.28+5.3)-0.5)*0.05;'
           't=lerp(t,rp,pud); return normalize(N+float3(t.x,-t.y,0)*(1.0-0.9*pud)+float3(rp,0)*pud);').format(ws=WS)
    rgh = (pro + 'float r=lerp(0.92,0.86,dry); r=lerp(r,0.8,grv); r=lerp(r,0.7,mud); r=lerp(r,0.82,lf); r=lerp(r,r*0.5,damp); return lerp(r,0.035,pud);')
    spc = (pro + 'return lerp(0.3,0.6,pud);')
    for i, (code, prop, t) in enumerate(((col, MP.MP_BASE_COLOR, F3), (nrm, MP.MP_NORMAL, F3), (rgh, MP.MP_ROUGHNESS, F1), (spc, MP.MP_SPECULAR, F1))):
        c = custom(m, HELP + code, names, t, -700, -400 + i * 320, 'alesino ground')
        for n, o in objs: mel.connect_material_expressions(o, '', c, n)
        wire(m, c, (('P', wp, ''), ('W', vc, ''), ('WA', vc, 'A'), ('N', vn, ''), ('U1', t1, ''), ('Wet', wetp, ''), ('CK', ck, ''), ('WX', wx, ''), ('WY', wy, '')))
        mel.connect_material_property(c, '', prop)
    finish(m)
    log('material M_AL_Terrain')


def road_master():
    """Draped strips and patches: asphalt, concrete paths, gravel, the dug beds. World-mapped, so pieces that overlap
    at a junction join without a seam. Vertex colour: A = how solid the strip is (it breaks up raggedly toward a
    transparent edge), R = verge dirt and leaves creeping in from the edge, G = standing water.
    Params: BaseTex / NormalTex / ARMTex, Tile, Tint, Desat, Bright, Patch (darker repairs), Leaves, Puddles."""
    m = new_material('M_AL_Road', MATS)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('opacity_mask_clip_value', 0.5)
    m.set_editor_property('tangent_space_normal', False)
    try: m.set_editor_property('dither_opacity_mask', True)
    except Exception as e: log('dither', e)
    d0 = TEX.get('asphalt_04', {})
    objs = [('BC', texobj(m, 'BaseTex', d0.get('color'), -1700, -700)), ('NT', texobj(m, 'NormalTex', d0.get('normal'), -1700, -580)), ('AT', texobj(m, 'ARMTex', d0.get('arm'), -1700, -460)),
            ('LfC', texobj(m, 'LeafTex', TEX.get('dry_decay_leaves', {}).get('color'), -1700, -340)), ('MuC', texobj(m, 'DirtTex', TEX.get('muddy_tracks', {}).get('color'), -1700, -220))]
    P = {'Tl': scalar(m, 'Tile', 3.0, -1700, 0), 'K': vector(m, 'Tint', (1, 1, 1, 1), -1700, 80), 'Ds': scalar(m, 'Desat', 0.0, -1700, 180), 'Br': scalar(m, 'Bright', 1.0, -1700, 260),
         'Pt': scalar(m, 'Patch', 0.5, -1700, 340), 'Lv': scalar(m, 'Leaves', 0.5, -1700, 420), 'Pd': scalar(m, 'Puddles', 0.6, -1700, 500), 'Rs': scalar(m, 'RoughScale', 1.0, -1700, 580),
         'Wet': mpc(m, 'Wet', -1700, 660), 'CK': mpc(m, 'Clock', -1700, 740), 'WX': mpc(m, 'WindX', -1700, 820), 'WY': mpc(m, 'WindY', -1700, 900)}
    P.update({'Cr': scalar(m, 'Cracks', 0.0, -2100, 0), 'Du': scalar(m, 'Dust', 0.0, -2100, 80)})
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1700, 980)
    vc = node(m, unreal.MaterialExpressionVertexColor, -1700, 1060)
    vn = node(m, unreal.MaterialExpressionVertexNormalWS, -1700, 1140)
    names = [k for k, _ in objs] + ['P', 'W', 'WA', 'N'] + list(P.keys())
    pro = ('float2 xy=P.xy*0.01; float m1=fan.fbm(xy*0.11), m2=fan.vn(xy*0.47+2.3), m3=fan.vn(xy*2.1+4.1), m4=fan.fbm(xy*0.7+9.2);'
           'float4 s=lerp(Texture2DSample(BC,{ws},xy/Tl),Texture2DSample(BC,{ws},xy/(Tl*3.37)+0.31),0.3);'
           'float edge=saturate(W.r*1.25+(m3-0.5)*0.7*saturate(W.r*3.0));'
           'float lf=saturate(Lv)*saturate((W.r*1.6+0.12)*2.2+(m4-0.62)*2.4)*step(0.56,fan.vn(xy*4.3+m2*3.0)+W.r*0.45);'
           'float pud=saturate(Pd)*saturate((W.g*1.2+(m1-0.5)*0.9+(m2-0.5)*0.35-0.52)*7.0);'
           + WEATHER['ROAD_MASK'] +
           'float damp=saturate(Wet)*(0.5+0.5*saturate(m1*1.6-0.2));').format(ws=WS)
    col = (pro + 'float3 c=s.rgb; float l=dot(c,float3(.3,.59,.11)); c=lerp(c,l.xxx,Ds)*K.rgb*Br; c*=lerp(0.9,1.08,m1); c=lerp(c,c*0.64,patch);'
           'c=lerp(c,c*0.28,crack); c=lerp(c,float3(.045,.039,.032),seal*0.65); c=lerp(c,float3(.25,.22,.175),roadDust*0.32);'
           'float3 dirt=Texture2DSample(MuC,{ws},xy/2.3).rgb*float3(0.6,0.55,0.5); c=lerp(c,dirt,edge*0.85);'
           'float3 lc=Texture2DSample(LfC,{ws},xy/1.6).rgb*float3(1.25,1.02,0.74); c=lerp(c,lc,lf);'
           'c*=lerp(1.0,0.66,damp); c=lerp(c,float3(0.03,0.03,0.03),pud*0.85); return c;').format(ws=WS)
    nrm = (pro + 'float2 t=(lerp(Texture2DSample(NT,{ws},xy/Tl),Texture2DSample(NT,{ws},xy/(Tl*3.37)+0.31),0.3).rg*2-1);'
           'float2 rp=float2(fan.vn(xy*3.1+float2(WX,WY)*CK*0.35)-0.5,fan.vn(xy*3.7-float2(WX,WY)*CK*0.28+5.3)-0.5)*0.05;'
           't*=1.0-patch*0.18-seal*0.35; return normalize(N+float3(t.x,-t.y,0)*(1.0-pud)*(1.0-0.5*lf)+float3(rp,0)*pud);').format(ws=WS)
    rgh = (pro + 'float r=saturate(Texture2DSample(AT,{ws},xy/Tl).g*Rs); r=lerp(r,0.88,saturate(edge*0.8+roadDust)); r=lerp(r,0.8,lf);'
           'r=lerp(r,0.72,patch); r=lerp(r,0.57,seal*0.7); r=lerp(r,0.92,crack*0.6); r=lerp(r,r*0.42,damp); return lerp(r,0.03,pud);').format(ws=WS)
    msk = (pro + 'return saturate((WA-0.5)*2.2+0.5+(m3-0.5)*1.5*saturate(1.0-WA)+(m2-0.5)*0.5*saturate(1.0-WA));')
    for i, (code, prop, t) in enumerate(((col, MP.MP_BASE_COLOR, F3), (nrm, MP.MP_NORMAL, F3), (rgh, MP.MP_ROUGHNESS, F1), (msk, MP.MP_OPACITY_MASK, F1))):
        c = custom(m, HELP + code, names, t, -700, -500 + i * 320, 'alesino road')
        for n, o in objs: mel.connect_material_expressions(o, '', c, n)
        wire(m, c, (('P', wp, ''), ('W', vc, ''), ('WA', vc, 'A'), ('N', vn, '')))
        for k, v in P.items(): mel.connect_material_expressions(v, '', c, k)
        mel.connect_material_property(c, '', prop)
    finish(m)
    log('material M_AL_Road')
    return m


def paint_master(name='M_AL_Paint', weathered=False):
    """flat paint, plastic, metal and lamps: Color, Rough, Metal, Spec, Glow; a little grime and the rain on top"""
    m = new_material(name, MATS)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    col = vector(m, 'Color', (0.8, 0.8, 0.78, 1), -1200, -300)
    P = {'C': col, 'Rg': scalar(m, 'Rough', 0.5, -1200, -200), 'Mt': scalar(m, 'Metal', 0.0, -1200, -120), 'Gr': scalar(m, 'Grime', 0.3, -1200, -40),
         'Gl': scalar(m, 'Glow', 0.0, -1200, 40), 'Wt': scalar(m, 'Wet', 0.6, -1200, 120), 'Wet': mpc(m, 'Wet', -1200, 200)}
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1200, 280)
    wn = node(m, unreal.MaterialExpressionVertexNormalWS, -1200, 360)
    if weathered:
        P.update(weather_parameters(m, -1700, -300))
        P['CX'] = weather_context(m, -2500, 1800)
        P['AX'], P['AY'], P['AZ'], P['O'] = instance_axes(m, -1700, 900)
        P['Sp'], P['St'] = const1(m, 0.0, -1700, 1400), const1(m, 0.15, -1700, 1480)
    ins = ['P', 'N'] + list(P.keys())
    pro = 'float3 p=P*0.01; float n1=fan.fbm(p.xy*1.3+p.z*0.9), n2=fan.vn(float2(p.x+p.y,p.z*0.15)*3.1); float up=saturate(N.z); float wet=saturate(Wet*Wt)*(0.35+0.65*up); float g=saturate(Gr)*saturate(n1*1.4-0.35+n2*0.3*(1-up));'
    if weathered:
        pro = WEATHER['SURFACE_FRAME'] + WEATHER['SURFACE_MASK'] + 'float g=saturate(Gr)*(0.22+0.42*macro);'
    def mk(code, t, x, y):
        c = custom(m, HELP + pro + code, ins, t, x, y)
        wire(m, c, (('P', wp, ''), ('N', wn, '')))
        for k, v in P.items(): mel.connect_material_expressions(v, '', c, k)
        return c
    mel.connect_material_property(mk('float3 c=C.rgb*lerp(1.0,0.72,g);' + (WEATHER['SURFACE_COLOR'] if weathered else 'return c*lerp(1.0,0.8,wet);'), F3, -500, -300), '', MP.MP_BASE_COLOR)
    mel.connect_material_property(mk(('float r=saturate(Rg+g*0.25+fade*0.14); r=lerp(r,0.88,saturate(dust+rust+moss)); return lerp(r,r*0.45+0.03,wet);') if weathered else
                                   'float r=saturate(Rg+g*0.25); return lerp(r,r*0.45+0.03,wet);', F1, -500, -100), '', MP.MP_ROUGHNESS)
    mel.connect_material_property(mk('return Mt*(1.0-g*0.5)' + ('*(1.0-saturate(rust+moss+dust*0.65));' if weathered else ';'), F1, -500, 60), '', MP.MP_METALLIC)
    mel.connect_material_property(mk('return C.rgb*Gl;', F3, -500, 220), '', MP.MP_EMISSIVE_COLOR)
    finish(m)
    log('material', name)
    return m


def glass_material():
    """window glass without translucency: a dark pane that mirrors the sky, lace curtains and a dim room painted
    behind it, a few windows lit warm. UV 0..1 over the pane."""
    m = new_material('M_AL_Glass', MATS)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -1100, -200)
    _, _, _, org = instance_axes(m, -1100, 0)
    tint = vector(m, 'Tint', (0.05, 0.065, 0.08, 1), -1100, -100)
    lit = scalar(m, 'Lit', 0.14, -1100, 500)
    cur = scalar(m, 'Curtains', 1.0, -1100, 580)
    ins = ['UV', 'O', 'K', 'LT', 'CU']
    pro = ('float id=frac(sin(dot(floor(O.xy*0.031),float2(12.9898,78.233)))*43758.5453); float2 q=UV;'
           'float side=min(q.x,1.0-q.x); float fold=0.5+0.5*sin(q.x*70.0+sin(q.y*9.0)*1.5);'
           'float cur=CU*saturate((0.3+0.12*sin(q.y*5.0+id*20.0)-side)*9.0)*(0.55+0.45*fold)*step(0.2,id);'
           'float top=CU*saturate((q.y-0.0)*0+((0.16-q.y)*14.0))*step(0.45,id);'       # a pelmet across the top of some
           'cur=max(cur,top*(0.6+0.4*fold)); float on=step(1.0-LT,frac(id*7.77));')
    def mk(code, t, x, y):
        c = custom(m, pro + code, ins, t, x, y)
        wire(m, c, (('UV', tc, ''), ('O', org, ''), ('K', tint, ''), ('LT', lit, ''), ('CU', cur, '')))
        return c
    mel.connect_material_property(mk('return lerp(K.rgb*(0.5+0.5*q.y),float3(0.56,0.55,0.5),cur*0.75);', F3, -400, -200), '', MP.MP_BASE_COLOR)
    mel.connect_material_property(mk('return lerp(0.06,0.5,cur*0.5);', F1, -400, 0), '', MP.MP_ROUGHNESS)
    mel.connect_material_property(mk('return float3(1.0,0.72,0.38)*on*(0.55-0.35*cur)*(0.6+0.4*q.y);', F3, -400, 160), '', MP.MP_EMISSIVE_COLOR)
    sp = const1(m, 0.95, -400, 320); mel.connect_material_property(sp, '', MP.MP_SPECULAR)
    finish(m)
    log('material M_AL_Glass')
    return m


def poly_material():
    """Greenhouse covering: twin-wall polycarbonate without sorting. It is drawn as a dithered solid (so tunnels
    standing behind one another cost one opaque layer each), milky, ribbed, dirtier toward the ground, lit from
    behind like the thin sheet it is. Params: Opacity, Tint."""
    m = new_material('M_AL_Poly', MATS)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    m.set_editor_property('opacity_mask_clip_value', 0.5)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    try: m.set_editor_property('dither_opacity_mask', True)
    except Exception as e: log('dither', e)
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -1200, -300)
    tx = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -950, -300)
    tx.set_editor_property('parameter_name', 'Sheet'); tx.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    if TEX.get('T_AL_Poly'): tx.set_editor_property('texture', TEX['T_AL_Poly'])
    mel.connect_material_expressions(tc, '', tx, 'UVs')
    op = scalar(m, 'Opacity', 0.62, -1200, 0); tint = vector(m, 'Tint', (0.74, 0.8, 0.8, 1), -1200, 80)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1200, 180)
    _, _, az, org = instance_axes(m, -1200, 300)
    ins = ['T', 'OP', 'K', 'P', 'O', 'AZ']
    pro = 'float sz=max(length(AZ),1e-3); float h=saturate((dot(P-O,AZ/sz)*0.01+sz*0.5)/max(sz,0.1)); float dirt=saturate(T.g*0.8+saturate(1.0-h*3.0)*0.7);'
    def mk(code, t, x, y):
        c = custom(m, pro + code, ins, t, x, y)
        wire(m, c, (('T', tx, ''), ('OP', op, ''), ('K', tint, ''), ('P', wp, ''), ('O', org, ''), ('AZ', az, '')))
        return c
    base = mk('return lerp(K.rgb*T.r,float3(0.32,0.3,0.24),dirt*0.6);', F3, -400, -300)
    mel.connect_material_property(base, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(mk('return saturate(OP+dirt*0.28+(1.0-T.r)*0.25);', F1, -400, -120), '', MP.MP_OPACITY_MASK)
    mel.connect_material_property(mk('return lerp(0.28,0.75,dirt);', F1, -400, 40), '', MP.MP_ROUGHNESS)
    mel.connect_material_property(mk('return K.rgb*0.55*(1.0-dirt*0.6);', F3, -400, 200), '', MP.MP_SUBSURFACE_COLOR)
    finish(m)
    log('material M_AL_Poly')
    return m


def mesh_material():
    """welded wire fence panels: the generated mesh mask on a cube's faces, mapped in the piece's frame"""
    m = new_material('M_AL_Mesh', MATS)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('opacity_mask_clip_value', 0.4)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    tx = texobj(m, 'MeshTex', TEX.get('T_AL_Mesh'), -1300, -300)
    col = vector(m, 'Color', (0.12, 0.3, 0.16, 1), -1300, -180)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1300, -80)
    wn = node(m, unreal.MaterialExpressionVertexNormalWS, -1300, 0)
    ax, ay, az, org = instance_axes(m, -1300, 120)
    ins = ['TX', 'P', 'N', 'AX', 'AY', 'AZ']
    a = custom(m, 'float3 uy=normalize(AY), uz=normalize(AZ), ux=normalize(AX); float2 uv=float2(dot(P,uy),-dot(P,uz))*0.01; float face=abs(dot(normalize(N),ux));'
               'return Texture2DSample(TX,TXSampler,float2(uv.x/0.25,uv.y/1.0)).a*step(0.5,face);', ins, F1, -500, -200)
    mel.connect_material_expressions(tx, '', a, 'TX')
    wire(m, a, (('P', wp, ''), ('N', wn, ''), ('AX', ax, ''), ('AY', ay, ''), ('AZ', az, '')))
    mel.connect_material_property(a, '', MP.MP_OPACITY_MASK)
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    r = const1(m, 0.45, -500, 0); mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    mt = const1(m, 0.6, -500, 80); mel.connect_material_property(mt, '', MP.MP_METALLIC)
    finish(m)
    log('material M_AL_Mesh')


def water_material():
    """the rain-filled pit: opaque dark water that mirrors the sky, wind ripples that grow with the gusts"""
    m = new_material('M_AL_Water', MATS)
    m.set_editor_property('tangent_space_normal', False)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1000, 0)
    ck = mpc(m, 'Clock', -1000, 100); wx = mpc(m, 'WindX', -1000, 180); wy = mpc(m, 'WindY', -1000, 260); wb = mpc(m, 'WindBase', -1000, 340); ga = mpc(m, 'GustA0', -1000, 420)
    n = custom(m, HELP + 'float2 xy=P.xy*0.01; float2 d=float2(WX,WY); float k=0.03+0.06*saturate(WB+GA*0.5);'
               'float2 r=float2(fan.vn(xy*2.3+d*CK*0.5)-0.5,fan.vn(xy*2.9-d*CK*0.4+5.3)-0.5)+float2(fan.vn(xy*6.1+d*CK*0.9)-0.5,fan.vn(xy*5.3+d*CK*0.7+2.1)-0.5)*0.5;'
               'return normalize(float3(r*k*2.0,1));', ['P', 'CK', 'WX', 'WY', 'WB', 'GA'], F3, -400, 0)
    wire(m, n, (('P', wp, ''), ('CK', ck, ''), ('WX', wx, ''), ('WY', wy, ''), ('WB', wb, ''), ('GA', ga, '')))
    mel.connect_material_property(n, '', MP.MP_NORMAL)
    c = const3(m, (0.018, 0.02, 0.016), -400, -200); mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    r = const1(m, 0.03, -400, 200); mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    sp = const1(m, 0.7, -400, 280); mel.connect_material_property(sp, '', MP.MP_SPECULAR)
    finish(m)
    log('material M_AL_Water')


# ------------------------------------------------------------------ instances
def inst(name, parent, scalars=None, vectors=None, textures=None):
    path = MATS + '/' + name
    family = WEATHER['INSTANCE_PROFILES'].get(name)
    if WEATHER_ONLY and not family and name not in WEATHER['ROAD_PROFILES']:
        return eal.load_asset(path)
    scalars = dict(scalars or {})
    if family:
        scalars.update(WEATHER['PROFILES'][family])
        # Keep bark, foliage, cars, glass and lamps on their unchanged cheap masters.
        if parent and parent.get_name() == 'M_AL_Paint': parent = eal.load_asset(MATS + '/M_AL_PaintWeathered')
        if parent and parent.get_name() == 'M_AL_UV': parent = eal.load_asset(MATS + '/M_AL_UVWeathered')
        if parent and parent.get_name() == 'M_AL_Kit':
            parent = eal.load_asset(MATS + ('/M_AL_UVWeathered' if name in WEATHER['METRIC_UV_INSTANCES'] else '/M_AL_KitWeathered'))
    scalars.update(WEATHER['ROAD_PROFILES'].get(name, {}))
    if not parent: raise RuntimeError('Missing parent for ' + path)
    mi = eal.load_asset(path) if eal.does_asset_exist(path) else \
        tools.create_asset(name, MATS, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent)
    for k, v in (textures or {}).items():
        if v: mel.set_material_instance_texture_parameter_value(mi, k, v)
    for k, v in (scalars or {}).items(): mel.set_material_instance_scalar_parameter_value(mi, k, v)
    for k, v in (vectors or {}).items(): mel.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(v[0], v[1], v[2], v[3] if len(v) > 3 else 1.0))
    eal.save_asset(path)
    SAVED_ASSETS.add(path)
    return mi


def surf(name, parent, tid, tile=2.0, tint=(1, 1, 1), **kw):
    t = TEX.get(tid, {})
    metric_uv = WEATHER['METRIC_UV_INSTANCES'].get(name)
    is_uv = metric_uv is not None or (parent and parent.get_name().startswith('M_AL_UV'))
    sc = {} if is_uv else {'Tile': tile}
    names = {'desat': 'Desat', 'bright': 'Bright', 'flat': 'Flat', 'metal': 'Metal', 'rough': 'RoughScale', 'rough_add': 'RoughAdd', 'wet': 'Wet', 'splash': 'Splash',
             'stain': 'Stain', 'turn': 'Turn', 'patch': 'Patch', 'leaves': 'Leaves', 'puddles': 'Puddles', 'normal': 'NormalScale'}
    for k, v in kw.items(): sc[names[k]] = v
    vc = {'Tint': tint}
    if is_uv:
        repeat = 1.0 / metric_uv if metric_uv is not None else tile
        vc['TileUV'] = (repeat, repeat, 0, 0)
    return inst(name, parent, sc, vc, {'BaseTex': t.get('color'), 'NormalTex': t.get('normal'), 'ARMTex': t.get('arm')})


def paint(name, parent, color, rough=0.5, metal=0.0, grime=0.3, glow=0.0, wet=0.6):
    return inst(name, parent, {'Rough': rough, 'Metal': metal, 'Grime': grime, 'Glow': glow, 'Wet': wet}, {'Color': color})


ROOFS = [(0.10, 0.36, 0.44), (0.36, 0.07, 0.08), (0.27, 0.17, 0.11), (0.13, 0.09, 0.08), (0.42, 0.5, 0.6), (0.5, 0.52, 0.52), (0.2, 0.32, 0.14), (0.66, 0.22, 0.09),
         (0.74, 0.76, 0.77), (0.17, 0.18, 0.2)]


def instances(kit, uv, uvw, road, pnt, glass):
    # ---- walls
    surf('MI_AL_BrickRed', kit, 'red_bricks_04', 1.9, (0.95, 0.8, 0.74), splash=0.5, stain=0.35)
    surf('MI_AL_BrickYellow', kit, 'yellow_brick', 1.6, (1.05, 0.98, 0.84), splash=0.45, stain=0.3, bright=1.05)
    surf('MI_AL_SidingCream', kit, 'white_planks_clean', 1.5, (1.0, 0.95, 0.82), turn=1.0, splash=0.5, stain=0.4, bright=1.08)
    surf('MI_AL_SidingWhite', kit, 'white_planks_clean', 1.5, (1.02, 1.02, 1.0), turn=1.0, splash=0.5, stain=0.4, bright=1.12)
    surf('MI_AL_PlasterWhite', kit, 'grey_plaster', 3.2, (1.12, 1.1, 1.04), desat=0.85, bright=1.5, flat=0.5, splash=0.55, stain=0.5)
    surf('MI_AL_PlasterGrey', kit, 'grey_plaster', 3.2, (0.86, 0.86, 0.84), desat=0.7, bright=1.0, splash=0.5, stain=0.55)
    surf('MI_AL_Logs', kit, 'beam_wall_01', 2.2, (0.82, 0.62, 0.46), desat=0.35, splash=0.5, stain=0.3)
    surf('MI_AL_PlanksOld', kit, 'weathered_plank_siding', 2.0, (0.9, 0.8, 0.66), splash=0.5, stain=0.4)
    surf('MI_AL_PlanksGreen', kit, 'green_rough_planks', 1.8, (0.9, 0.95, 0.84), splash=0.5, stain=0.35)
    surf('MI_AL_PlanksBlue', kit, 'blue_painted_planks', 1.8, (0.9, 0.96, 1.0), splash=0.5, stain=0.35)
    surf('MI_AL_PlanksBrown', kit, 'weathered_brown_planks', 2.0, (0.86, 0.78, 0.7), turn=1.0, splash=0.4, stain=0.3)
    surf('MI_AL_PlanksFence', kit, 'weathered_brown_planks', 2.0, (0.7, 0.66, 0.6), turn=1.0, desat=0.4, splash=0.6, stain=0.3)
    surf('MI_AL_SheetWall', kit, 'corrugated_iron_02', 1.6, (0.62, 0.66, 0.7), desat=0.6, metal=0.5, splash=0.5, stain=0.5)
    surf('MI_AL_SheetFence', kit, 'box_profile_metal_sheet', 1.4, (0.34, 0.22, 0.16), desat=1.0, metal=0.35, splash=0.55, stain=0.35, bright=1.6)
    surf('MI_AL_Inner', kit, 'grey_plaster', 3.0, (0.95, 0.9, 0.78), desat=0.9, bright=1.25, flat=0.7, wet=0.0, stain=0.0)
    surf('MI_AL_Floor', kit, 'weathered_brown_planks', 1.6, (0.8, 0.66, 0.5), wet=0.0, stain=0.0)
    surf('MI_AL_Plinth', kit, 'grey_plaster', 2.6, (0.6, 0.6, 0.58), desat=0.8, splash=0.7, stain=0.5)
    surf('MI_AL_Concrete', kit, 'concrete_pavement_02', 2.0, (0.84, 0.84, 0.82), splash=0.3, stain=0.3)
    surf('MI_AL_PoleConcrete', kit, 'grey_plaster', 1.8, (0.78, 0.78, 0.76), desat=0.9, bright=1.1, splash=0.4, stain=0.6)
    # Brick water-tower shaft, chalky repair plaster, repainted blue-green tank and ironwork.
    surf('MI_AL_TowerBrick', kit, 'red_bricks_04', 1.9, (0.84, 0.69, 0.60), splash=0.65, stain=0.55, wet=0.55)
    surf('MI_AL_TowerPlaster', kit, 'grey_plaster', 3.2, (0.80, 0.79, 0.70), desat=0.8, bright=1.1, splash=0.6, stain=0.5)
    # ---- roofs: profiled steel in the picture's colours, old slate, shingles, bitumen
    for i, c in enumerate(ROOFS):
        if i in (2, 3): surf('MI_AL_Roof%d' % i, kit, 'grey_roof_01', 1.6, tuple(v * 2.6 for v in c), desat=1.0, rough=0.9, wet=0.9, stain=0.0)
        elif i == 5: surf('MI_AL_Roof%d' % i, kit, 'asbestos_sheet_02', 1.75, (0.92, 0.94, 0.9), turn=1.0, wet=0.8, stain=0.0)
        elif i == 9: surf('MI_AL_Roof%d' % i, kit, 'bitumen', 2.4, (0.8, 0.8, 0.84), wet=0.9, stain=0.0)
        elif i == 8: surf('MI_AL_Roof%d' % i, kit, 'corrugated_iron_02', 1.5, (0.86, 0.88, 0.9), desat=0.5, metal=0.6, turn=1.0, wet=0.8, stain=0.0, bright=1.2)
        else: surf('MI_AL_Roof%d' % i, kit, 'box_profile_metal_sheet', 1.15, tuple(v * 2.3 for v in c), desat=1.0, metal=0.35, rough=0.8, turn=1.0, wet=0.9, stain=0.0, bright=1.25)
    # ---- trim, doors, metal
    paint('MI_AL_TrimWhite', pnt, (0.86, 0.87, 0.85), 0.35, 0.0, 0.25)
    paint('MI_AL_TrimWood', pnt, (0.8, 0.8, 0.76), 0.6, 0.0, 0.45)
    paint('MI_AL_TrimBlue', pnt, (0.1, 0.24, 0.42), 0.55, 0.0, 0.45)
    paint('MI_AL_TrimGreen', pnt, (0.12, 0.26, 0.14), 0.55, 0.0, 0.45)
    paint('MI_AL_TrimBrown', pnt, (0.24, 0.13, 0.08), 0.55, 0.0, 0.4)
    paint('MI_AL_Soffit', pnt, (0.82, 0.82, 0.8), 0.6, 0.0, 0.3, wet=0.0)
    paint('MI_AL_Fascia', pnt, (0.82, 0.82, 0.8), 0.5, 0.0, 0.4)
    paint('MI_AL_FasciaBrown', pnt, (0.2, 0.13, 0.09), 0.5, 0.0, 0.4)
    paint('MI_AL_Door', pnt, (0.2, 0.11, 0.07), 0.4, 0.1, 0.3)
    paint('MI_AL_DoorWood', pnt, (0.26, 0.17, 0.1), 0.65, 0.0, 0.5)
    paint('MI_AL_DoorGate', pnt, (0.55, 0.57, 0.58), 0.45, 0.4, 0.4)
    paint('MI_AL_Metal', pnt, (0.56, 0.58, 0.6), 0.35, 0.85, 0.35)
    paint('MI_AL_Iron', pnt, (0.03, 0.03, 0.035), 0.5, 0.6, 0.3)
    paint('MI_AL_PostSteel', pnt, (0.16, 0.17, 0.18), 0.5, 0.6, 0.4)
    paint('MI_AL_Lamp', pnt, (1.0, 0.92, 0.75), 0.3, 0.0, 0.0, glow=6.0, wet=0.0)
    paint('MI_AL_Insulator', pnt, (0.85, 0.85, 0.8), 0.2, 0.0, 0.2)
    paint('MI_AL_Wire', pnt, (0.02, 0.02, 0.02), 0.6, 0.2, 0.0, wet=0.0)
    paint('MI_AL_BarrierRed', pnt, (0.62, 0.07, 0.05), 0.45, 0.1, 0.4)
    paint('MI_AL_TowerTank', pnt, (0.16, 0.29, 0.265), 0.64, 0.62, 0.45, wet=0.65)
    paint('MI_AL_TowerIron', pnt, (0.075, 0.085, 0.078), 0.66, 0.65, 0.45)
    inst('MI_AL_Glass', glass, {'Lit': 0.14, 'Curtains': 1.0})
    inst('MI_AL_GlassPlain', glass, {'Lit': 0.0, 'Curtains': 0.0})
    # ---- the church
    surf('MI_AL_ChurchBrick', kit, 'red_brick_03', 1.35, (1.32, 0.92, 0.74), splash=0.3, stain=0.15, bright=1.12, wet=0.5)
    paint('MI_AL_ChurchWhite', pnt, (0.86, 0.85, 0.8), 0.6, 0.0, 0.3)
    surf('MI_AL_ChurchBlue', uv, 'box_profile_metal_sheet', 1.0, (0.035, 0.12, 0.62), desat=1.0, metal=0.5, rough=0.62, wet=0.9, bright=2.3, normal=0.8)
    inst('MI_AL_Gold', uv, {'Desat': 0.0, 'Bright': 1.0, 'Metal': 1.0, 'RoughScale': 0.0, 'RoughAdd': 0.24, 'Wet': 0.3, 'NormalScale': 1.0}, {'Tint': (1.0, 0.72, 0.26), 'TileUV': (1.0, 1.0, 0, 0)},
         {'BaseTex': TEX.get('T_AL_GoldScale'), 'NormalTex': TEX.get('T_AL_GoldScaleN'), 'ARMTex': TEX.get('grey_plaster', {}).get('arm')})
    inst('MI_AL_ChurchGlass', glass, {'Lit': 0.04, 'Curtains': 0.0}, {'Tint': (0.05, 0.07, 0.1)})
    paint('MI_AL_ChurchIron', pnt, (0.02, 0.02, 0.022), 0.45, 0.7, 0.2)
    surf('MI_AL_ChurchStone', kit, 'concrete_pavement_02', 1.6, (0.92, 0.88, 0.8), splash=0.5, stain=0.3)
    paint('MI_AL_ChurchDoor', pnt, (0.16, 0.085, 0.05), 0.4, 0.2, 0.25)
    paint('MI_AL_ChurchSmoke', pnt, (0.035, 0.035, 0.04), 0.18, 0.2, 0.3)
    surf('MI_AL_ChurchInner', kit, 'grey_plaster', 3.0, (0.98, 0.94, 0.84), desat=0.9, bright=1.3, flat=0.7, wet=0.0, stain=0.0)
    paint('MI_AL_Clay', pnt, (0.5, 0.22, 0.12), 0.8, 0.0, 0.4)
    # ---- cars
    for i, c in enumerate(((0.45, 0.03, 0.025), (0.03, 0.09, 0.28), (0.72, 0.73, 0.72), (0.55, 0.42, 0.06), (0.025, 0.026, 0.03), (0.3, 0.32, 0.34), (0.05, 0.16, 0.08))):
        paint('MI_AL_CarPaint%d' % i, pnt, c, 0.3, 0.35, 0.45)
    paint('MI_AL_CarGlass', pnt, (0.02, 0.028, 0.035), 0.06, 0.6, 0.35)
    paint('MI_AL_Tyre', pnt, (0.015, 0.015, 0.016), 0.85, 0.0, 0.6)
    paint('MI_AL_Hub', pnt, (0.5, 0.52, 0.54), 0.3, 0.9, 0.45)
    paint('MI_AL_Plastic', pnt, (0.03, 0.032, 0.035), 0.55, 0.0, 0.5)
    paint('MI_AL_HeadLamp', pnt, (0.85, 0.88, 0.9), 0.1, 0.4, 0.2, glow=0.25)
    paint('MI_AL_TailLamp', pnt, (0.4, 0.02, 0.015), 0.15, 0.2, 0.2, glow=0.12)
    paint('MI_AL_Dark', pnt, (0.008, 0.008, 0.009), 0.9, 0.0, 0.0, wet=0.0)
    paint('MI_AL_Plate', pnt, (0.8, 0.8, 0.78), 0.4, 0.0, 0.4)
    # ---- ground strips
    surf('MI_AL_Asphalt', road, 'asphalt_04', 3.2, (0.62, 0.62, 0.64), patch=0.6, leaves=0.55, puddles=0.7, bright=0.95)
    surf('MI_AL_PathConcrete', road, 'concrete_pavement_02', 2.0, (0.88, 0.87, 0.84), patch=0.0, leaves=0.7, puddles=0.45)
    surf('MI_AL_Gravel', road, 'gravel_road', 2.4, (0.7, 0.68, 0.64), desat=0.65, patch=0.0, leaves=0.6, puddles=0.6)
    surf('MI_AL_DirtLane', road, 'muddy_tracks', 2.6, (0.62, 0.56, 0.5), patch=0.0, leaves=0.6, puddles=0.95)
    surf('MI_AL_Bed', road, 'farm_soil', 2.2, (0.56, 0.48, 0.42), patch=0.0, leaves=0.35, puddles=0.5)
    surf('MI_AL_Sand', road, 'withered_grass', 2.6, (1.05, 0.96, 0.78), desat=0.3, patch=0.0, leaves=0.3, puddles=0.4)
    # ---- wood, bark, straw
    surf('MI_AL_BarkBrown', uv, 'bark_brown_02', 1.0, (0.78, 0.7, 0.62), desat=0.25, wet=0.5)
    surf('MI_AL_BarkOak', uv, 'bark_willow_02', 1.0, (0.62, 0.56, 0.5), desat=0.3, wet=0.5)
    inst('MI_AL_BarkBirch', uv, {'Wet': 0.4, 'RoughAdd': 0.0, 'RoughScale': 1.0}, {'Tint': (1.0, 1.0, 1.0)},
         {'BaseTex': TEX.get('T_AL_BirchBark'), 'NormalTex': TEX.get('T_AL_BirchBarkN'), 'ARMTex': TEX.get('bark_brown_02', {}).get('arm')})
    surf('MI_AL_BarkBrownW', uvw, 'bark_brown_02', 1.0, (0.74, 0.66, 0.58), desat=0.25, wet=0.5)
    surf('MI_AL_BarkOakW', uvw, 'bark_willow_02', 1.0, (0.6, 0.54, 0.48), desat=0.3, wet=0.5)
    inst('MI_AL_BarkBirchW', uvw, {'Wet': 0.4}, {'Tint': (0.8, 0.76, 0.72)},
         {'BaseTex': TEX.get('bark_brown_02', {}).get('color'), 'NormalTex': TEX.get('bark_brown_02', {}).get('normal'), 'ARMTex': TEX.get('bark_brown_02', {}).get('arm')})
    surf('MI_AL_Char', uv, 'bark_willow_02', 1.0, (0.05, 0.045, 0.04), desat=1.0, wet=0.2)
    surf('MI_AL_Hay', kit, 'thatch_roof_angled', 1.2, (1.25, 1.05, 0.62), splash=0.3, stain=0.0)
    surf('MI_AL_WoodPost', kit, 'weathered_brown_planks', 1.4, (0.7, 0.62, 0.54), splash=0.6, stain=0.3)
    surf('MI_AL_EndGrain', kit, 'weathered_brown_planks', 0.6, (1.2, 1.0, 0.72), bright=1.3, stain=0.0)
    surf('MI_AL_Soil', kit, 'farm_soil', 1.8, (0.56, 0.48, 0.42), stain=0.0)
    log('instances done')


def step(name, fn):
    try: return fn()
    except Exception:
        log('FAILED', name, traceback.format_exc())
        if WEATHER_ONLY: raise


MATERIALS_ONLY = os.environ.get('ALESINO_STEPS', '') == 'materials'
ADD_ONLY = os.environ.get('ALESINO_STEPS', '') == 'add'
step('textures', load_textures if MATERIALS_ONLY or WEATHER_ONLY else (lambda: import_textures(True)) if ADD_ONLY else import_textures)
if WEATHER_ONLY:
    MPC = eal.load_asset(MATS + '/MPC_Autumn')
    if not MPC: raise RuntimeError('Weathering requires the imported Alesino parameter collection')
    # Check dependencies before rebuilding any package; do not author with fallback textures.
    for tid in WEATHER['TEXTURE_SETS']:
        if any(not TEX.get(tid, {}).get(slot) for slot in ('color', 'normal', 'arm')):
            raise RuntimeError('Weathering requires the existing texture set: ' + tid)
    for name in ('M_AL_Kit', 'M_AL_UV', 'M_AL_UVWind', 'M_AL_Paint', 'M_AL_Glass'):
        if not eal.does_asset_exist(MATS + '/' + name): raise RuntimeError('Weathering requires ' + name)
else:
    step('collection', collection)
kit = eal.load_asset(MATS + '/M_AL_Kit') if WEATHER_ONLY else step('kit', kit_master)
step('weathered kit', lambda: kit_master('M_AL_KitWeathered', weathered=True))
uvm = eal.load_asset(MATS + '/M_AL_UV') if WEATHER_ONLY else step('uv', uv_master)
uvw = eal.load_asset(MATS + '/M_AL_UVWind') if WEATHER_ONLY else step('uvwind', lambda: uv_master('M_AL_UVWind', True))
step('weathered uv', lambda: uv_master('M_AL_UVWeathered', weathered=True))
road = step('road', road_master)
pnt = eal.load_asset(MATS + '/M_AL_Paint') if WEATHER_ONLY else step('paint', paint_master)
step('weathered paint', lambda: paint_master('M_AL_PaintWeathered', weathered=True))
gls = eal.load_asset(MATS + '/M_AL_Glass') if WEATHER_ONLY else step('glass', glass_material)
if not WEATHER_ONLY:
    step('poly', poly_material)
    step('mesh', mesh_material)
    step('water', water_material)
    step('foliage', foliage_material)
    step('litter', lambda: card_material('M_AL_Litter', 'T_AL_LeafLitter', 'T_AL_LeafLitterN', False))
    step('leaf', leaf_particle_material)
    step('grass', grass_material)
    step('terrain', terrain_material)
if kit and uvm and uvw and road and pnt and gls: step('instances', lambda: instances(kit, uvm, uvw, road, pnt, gls))
elif WEATHER_ONLY: raise RuntimeError('Weathering requires the existing Alesino UV, wind, paint and glass masters')
WEATHER['write_manifest'](PROJ, SAVED_ASSETS, os.path.join(OUT, 'weathering.json'))
log('weathering recipe', WEATHER['VERSION'], 'saved packages', len(SAVED_ASSETS), 'mode', 'weathering' if WEATHER_ONLY else 'full')
with open(os.path.join(OUT, 'report.json'), 'w') as f:
    json.dump({'log': LOG}, f, indent=1)
unreal.log('ALESINO: done')
