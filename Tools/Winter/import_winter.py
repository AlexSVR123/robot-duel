"""Frostpeak Pass asset import (run headless):
  UnrealEditor-Cmd.exe RobotDuel.uproject -run=pythonscript -script="<this file>"
Reads the CC0 downloads in Saved/WinterDownloads (Tools/Winter/download_winter.py) and the generated conifers in
Saved/WinterGenerated (Tools/Winter/make_conifer.py), imports them into /Game/Winter and builds the winter
materials. Fresh snow, the storm and the wind reach every material through one parameter collection
(MPC_Frost: Fresh, Storm, WindX, WindY, WindK), which ARobotWeather drives.
WINTER_STEPS=materials rebuilds only the materials from what an earlier run imported."""
import json, os, traceback
import unreal

PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
_src = open(os.path.join(PROJ, 'Tools/Tropical/import_tropical.py'), encoding='utf-8').read()
exec(compile(_src[:_src.index('MATERIALS_ONLY =')], '<tropical-helpers>', 'exec'))

ROOT = '/Game/Winter'
MATS = ROOT + '/Materials'
DL = os.path.join(PROJ, 'Saved', 'WinterDownloads')
GEN = os.path.join(PROJ, 'Saved', 'WinterGenerated')
OUT = os.path.join(PROJ, 'Saved', 'WinterImport')
os.makedirs(OUT, exist_ok=True)
TEX = {}
LOG = []
REPORT = {}


def log(*a):
    s = ' '.join(str(x) for x in a)
    LOG.append(s)
    unreal.log('WINTER: ' + s)


TEXTURES = ['snow_02', 'snow_04', 'snow_field_aerial', 'asphalt_snow', 'rock_face_03', 'cliff_side', 'rock_wall_08',
            'rocky_terrain_02', 'pine_bark', 'corrugated_iron_02', 'worn_corrugated_iron', 'rusty_metal_sheet',
            'green_metal_rust', 'blue_metal_plate', 'factory_wall', 'concrete_wall_008', 'weathered_planks',
            'rusty_metal_grid', 'metal_plate']
MODELS = ['rock_face_01', 'rock_face_02', 'rock_07', 'rock_09', 'stone_01', 'mountainside', 'boulder_01',
          'dead_tree_trunk', 'tree_stump_01', 'tree_stump_02',
          'modular_pipes', 'modular_electricity_poles', 'modular_fire_escape', 'rollershutter_door', 'Barrel_01',
          'propane_tank', 'industrial_storage_cart', 'concrete_road_barrier_02', 'security_light', 'utility_box_02',
          'old_tyre', 'modular_chainlink_fence']
ROCKS = ('rock', 'stone', 'mountainside', 'boulder')
CONIFERS = ['spruce_a', 'spruce_b', 'spruce_c', 'spruce_y', 'spruce_far', 'pine_a', 'pine_b', 'snag']


def import_textures():
    for tid in TEXTURES:
        d = os.path.join(DL, 'textures', tid)
        dest = ROOT + '/Textures/' + tid
        out = {}
        for slot, fn in (('color', tid + '_diff_2k.jpg'), ('normal', tid + '_nor_dx_2k.jpg'), ('arm', tid + '_arm_2k.jpg')):
            full = os.path.join(d, fn)
            if not os.path.exists(full): log('missing', full); continue
            name = 'T_' + tid + '_' + slot
            if import_files([full], dest, name):
                out[slot] = tex(dest + '/' + name, 'color' if slot == 'color' else 'normal' if slot == 'normal' else 'mask')
        TEX[tid] = out
        log('textures', tid, sorted(out.keys()))
    if import_files([os.path.join(GEN, 'T_FP_Twig.png')], ROOT + '/Textures/conifer', 'T_FP_Twig'):
        TEX['twig'] = {'color': tex(ROOT + '/Textures/conifer/T_FP_Twig', 'color')}


def load_textures():
    for p in eal.list_assets(ROOT + '/Textures', recursive=True):
        n = p.split('.')[-1]
        for slot in ('color', 'normal', 'arm'):
            if n.startswith('T_') and n.endswith('_' + slot):
                TEX.setdefault(n[2:-len(slot) - 1], {})[slot] = eal.load_asset(p)
        if n == 'T_FP_Twig': TEX['twig'] = {'color': eal.load_asset(p)}


def setup(sm, solid, nanite):
    """the editor subsystem is not there in a commandlet: set the properties directly"""
    try:
        if nanite:
            ns = sm.get_editor_property('nanite_settings')
            ns.set_editor_property('enabled', True)
            try: ns.set_editor_property('preserve_area', True)
            except Exception: pass
            sm.set_editor_property('nanite_settings', ns)
        if solid:
            bs = sm.get_editor_property('body_setup')
            if bs: bs.set_editor_property('collision_trace_flag', unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        sm.modify(); sm.post_edit_change()
        eal.save_asset(sm.get_path_name().split('.')[0])
    except Exception as e:
        log('setup failed', sm.get_name(), e)


def info(sm):
    b = sm.get_bounds()
    return {'name': sm.get_name(), 'path': sm.get_path_name(), 'origin': [b.origin.x, b.origin.y, b.origin.z],
            'extent': [b.box_extent.x, b.box_extent.y, b.box_extent.z]}


def import_models():
    for mid in MODELS:
        d = os.path.join(DL, 'models', mid)
        g = [f for f in os.listdir(d) if f.endswith('.gltf')] if os.path.isdir(d) else []
        if not g: log('missing model', mid); continue
        dest = ROOT + '/Meshes/' + mid
        if eal.does_directory_exist(dest): eal.delete_directory(dest)
        import_files([os.path.join(d, g[0])], dest)
        meshes = []
        for p in eal.list_assets(dest, recursive=True):
            a = eal.load_asset(p)
            if isinstance(a, unreal.StaticMesh):
                setup(a, True, any(s in mid for s in ROCKS))
                meshes.append(info(a))
        REPORT[mid] = meshes
        log('model', mid, len(meshes), 'meshes')


def import_conifers():
    dest = ROOT + '/Meshes/conifer'
    for v in CONIFERS:
        for part in ('trunk', 'needles', 'snow'):
            f = os.path.join(GEN, 'conifer_%s_%s.obj' % (v, part))
            if not os.path.exists(f):
                old = dest + '/SM_FP_%s_%s' % (v, part)
                if eal.does_asset_exist(old): eal.delete_asset(old)
                continue
            name = 'SM_FP_%s_%s' % (v, part)
            import_files([f], dest, name)
            a = eal.load_asset(dest + '/' + name)
            if isinstance(a, unreal.StaticMesh):
                setup(a, part == 'trunk', False)
                REPORT.setdefault('conifer', []).append(info(a))
    log('conifers', len(REPORT.get('conifer', [])))


# ------------------------------------------------------------------ the weather's parameter collection

MPC = None


def collection():
    global MPC
    path = MATS + '/MPC_Frost'
    MPC = eal.load_asset(path) if eal.does_asset_exist(path) else \
        tools.create_asset('MPC_Frost', MATS, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    have = [str(p.get_editor_property('parameter_name')) for p in MPC.get_editor_property('scalar_parameters')]
    ps = list(MPC.get_editor_property('scalar_parameters'))
    for n, v in (('Fresh', 0.0), ('Storm', 0.0), ('WindX', 0.8), ('WindY', 0.6), ('WindK', 0.1)):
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


HELP = ('struct FPN{ float h2(float2 p){return frac(sin(dot(p,float2(127.1,311.7)))*43758.5453);} '
        'float vn(float2 p){float2 i=floor(p),f=frac(p);f=f*f*(3-2*f);'
        'return lerp(lerp(h2(i),h2(i+float2(1,0)),f.x),lerp(h2(i+float2(0,1)),h2(i+1),f.x),f.y);} '
        'float fbm(float2 p){return vn(p)*.55+vn(p*2.13+3.1)*.3+vn(p*4.7+7.7)*.15;} '
        'float vor(float2 p){float2 i=floor(p),f=frac(p);float d1=8,d2=8;for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){float2 g=float2(x,y);float2 o=float2(h2(i+g),h2(i+g+17.3));float2 r=g+o-f;float d=dot(r,r);if(d<d1){d2=d1;d1=d;}else if(d<d2){d2=d;}}return sqrt(d2)-sqrt(d1);} '
        'float crack(float2 p){return saturate(1-vor(p)*16);} }; FPN fpn; ')
WS = 'View.MaterialTextureBilinearWrapedSampler'


def wire(m, c, pairs):
    for nm, nd, pin in pairs: mel.connect_material_expressions(nd, pin, c, nm)


# ------------------------------------------------------------------ terrain

def terrain_material():
    """The pass's ground. Vertex colour: R wind-packed snow (0 = powder), G bare rock, B ice, A trodden track.
    UV1: x = shelter (no fresh snow), y = lee drift (more fresh snow). Rock is projected from the sides on steep
    ground (no stretching). Fresh snow (MPC Fresh) covers rock by slope, fills tracks, dusts the ice in streaks."""
    m = new_material('M_FP_Terrain', MATS)
    m.set_editor_property('tangent_space_normal', False)
    objs = []
    y = -900
    for key, tid, slot in (('SnC', 'snow_02', 'color'), ('SnN', 'snow_02', 'normal'), ('SmC', 'snow_field_aerial', 'color'),
                           ('RkC', 'cliff_side', 'color'), ('RkN', 'cliff_side', 'normal'), ('ScC', 'rocky_terrain_02', 'color')):
        objs.append((key, texobj(m, key, TEX.get(tid, {}).get(slot), -1700, y))); y += 130
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1700, y)
    vc = node(m, unreal.MaterialExpressionVertexColor, -1700, y + 120)
    vn = node(m, unreal.MaterialExpressionVertexNormalWS, -1700, y + 240)
    t1 = node(m, unreal.MaterialExpressionTextureCoordinate, -1700, y + 360)
    t1.set_editor_property('coordinate_index', 1)
    fr = mpc(m, 'Fresh', -1700, y + 480); wx = mpc(m, 'WindX', -1700, y + 560); wy = mpc(m, 'WindY', -1700, y + 640)
    names = [k for k, _ in objs] + ['P', 'W', 'WA', 'N', 'U1', 'Fresh', 'WX', 'WY']
    pro = ('float2 xy=P.xy*0.01; float m1=fpn.fbm(xy*0.035), m2=fpn.vn(xy*0.31+3.1), m3=fpn.vn(xy*2.7);'
           'float sh=saturate(U1.x), lee=saturate(U1.y); float fr=Fresh*(1-sh);'
           'float steep=saturate((0.82-N.z)*3.2);'
           # rock from the sides: two projections weighted by the normal
           'float2 bw=pow(abs(N.xy),3)+1e-4; bw/=(bw.x+bw.y); float3 pm=P*0.01;'
           'float3 rc=Texture2DSample(RkC,{ws},pm.yz/15.0).rgb*bw.x+Texture2DSample(RkC,{ws},pm.xz/15.0).rgb*bw.y;'
           'float3 rt=Texture2DSample(RkC,{ws},xy/11.0).rgb; rc=lerp(rt,rc,steep);'
           'float3 rc2=Texture2DSample(RkC,{ws},pm.yz/53.0).rgb*bw.x+Texture2DSample(RkC,{ws},pm.xz/53.0).rgb*bw.y; rc=lerp(rc,lerp(rt,rc2,steep),0.5);'
           # vertical fracture stains and weathering: the faces are not one tone
           'float frac1=fpn.fbm(float2(dot(pm.xy,float2(0.21,0.17)),pm.z*0.03)); rc*=lerp(0.72,1.12,frac1);'
           'float rl=dot(rc,float3(.3,.59,.11));'
           # how much rock still shows: fresh snow takes the ledges and crevices first, steep faces last
           'float cov=saturate((N.z-(0.97-0.42*fr-0.2*lee*fr))*5.0+(m2-0.5)*0.9+(0.45-rl)*1.2*fr);'
           'float rock=saturate(W.g*1.25-0.05)*(1-cov*saturate(fr*3+0.15));'
           'float ice=W.b*(1-rock); float trk=WA*(1-0.8*fr)*(1-rock);').format(ws=WS)
    col = (pro +
           'float3 sc=lerp(Texture2DSample(SnC,{ws},xy/3.1).rgb,Texture2DSample(SmC,{ws},xy/47.0).rgb,0.5);'
           'float sl=dot(sc,float3(.3,.59,.11)); float3 snow=lerp(float3(0.80,0.86,0.95),float3(0.95,0.97,1.0),saturate(sl*1.25+0.05));'
           # wind-packed crust: greyer, bluer, in long streaks; powder after a storm: clean white
           'float pk=saturate(W.r*(0.7+0.6*m1))*(1-fr*0.85);'
           'snow=lerp(snow,snow*float3(0.80,0.87,0.98),pk); snow*=lerp(0.93,1.04,m1);'
           'float3 scree=Texture2DSample(ScC,{ws},xy/4.3).rgb;'
           'float3 rk=lerp(dot(rc,float3(.3,.59,.11)).xxx,rc,0.1)*float3(0.56,0.6,0.7)*lerp(0.7,1.15,m1)*lerp(0.85,1.1,m2);'
           'float3 dirt=lerp(snow*float3(0.82,0.81,0.8),lerp(dot(scree,float3(.3,.59,.11)).xxx,scree,0.3)*float3(0.72,0.72,0.76),saturate(trk*1.2-0.6+m3*0.3)*0.7);'
           # glacier ice: deep turquoise with pale fracture planes and trapped air
           'float ck=fpn.crack(xy*0.11)+0.45*fpn.crack(xy*0.43+9.1); float air=fpn.fbm(xy*0.9+2.2);'
           'float3 icec=lerp(float3(0.03,0.21,0.27),float3(0.16,0.47,0.52),saturate(m1*0.9+air*0.5-0.25));'
           'icec=lerp(icec,float3(0.72,0.9,0.93),saturate(ck*0.8)); '
           # spindrift lying on the ice in streaks along the wind
           'float2 wd=normalize(float2(WX,WY)+1e-4); float stk=fpn.vn(float2(dot(xy,float2(-wd.y,wd.x))*0.7,dot(xy,wd)*0.06));'
           'float dust=saturate((stk-0.62+0.5*fr)*4.0)*(0.35+0.65*fr);'
           'icec=lerp(icec,snow,dust);'
           'float3 c=snow; c=lerp(c,dirt,saturate(trk)); c=lerp(c,icec,ice); c=lerp(c,rk,rock); return c;').format(ws=WS)
    nrm = (pro +
           'float2 sn=(Texture2DSample(SnN,{ws},xy/3.1).rg*2-1)*lerp(0.55,0.2,fr);'
           'float2 rx=Texture2DSample(RkN,{ws},pm.yz/15.0).rg*2-1, ry=Texture2DSample(RkN,{ws},pm.xz/15.0).rg*2-1, rz=Texture2DSample(RkN,{ws},xy/11.0).rg*2-1;'
           'float3 rn=float3(0,rx.x,rx.y)*bw.x*steep+float3(ry.x,0,ry.y)*bw.y*steep+float3(rz,0)*(1-steep);'
           'float3 n=N+float3(sn,0)*(1-rock)*(1-ice)+rn*rock*1.1;'
           'return normalize(n);').format(ws=WS)
    rgh = (pro + 'float pk=saturate(W.r)*(1-fr*0.85); float r=lerp(0.86,0.6,pk)-m3*0.06; r=lerp(r,0.92,saturate(trk));'
           'float2 wd=normalize(float2(WX,WY)+1e-4); float stk=fpn.vn(float2(dot(xy,float2(-wd.y,wd.x))*0.7,dot(xy,wd)*0.06));'
           'float dust=saturate((stk-0.62+0.5*fr)*4.0)*(0.35+0.65*fr); float ck=fpn.crack(xy*0.11);'
           'r=lerp(r,lerp(0.06+ck*0.3,0.8,dust),ice); r=lerp(r,0.88,rock); return r;')
    for i, (code, prop, t) in enumerate(((col, MP.MP_BASE_COLOR, F3), (nrm, MP.MP_NORMAL, F3), (rgh, MP.MP_ROUGHNESS, F1))):
        c = custom(m, HELP + code, names, t, -700, -300 + i * 300, 'frost terrain')
        for n, o in objs: mel.connect_material_expressions(o, '', c, n)
        wire(m, c, (('P', wp, ''), ('W', vc, ''), ('WA', vc, 'A'), ('N', vn, ''), ('U1', t1, ''), ('Fresh', fr, ''), ('WX', wx, ''), ('WY', wy, '')))
        mel.connect_material_property(c, '', prop)
    sp = node(m, unreal.MaterialExpressionConstant, -700, 700); sp.set_editor_property('r', 0.35)
    mel.connect_material_property(sp, '', MP.MP_SPECULAR)
    finish(m)
    log('material M_FP_Terrain')


# ------------------------------------------------------------------ rocks and structures with snow on them

def surface_master(name, world):
    """PBR master for everything that stands on the pass. Params: BaseTex/NormalTex/ARMTex, Tiling, Tint, Desat,
    Metal, RoughScale, Wear (paint down to bare metal in patches), Snow (old snow already lying, 0..1), SnowFresh
    (how much of the storm's fresh snow this surface takes), Shelter (1 = under a roof: never any snow), Ice
    (blue glaze in the cavities and under the eaves). Snow settles on up-facing faces first, more in the lee."""
    m = new_material(name, MATS)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    m.set_editor_property('used_with_nanite', True)
    d0 = TEX.get('rusty_metal_sheet', {})
    bc = texobj(m, 'BaseTex', d0.get('color'), -1500, -400)
    nt = texobj(m, 'NormalTex', d0.get('normal'), -1500, -250)
    at = texobj(m, 'ARMTex', d0.get('arm'), -1500, -100)
    P = {
        'Tl': scalar(m, 'Tiling', 1.0, -1500, 200), 'K': vector(m, 'Tint', (1, 1, 1, 1), -1500, 280),
        'Ds': scalar(m, 'Desat', 0.0, -1500, 380), 'Mt': scalar(m, 'Metal', 0.0, -1500, 460),
        'Rs': scalar(m, 'RoughScale', 1.0, -1500, 540), 'Wr': scalar(m, 'Wear', 0.0, -1500, 620),
        'Sn': scalar(m, 'Snow', 0.35, -1500, 700), 'Sf': scalar(m, 'SnowFresh', 1.0, -1500, 780),
        'Sh': scalar(m, 'Shelter', 0.0, -1500, 860), 'Ic': scalar(m, 'Ice', 0.0, -1500, 940),
        'Fresh': mpc(m, 'Fresh', -1500, 1020), 'WX': mpc(m, 'WindX', -1500, 1100), 'WY': mpc(m, 'WindY', -1500, 1180),
    }
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1500, 1260)
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -1500, 1340)
    wn = node(m, unreal.MaterialExpressionVertexNormalWS, -1500, 1420)
    if world:
        samp = ('float3 b=pow(abs(N),4); b/=dot(b,1); float3 p=P*0.01/Tl;'
                'float4 x=Texture2DSample(TX,TXSampler,p.yz), y=Texture2DSample(TX,TXSampler,p.xz), z=Texture2DSample(TX,TXSampler,p.xy);'
                'float4 s=x*b.x+y*b.y+z*b.z;')
    else:
        samp = 'float4 s=Texture2DSample(TX,TXSampler,UV*Tl);'
    masks = ('float2 q=P.xy*0.01; float3 pq=P*0.01; float n1=fpn.fbm(q*0.4+pq.z*0.23), n2=fpn.fbm(q*2.6+pq.z*1.9+5.1);'
             'float2 wd=normalize(float2(WX,WY)+1e-4); float lee=saturate(-dot(N.xy,wd)*0.5+0.5);'
             'float amt=saturate(Sn+Fresh*Sf*(0.55+0.45*lee));'
             'float snow=saturate((N.z-(0.92-0.7*amt))*4.5+(n2-0.5)*0.8+(n1-0.5)*0.4)*step(0.001,amt)*(1-Sh);'
             'float wear=saturate((n1*0.55+n2*0.45)*1.9-1.5+Wr*1.1)*step(0.001,Wr);'
             'float glaze=saturate((n1-0.45)*3)*Ic*saturate(0.6-N.z)*(1-snow);')
    ins = ['TX', 'P', 'UV', 'N'] + list(P.keys())

    def mk(code, out_t, x, y, tx):
        c = custom(m, HELP + code, ins, out_t, x, y)
        mel.connect_material_expressions(tx, '', c, 'TX')
        for nm, nd in (('P', wp), ('UV', tc), ('N', wn)): mel.connect_material_expressions(nd, '', c, nm)
        for k, v in P.items(): mel.connect_material_expressions(v, '', c, k)
        return c
    col = mk(samp + masks + 'float3 c=s.rgb; float l=dot(c,float3(.3,.59,.11)); c=lerp(c,l.xxx,Ds)*K.rgb; c*=lerp(0.88,1.08,n1);'
             'c=lerp(c,float3(0.42,0.4,0.38)*(0.6+0.6*l),wear); c=lerp(c,float3(0.5,0.72,0.8),glaze*0.6);'
             'float3 sc=lerp(float3(0.82,0.88,0.97),float3(0.96,0.98,1.0),n2); return lerp(c,sc,snow);', F3, -800, -400, bc)
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    if world:
        nrm = mk(samp.replace('float4 s=x*b.x+y*b.y+z*b.z;', '') + masks +
                 'float2 tx=x.xy*2-1, ty=y.xy*2-1, tz=z.xy*2-1; float k=1-snow*0.85;'
                 'return normalize(float3(0,tx.yx)*b.x*sign(N.x)*k+float3(ty.x,0,ty.y)*b.y*sign(N.y)*k+float3(tz.xy,0)*b.z*k+N);', F3, -800, -100, nt)
        m.set_editor_property('tangent_space_normal', False)
    else:
        nrm = mk(samp + masks + 'float2 nxy=(s.rg*2-1)*(1-snow*0.85); return float3(nxy,sqrt(saturate(1-dot(nxy,nxy))));', F3, -800, -100, nt)
    mel.connect_material_property(nrm, '', MP.MP_NORMAL)
    rgh = mk(samp + masks + 'float r=saturate(s.g*Rs); r=lerp(r,0.45,wear*0.8); r=lerp(r,0.12,glaze); return lerp(r,0.8-n2*0.1,snow);', F1, -800, 200, at)
    mel.connect_material_property(rgh, '', MP.MP_ROUGHNESS)
    met = mk(samp + masks + 'float mt=max(Mt*saturate(s.b+0.4),wear*0.9); return mt*(1-snow);', F1, -800, 450, at)
    mel.connect_material_property(met, '', MP.MP_METALLIC)
    ao = mk(samp + 'return s.r;', F1, -800, 700, at)
    mel.connect_material_property(ao, '', MP.MP_AMBIENT_OCCLUSION)
    finish(m)
    log('material', name)
    return m


def surface(name, parent, tid, tiling, tint, desat=0.0, metal=0.0, wear=0.0, snow=0.35, fresh=1.0, shelter=0.0, ice=0.0, rough=1.0):
    path = MATS + '/' + name
    mi = eal.load_asset(path) if eal.does_asset_exist(path) else \
        tools.create_asset(name, MATS, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent)
    t = TEX.get(tid, {})
    for slot, pn in (('color', 'BaseTex'), ('normal', 'NormalTex'), ('arm', 'ARMTex')):
        if t.get(slot): mel.set_material_instance_texture_parameter_value(mi, pn, t[slot])
    for pn, v in (('Tiling', tiling), ('Desat', desat), ('Metal', metal), ('Wear', wear), ('Snow', snow), ('SnowFresh', fresh),
                  ('Shelter', shelter), ('Ice', ice), ('RoughScale', rough)):
        mel.set_material_instance_scalar_parameter_value(mi, pn, v)
    mel.set_material_instance_vector_parameter_value(mi, 'Tint', unreal.LinearColor(*tint, 1))
    eal.save_asset(path)
    log('instance', name)
    return mi


# ------------------------------------------------------------------ ice, needles, snow on boughs, lamps, flakes

def ice_material():
    """Serac / icicle ice: world-projected turquoise with fracture planes, a rim that glows against the light,
    fresh snow on its tops."""
    m = new_material('M_FP_Ice', MATS)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    m.set_editor_property('tangent_space_normal', False)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1200, 0)
    wn = node(m, unreal.MaterialExpressionVertexNormalWS, -1200, 120)
    cv = node(m, unreal.MaterialExpressionCameraVectorWS, -1200, 240)
    fr = mpc(m, 'Fresh', -1200, 360)
    pro = ('float3 p=P*0.01; float a=fpn.fbm(p.xy*0.5+p.z*0.37), b=fpn.fbm(p.yz*0.9+p.x*0.41);'
           'float ck=fpn.crack(p.xy*0.3+p.z*0.31)+fpn.crack(p.xz*0.4+p.y*0.23)*0.7;'
           'float snow=saturate((N.z-(0.72-0.5*Fresh))*4+(b-0.5))*(0.55+0.45*Fresh);')
    col = custom(m, HELP + pro + 'float3 c=lerp(float3(0.05,0.3,0.4),float3(0.3,0.66,0.74),saturate(a*1.2-0.1));'
                 'c=lerp(c,float3(0.8,0.93,0.96),saturate(ck*0.7)); return lerp(c,float3(0.93,0.96,1.0),snow);', ['P', 'N', 'Fresh'], F3, -600, 0)
    wire(m, col, (('P', wp, ''), ('N', wn, ''), ('Fresh', fr, '')))
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    em = custom(m, HELP + pro + 'float rim=pow(1-saturate(dot(normalize(N),normalize(V))),3); return float3(0.1,0.42,0.5)*rim*0.45*(1-snow);', ['P', 'N', 'V', 'Fresh'], F3, -600, 200)
    wire(m, em, (('P', wp, ''), ('N', wn, ''), ('V', cv, ''), ('Fresh', fr, '')))
    mel.connect_material_property(em, '', MP.MP_EMISSIVE_COLOR)
    rg = custom(m, HELP + pro + 'return lerp(0.07+ck*0.25+a*0.08,0.8,snow);', ['P', 'N', 'Fresh'], F1, -600, 400)
    wire(m, rg, (('P', wp, ''), ('N', wn, ''), ('Fresh', fr, '')))
    mel.connect_material_property(rg, '', MP.MP_ROUGHNESS)
    nr = custom(m, HELP + pro + 'float e=0.06; float gx=fpn.fbm((p.xy+float2(e,0))*2.2+p.z)-fpn.fbm((p.xy-float2(e,0))*2.2+p.z);'
                'float gy=fpn.fbm((p.xy+float2(0,e))*2.2+p.z)-fpn.fbm((p.xy-float2(0,e))*2.2+p.z); return normalize(N+float3(gx,gy,0)*1.6*(1-snow));', ['P', 'N', 'Fresh'], F3, -600, 600)
    wire(m, nr, (('P', wp, ''), ('N', wn, ''), ('Fresh', fr, '')))
    mel.connect_material_property(nr, '', MP.MP_NORMAL)
    finish(m)
    log('material M_FP_Ice')


def needle_material():
    """Conifer boughs: the generated twig atlas, masked, two-sided foliage, swaying with the weather's wind and
    frosting over as fresh snow settles."""
    m = new_material('M_FP_Needles', MATS)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    m.set_editor_property('opacity_mask_clip_value', 0.3)
    tx = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1100, -200)
    tx.set_editor_property('parameter_name', 'Twig')
    if TEX.get('twig', {}).get('color'): tx.set_editor_property('texture', TEX['twig']['color'])
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1100, 100)
    op = node(m, unreal.MaterialExpressionObjectPositionWS, -1100, 200)
    tm = node(m, unreal.MaterialExpressionTime, -1100, 300)
    fr = mpc(m, 'Fresh', -1100, 400); wx = mpc(m, 'WindX', -1100, 480); wy = mpc(m, 'WindY', -1100, 560); wk = mpc(m, 'WindK', -1100, 640)
    tint = vector(m, 'Tint', (1, 1, 1, 1), -1100, 720)
    col = custom(m, HELP + 'float n=fpn.vn(O.xy*0.013); float3 c=T.rgb*lerp(0.8,1.3,n)*K.rgb*2.6; float l=dot(c,float3(.3,.59,.11));'
                 'return lerp(c,float3(0.62,0.7,0.74)*(0.5+l*2.0),saturate(Fresh*0.55));', ['T', 'O', 'K', 'Fresh'], F3, -500, -200)
    wire(m, col, (('T', tx, ''), ('O', op, ''), ('K', tint, ''), ('Fresh', fr, '')))
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(tx, 'A', MP.MP_OPACITY_MASK)
    ss = custom(m, 'return T.rgb*float3(0.9,1.3,0.5)*0.8;', ['T'], F3, -500, 0)
    mel.connect_material_expressions(tx, '', ss, 'T')
    mel.connect_material_property(ss, '', MP.MP_SUBSURFACE_COLOR)
    r = node(m, unreal.MaterialExpressionConstant, -500, 120); r.set_editor_property('r', 0.72)
    mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    # the whole crown leans with the wind and each bough flutters: more the higher and further out it is
    wpo = custom(m, 'float3 r=P-O; float h=saturate(r.z/1400.0); float ph=dot(O.xy,float2(0.0031,0.0047));'
                 'float g=sin(Tm*1.1+ph)*0.5+sin(Tm*2.3+ph*1.7)*0.25; float fl=sin(Tm*5.0+dot(r,float3(0.021,0.017,0.013)))*length(r.xy)*0.012;'
                 'float k=WK*(0.35+0.65*saturate(WK));'
                 'return float3(WX,WY,0)*(h*h*(26.0+18.0*g)*k)+float3(0,0,fl*k*2.2);', ['P', 'O', 'Tm', 'WX', 'WY', 'WK'], F3, -500, 300)
    wire(m, wpo, (('P', wp, ''), ('O', op, ''), ('Tm', tm, ''), ('WX', wx, ''), ('WY', wy, ''), ('WK', wk, '')))
    mel.connect_material_property(wpo, '', MP.MP_WORLD_POSITION_OFFSET)
    finish(m)
    log('material M_FP_Needles')


def tree_snow_material():
    """The snow on the boughs: the clump mask grows with fresh snow (thin patches before a storm, heavy after)."""
    m = new_material('M_FP_TreeSnow', MATS)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    m.set_editor_property('opacity_mask_clip_value', 0.33)
    tx = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1100, -200)
    tx.set_editor_property('parameter_name', 'Twig')
    if TEX.get('twig', {}).get('color'): tx.set_editor_property('texture', TEX['twig']['color'])
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1100, 100)
    op = node(m, unreal.MaterialExpressionObjectPositionWS, -1100, 200)
    tm = node(m, unreal.MaterialExpressionTime, -1100, 300)
    fr = mpc(m, 'Fresh', -1100, 400); wx = mpc(m, 'WindX', -1100, 480); wy = mpc(m, 'WindY', -1100, 560); wk = mpc(m, 'WindK', -1100, 640)
    base = scalar(m, 'Load', 0.5, -1100, 720)
    msk = custom(m, HELP + 'float n=fpn.vn(P.xy*0.035+P.z*0.02); return saturate(A*(0.45+L+Fresh*0.9)+(n-0.55)*0.5*(1-Fresh));', ['A', 'P', 'L', 'Fresh'], F1, -500, -100)
    wire(m, msk, (('A', tx, 'A'), ('P', wp, ''), ('L', base, ''), ('Fresh', fr, '')))
    mel.connect_material_property(msk, '', MP.MP_OPACITY_MASK)
    col = custom(m, HELP + 'return lerp(float3(0.80,0.86,0.96),float3(0.96,0.98,1.0),fpn.vn(P.xy*0.05+P.z*0.03));', ['P'], F3, -500, -300)
    mel.connect_material_expressions(wp, '', col, 'P')
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    r = node(m, unreal.MaterialExpressionConstant, -500, 120); r.set_editor_property('r', 0.78)
    mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    wpo = custom(m, 'float3 r=P-O; float h=saturate(r.z/1400.0); float ph=dot(O.xy,float2(0.0031,0.0047));'
                 'float g=sin(Tm*1.1+ph)*0.5+sin(Tm*2.3+ph*1.7)*0.25; float fl=sin(Tm*5.0+dot(r,float3(0.021,0.017,0.013)))*length(r.xy)*0.012;'
                 'float k=WK*(0.35+0.65*saturate(WK));'
                 'return float3(WX,WY,0)*(h*h*(26.0+18.0*g)*k)+float3(0,0,fl*k*2.2);', ['P', 'O', 'Tm', 'WX', 'WY', 'WK'], F3, -500, 300)
    wire(m, wpo, (('P', wp, ''), ('O', op, ''), ('Tm', tm, ''), ('WX', wx, ''), ('WY', wy, ''), ('WK', wk, '')))
    mel.connect_material_property(wpo, '', MP.MP_WORLD_POSITION_OFFSET)
    finish(m)
    log('material M_FP_TreeSnow')


def lamp_material():
    m = new_material('M_FP_Lamp', MATS)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    col = vector(m, 'Color', (1.0, 0.62, 0.25, 1), -900, 0)
    st = scalar(m, 'Strength', 8.0, -900, 120)
    br = scalar(m, 'BlinkRate', 0.0, -900, 200)
    tm = node(m, unreal.MaterialExpressionTime, -900, 280)
    op = node(m, unreal.MaterialExpressionObjectPositionWS, -900, 360)
    e = custom(m, 'float ph=frac(dot(O.xy,float2(0.00071,0.00113))); float b=Br>0?pow(saturate(sin((T*Br+ph)*6.2831)),24):1; return C.rgb*S*lerp(0.04,1,b);',
               ['C', 'S', 'Br', 'T', 'O'], F3, -500, 0)
    wire(m, e, (('C', col, ''), ('S', st, ''), ('Br', br, ''), ('T', tm, ''), ('O', op, '')))
    mel.connect_material_property(e, '', MP.MP_EMISSIVE_COLOR)
    bc = custom(m, 'return C.rgb*0.08;', ['C'], F3, -500, 200); mel.connect_material_expressions(col, '', bc, 'C')
    mel.connect_material_property(bc, '', MP.MP_BASE_COLOR)
    r = node(m, unreal.MaterialExpressionConstant, -500, 300); r.set_editor_property('r', 0.3)
    mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    finish(m)
    log('material M_FP_Lamp')


def flake_material():
    """Falling snow and spindrift for the weather's particles: an unlit translucent soft disc / streak. Per-instance
    custom data 0 = opacity, 1 = softness (0 a crisp flake, 1 a wide soft veil)."""
    m = new_material('M_FP_Flake', MATS)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    m.set_editor_property('used_with_niagara_sprites', True)
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    d0 = node(m, unreal.MaterialExpressionPerInstanceCustomData, -900, 120); d0.set_editor_property('data_index', 0); d0.set_editor_property('const_default_value', 1.0)
    d1 = node(m, unreal.MaterialExpressionPerInstanceCustomData, -900, 220); d1.set_editor_property('data_index', 1)
    fd = node(m, unreal.MaterialExpressionDepthFade, -900, 320); fd.set_editor_property('fade_distance_default', 60.0)
    col = vector(m, 'Color', (0.93, 0.96, 1.0, 1), -900, 420)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -900, 520)
    cp = node(m, unreal.MaterialExpressionCameraPositionWS, -900, 600)
    sf = scalar(m, 'Soft', 0.0, -900, 680)
    al = scalar(m, 'Alpha', 1.0, -900, 760)
    pc = node(m, unreal.MaterialExpressionParticleColor, -900, 840)
    op = custom(m, HELP + 'float2 q=UV*2-1; float r=length(q); float crisp=saturate((1-r)*3.0); float soft=pow(saturate(1-r),1.6)*(0.55+0.45*fpn.vn(UV*5+P.xy*0.002));'
                'float near=saturate((length(P-C)-70.0)/160.0); return lerp(crisp,soft,saturate(S+SF))*A*AL*PA*DF*near;', ['UV', 'A', 'S', 'DF', 'P', 'C', 'SF', 'AL', 'PA'], F1, -400, 100)
    wire(m, op, (('UV', tc, ''), ('A', d0, ''), ('S', d1, ''), ('DF', fd, ''), ('P', wp, ''), ('C', cp, ''), ('SF', sf, ''), ('AL', al, ''), ('PA', pc, 'A')))
    mel.connect_material_property(op, '', MP.MP_OPACITY)
    mel.connect_material_property(col, '', MP.MP_EMISSIVE_COLOR)
    finish(m)
    path = MATS + '/MI_FP_FlakeSoft'
    mi = eal.load_asset(path) if eal.does_asset_exist(path) else \
        tools.create_asset('MI_FP_FlakeSoft', MATS, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, m)
    mel.set_material_instance_scalar_parameter_value(mi, 'Soft', 1.0)
    mel.set_material_instance_scalar_parameter_value(mi, 'Alpha', 0.16)
    eal.save_asset(path)
    log('material M_FP_Flake')


def masters():
    wm = surface_master('M_FP_World', True)
    uv = surface_master('M_FP_UV', False)
    # geology: cold grey gneiss walls, darker banded faces, frost-shattered scree
    surface('MI_FP_Rock', wm, 'cliff_side', 9.0, (0.56, 0.6, 0.7), desat=0.9, snow=0.3, ice=0.5)
    surface('MI_FP_Rock2', wm, 'rock_face_03', 8.0, (0.5, 0.54, 0.63), desat=0.9, snow=0.28, ice=0.7)
    surface('MI_FP_RockDark', wm, 'rock_wall_08', 7.0, (0.36, 0.38, 0.44), desat=0.9, snow=0.25, ice=0.4)
    surface('MI_FP_RockDry', wm, 'cliff_side', 7.0, (0.5, 0.5, 0.52), desat=0.6, snow=0.0, fresh=0.0, shelter=1.0)
    surface('MI_FP_Scree', wm, 'rocky_terrain_02', 4.0, (0.55, 0.57, 0.62), desat=0.6, snow=0.5)
    surface('MI_FP_Snow', wm, 'snow_02', 3.0, (0.95, 0.97, 1.0), desat=0.5, snow=1.0, rough=1.0)
    surface('MI_FP_Ore', wm, 'rocky_terrain_02', 2.5, (0.22, 0.2, 0.2), desat=0.5, snow=0.25)
    # the station: cold painted steel, rusted cladding, concrete, timber
    surface('MI_FP_Concrete', wm, 'concrete_wall_008', 4.0, (0.74, 0.76, 0.78), desat=0.6, snow=0.3, ice=0.4)
    surface('MI_FP_ConcreteIn', wm, 'concrete_wall_008', 4.0, (0.62, 0.62, 0.6), desat=0.5, snow=0.0, fresh=0.0, shelter=1.0)
    surface('MI_FP_Cladding', wm, 'corrugated_iron_02', 2.4, (0.5, 0.56, 0.6), desat=0.7, wear=0.35, snow=0.28, ice=0.5, metal=0.4)
    surface('MI_FP_CladRust', wm, 'worn_corrugated_iron', 2.4, (0.8, 0.62, 0.5), desat=0.25, wear=0.2, snow=0.28, metal=0.3)
    surface('MI_FP_CladRed', wm, 'corrugated_iron_02', 2.4, (0.55, 0.16, 0.12), desat=0.9, wear=0.5, snow=0.28, metal=0.3)
    surface('MI_FP_RustSheet', wm, 'rusty_metal_sheet', 2.5, (0.85, 0.72, 0.62), desat=0.2, snow=0.25, metal=0.5)
    surface('MI_FP_SteelBlue', wm, 'blue_metal_plate', 2.5, (0.5, 0.62, 0.72), desat=0.5, wear=0.4, snow=0.22, metal=0.6)
    surface('MI_FP_SteelGreen', wm, 'green_metal_rust', 2.5, (0.7, 0.78, 0.7), desat=0.35, wear=0.3, snow=0.22, metal=0.5)
    surface('MI_FP_Steel', wm, 'metal_plate', 2.5, (0.55, 0.57, 0.6), desat=0.8, snow=0.2, metal=0.9, rough=0.9)
    surface('MI_FP_SteelYellow', wm, 'metal_plate', 2.5, (0.85, 0.6, 0.1), desat=1.0, wear=0.55, snow=0.2, metal=0.3)
    surface('MI_FP_Grate', wm, 'rusty_metal_grid', 1.4, (0.6, 0.55, 0.5), desat=0.3, snow=0.15, metal=0.6)
    surface('MI_FP_SteelIn', wm, 'metal_plate', 2.5, (0.5, 0.5, 0.5), desat=0.8, snow=0.0, fresh=0.0, shelter=1.0, metal=0.8)
    surface('MI_FP_Brick', wm, 'factory_wall', 3.5, (0.72, 0.66, 0.62), desat=0.35, snow=0.26, ice=0.3)
    surface('MI_FP_Timber', wm, 'weathered_planks', 2.2, (0.5, 0.42, 0.36), desat=0.3, snow=0.3)
    surface('MI_FP_TimberIn', wm, 'weathered_planks', 2.2, (0.5, 0.42, 0.36), desat=0.3, snow=0.0, fresh=0.0, shelter=1.0)
    surface('MI_FP_Road', wm, 'asphalt_snow', 5.0, (0.8, 0.82, 0.86), desat=0.3, snow=0.2)
    surface('MI_FP_Bark', uv, 'pine_bark', 1.0, (0.62, 0.52, 0.46), desat=0.2, snow=0.12, fresh=0.6)
    surface('MI_FP_BarkDead', uv, 'pine_bark', 1.0, (0.62, 0.6, 0.58), desat=0.85, snow=0.2, fresh=0.7)
    surface('MI_FP_Char', uv, 'pine_bark', 1.0, (0.05, 0.045, 0.04), desat=1.0, snow=0.0, fresh=0.25)
    if MATERIALS_ONLY: return
    # scans: each keeps its own texture set on the UV master, graded cold, with snow on top
    for mid in MODELS:
        found = {}
        for p in eal.list_assets(ROOT + '/Meshes/' + mid, recursive=True):
            a = eal.load_asset(p)
            if isinstance(a, unreal.Texture2D):
                n = a.get_name().lower()
                if 'diff' in n or 'color' in n or 'albedo' in n: found.setdefault('color', a)
                elif 'nor' in n: found.setdefault('normal', a)
                elif 'arm' in n or 'rough' in n: found.setdefault('arm', a)
        if 'color' not in found: log('no textures for', mid); continue
        TEX['scan_' + mid] = found
        rock = any(s in mid for s in ROCKS)
        wood = 'tree' in mid
        mi = surface('MI_FP_Scan_' + mid, uv, 'scan_' + mid, 1.0, (0.66, 0.7, 0.78) if rock else (0.8, 0.76, 0.72) if wood else (0.9, 0.92, 0.95),
                     desat=0.7 if rock else 0.35 if wood else 0.15, snow=0.4 if rock else 0.35 if wood else 0.22, ice=0.5 if rock else 0.0)
        for p in eal.list_assets(ROOT + '/Meshes/' + mid, recursive=True):
            a = eal.load_asset(p)
            if isinstance(a, unreal.StaticMesh):
                for i in range(len(a.get_editor_property('static_materials'))): a.set_material(i, mi)
                eal.save_asset(p.split('.')[0])


def step(name, fn):
    try: fn()
    except Exception:
        log('FAILED', name, traceback.format_exc())


CONIFERS_ONLY = os.environ.get('WINTER_STEPS', '') == 'conifers'
MATERIALS_ONLY = os.environ.get('WINTER_STEPS', '') in ('materials', 'conifers')
step('textures', load_textures if MATERIALS_ONLY else import_textures)
if CONIFERS_ONLY: step('conifers', import_conifers)
if not MATERIALS_ONLY:
    step('models', import_models)
    step('conifers', import_conifers)
step('collection', collection)
step('terrain', terrain_material)
step('ice', ice_material)
step('needles', needle_material)
step('treesnow', tree_snow_material)
step('lamp', lamp_material)
step('flake', flake_material)
step('masters', masters)
with open(os.path.join(OUT, 'report.json'), 'w') as f:
    json.dump({'meshes': REPORT, 'log': LOG}, f, indent=1)
unreal.log('WINTER: done')
