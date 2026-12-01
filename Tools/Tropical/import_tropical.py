"""Coral Cove asset import (run headless):
  UnrealEditor-Cmd.exe RobotDuel.uproject -run=pythonscript -script="<this file>"
Reads the CC0 downloads in Saved/TropicalDownloads and the generated palm parts in Saved/TropicalGenerated,
imports them into /Game/Tropical (meshes with Nanite, textures with correct colour spaces), builds the
Coral Cove materials and writes Saved/TropicalImport/report.json (mesh names and bounds) for the C++ map.
Safe to run again: existing assets are replaced, materials rebuilt."""
import json, os, traceback
import unreal

PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
DL = os.path.join(PROJ, 'Saved', 'TropicalDownloads')
GEN = os.path.join(PROJ, 'Saved', 'TropicalGenerated')
OUT = os.path.join(PROJ, 'Saved', 'TropicalImport')
os.makedirs(OUT, exist_ok=True)
ROOT = '/Game/Tropical'
tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
LOG = []


def log(*a):
    s = ' '.join(str(x) for x in a)
    LOG.append(s)
    unreal.log('TROPICAL: ' + s)


def import_files(files, dest, name=None):
    tasks = []
    for f in files:
        t = unreal.AssetImportTask()
        t.set_editor_property('filename', f)
        t.set_editor_property('destination_path', dest)
        if name: t.set_editor_property('destination_name', name)
        t.set_editor_property('automated', True)
        t.set_editor_property('replace_existing', True)
        t.set_editor_property('save', True)
        tasks.append(t)
    tools.import_asset_tasks(tasks)
    paths = []
    for t in tasks:
        for p in t.get_editor_property('imported_object_paths') or []: paths.append(str(p))
    return paths


# ------------------------------------------------------------------ textures

def tex(path, kind):
    """kind: color | normal | mask"""
    t = eal.load_asset(path)
    if not t: return None
    if kind == 'normal':
        t.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
        t.set_editor_property('srgb', False)
    elif kind == 'mask':
        t.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
        t.set_editor_property('srgb', False)
    eal.save_asset(path)
    return t


TEX = {}


def import_texture_set(tid, folder, files):
    """files: dict slot -> filename; slots color/normal/arm/rough"""
    dest = ROOT + '/Textures/' + tid
    out = {}
    for slot, fn in files.items():
        full = os.path.join(folder, fn)
        if not os.path.exists(full):
            log('missing texture', full); continue
        name = 'T_' + tid + '_' + slot
        paths = import_files([full], dest, name)
        if not paths: log('texture import failed', full); continue
        out[slot] = tex(dest + '/' + name, 'color' if slot == 'color' else 'normal' if slot == 'normal' else 'mask')
    TEX[tid] = out
    log('textures', tid, sorted(out.keys()))


def import_textures():
    for tid in ['coast_sand_01', 'damp_beach_sand', 'leafy_grass', 'forest_leaves_04', 'seaside_rock', 'rock_face_03',
                'palm_tree_bark', 'thatch_roof_angled', 'weathered_planks', 'wood_floor_deck']:
        d = os.path.join(DL, 'textures', tid)
        import_texture_set(tid, d, {'color': tid + '_diff_2k.jpg', 'normal': tid + '_nor_dx_2k.jpg', 'arm': tid + '_arm_2k.jpg'})
    for aid in ['Bamboo001A', 'Rope002', 'Ground054']:
        d = os.path.join(DL, 'ambientcg', aid)
        import_texture_set(aid, d, {'color': aid + '_2K-JPG_Color.jpg', 'normal': aid + '_2K-JPG_NormalDX.jpg', 'arm': aid + '_2K-JPG_Roughness.jpg'})
    # generated palm frond (colour + alpha)
    p = import_files([os.path.join(GEN, 'T_TC_Frond.png')], ROOT + '/Textures/palm', 'T_TC_Frond')
    TEX['frond'] = {'color': tex(ROOT + '/Textures/palm/T_TC_Frond', 'color')} if p else {}
    # the sunny beach HDRI (cubemap) for the sky light
    hd = [f for f in os.listdir(os.path.join(DL, 'hdri'))] if os.path.isdir(os.path.join(DL, 'hdri')) else []
    if hd:
        import_files([os.path.join(DL, 'hdri', hd[0])], ROOT + '/HDRI', 'HDR_TC_Beach')
        log('hdri', hd[0])


# ------------------------------------------------------------------ materials

def new_material(name, folder=ROOT + '/Materials'):
    path = folder + '/' + name
    if eal.does_asset_exist(path):
        # rebuild in place (deleting fails while a running game has the package open)
        m = eal.load_asset(path)
        mel.delete_all_material_expressions(m)
        return m
    return tools.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())


def node(m, cls, x, y):
    return mel.create_material_expression(m, cls, x, y)


def custom(m, code, inputs, out_type, x, y, desc=''):
    c = node(m, unreal.MaterialExpressionCustom, x, y)
    c.set_editor_property('code', code)
    c.set_editor_property('output_type', out_type)
    c.set_editor_property('description', desc)
    ins = []
    for n in inputs:
        ci = unreal.CustomInput()
        ci.set_editor_property('input_name', n)
        ins.append(ci)
    c.set_editor_property('inputs', ins)
    return c


def texobj(m, pname, t, x, y):
    n = node(m, unreal.MaterialExpressionTextureObjectParameter, x, y)
    n.set_editor_property('parameter_name', pname)
    if t: n.set_editor_property('texture', t)
    return n


def scalar(m, pname, v, x, y):
    n = node(m, unreal.MaterialExpressionScalarParameter, x, y)
    n.set_editor_property('parameter_name', pname)
    n.set_editor_property('default_value', v)
    return n


def vector(m, pname, v, x, y):
    n = node(m, unreal.MaterialExpressionVectorParameter, x, y)
    n.set_editor_property('parameter_name', pname)
    n.set_editor_property('default_value', unreal.LinearColor(*v))
    return n


def finish(m):
    mel.recompile_material(m)
    eal.save_asset(m.get_path_name().split('.')[0])


F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT3
F1 = unreal.CustomMaterialOutputType.CMOT_FLOAT1
MP = unreal.MaterialProperty

# shared HLSL: value noise for breaking up tiling
NOISE = ('float h2(float2 p){return frac(sin(dot(p,float2(127.1,311.7)))*43758.5453);}'
         'float vn(float2 p){float2 i=floor(p),f=frac(p);f=f*f*(3-2*f);'
         'return lerp(lerp(h2(i),h2(i+float2(1,0)),f.x),lerp(h2(i+float2(0,1)),h2(i+1),f.x),f.y);}')


def terrain_material():
    """Layered beach terrain for the procedural ground: vertex colour R wet sand, G grass, B rock, A jungle floor.
    World-space UVs at two scales (anti-tiling), height-aware blending from the textures' luminance."""
    m = new_material('M_TC_Terrain')
    L = [('Sand', 'coast_sand_01', 'SandTile', 4.0), ('Wet', 'damp_beach_sand', 'WetTile', 4.0), ('Grass', 'leafy_grass', 'GrassTile', 3.0),
         ('Rock', 'rock_face_03', 'RockTile', 6.0), ('Leaf', 'forest_leaves_04', 'LeafTile', 3.0)]
    ins, objs = [], []
    y = -900
    for key, tid, _, _ in L:
        for slot, suf in (('color', 'C'), ('normal', 'N'), ('arm', 'A')):
            o = texobj(m, key + suf, TEX.get(tid, {}).get(slot), -1600, y); y += 120
            objs.append((key + suf, o))
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1600, y)
    vc = node(m, unreal.MaterialExpressionVertexColor, -1600, y + 120)
    tiles = [(k, scalar(m, tn, tv, -1400, y + 240 + i * 80)) for i, (k, _, tn, tv) in enumerate(L)]
    names = [n for n, _ in objs] + ['P', 'W', 'WA'] + [k + 'T' for k, _ in tiles]
    head = NOISE.replace('{', '{{').replace('}', '}}')
    # one blending prologue shared by the three outputs (the compiler merges the identical samples)
    pro = ('float2 xy=P.xy*0.01; float m1=vn(xy*0.031), m2=vn(xy*0.17+7.3);'
           'float2 uv[5]={xy/SandT, xy/WetT, xy/GrassT, xy/RockT, xy/LeafT};'
           'float2 uv2[5]; for(int i=0;i<5;i++) uv2[i]=uv[i]*0.27+float2(0.37,0.71);'
           'float wt[5]; wt[1]=W.r; wt[2]=W.g; wt[3]=W.b; wt[4]=WA; wt[0]=saturate(1-W.r-W.g-W.b-WA);'
           'float macro=lerp(0.86,1.12,m1)*lerp(0.94,1.05,m2);')

    def S(k, i, suf):
        # 15 textures: share the view's wrap sampler (a pixel shader has only 16 sampler slots)
        return ('lerp(Texture2DSample({k}{s},View.MaterialTextureBilinearWrapedSampler,uv[{i}]),Texture2DSample({k}{s},View.MaterialTextureBilinearWrapedSampler,uv2[{i}]),0.35)'
                .format(k=k, s=suf, i=i))
    # height-aware weights: luminance of each layer's colour lifts it through the others
    hw = ''.join('float3 c{i}={s}.rgb; float h{i}=dot(c{i},float3(0.3,0.59,0.11));'.format(i=i, s=S(k, i, 'C')) for i, (k, _, _, _) in enumerate(L))
    hw += ('float ww[5]; float tot=0; for(int j=0;j<5;j++){float hh=(j==0?h0:j==1?h1:j==2?h2v:j==3?h3:h4);'
           'ww[j]=pow(saturate(wt[j]*1.6+hh*wt[j]*1.2-0.05),2.2)+1e-4*wt[j]; tot+=ww[j];} for(int j2=0;j2<5;j2++) ww[j2]/=max(tot,1e-4);')
    hw = hw.replace('float h2=', 'float h2v=')
    # the scanned sands are grey-brown: lift them to warm, sunlit coral sand
    code_col = NOISE + pro + hw + ('c0=saturate(c0*float3(1.42,1.28,1.06)+float3(0.06,0.05,0.03)); c1=c1*float3(1.2,1.1,0.95);'
                                   'float3 col=c0*ww[0]+c1*ww[1]+c2*ww[2]+c3*ww[3]+c4*ww[4];'
                                   'col*= (1-0.25*ww[1]);'  # wet sand reads darker
                                   'return col*macro;')
    # BC5 normal maps carry only X and Y: rebuild Z (a raw sample's Z is 0, which would flip the normal inward)
    code_nrm = NOISE + pro + hw + ''.join('float2 n{i}={s}.rg*2-1;'.format(i=i, s=S(k, i, 'N')) for i, (k, _, _, _) in enumerate(L)) + \
        'float2 nxy=(n0*ww[0]+n1*ww[1]+n2*ww[2]+n3*ww[3]+n4*ww[4])*0.78; return normalize(float3(nxy,sqrt(saturate(1-dot(nxy,nxy)))+0.05));'
    code_rgh = NOISE + pro + hw + ''.join('float r{i}={s}.g;'.format(i=i, s=S(k, i, 'A')) for i, (k, _, _, _) in enumerate(L)) + \
        'float r=r0*ww[0]+r1*ww[1]*0.55+r2*ww[2]+r3*ww[3]+r4*ww[4]; return saturate(r);'
    code_ao = NOISE + pro + hw + ''.join('float a{i}={s}.r;'.format(i=i, s=S(k, i, 'A')) for i, (k, _, _, _) in enumerate(L)) + \
        'return saturate(a0*ww[0]+a1*ww[1]+a2*ww[2]+a3*ww[3]+a4*ww[4]);'
    # Custom-node "code" may not define functions; wrap them as a struct trick is overkill: inline the helpers
    def inline(c):
        return c.replace(NOISE, '').replace('vn(', 'TCvn(')
    helper = ('struct TCN{ float h2(float2 p){return frac(sin(dot(p,float2(127.1,311.7)))*43758.5453);} '
              'float vn(float2 p){float2 i=floor(p),f=frac(p);f=f*f*(3-2*f);'
              'return lerp(lerp(h2(i),h2(i+float2(1,0)),f.x),lerp(h2(i+float2(0,1)),h2(i+1),f.x),f.y);} }; TCN tcn; ')
    outs = []
    for i, (code, prop, t) in enumerate(((code_col, MP.MP_BASE_COLOR, F3), (code_nrm, MP.MP_NORMAL, F3), (code_rgh, MP.MP_ROUGHNESS, F1), (code_ao, MP.MP_AMBIENT_OCCLUSION, F1))):
        c = custom(m, helper + code.replace(NOISE, '').replace('vn(', 'tcn.vn('), names, t, -700, -300 + i * 300, 'beach layers')
        for n, o in objs: mel.connect_material_expressions(o, '', c, n)
        mel.connect_material_expressions(wp, '', c, 'P')
        mel.connect_material_expressions(vc, '', c, 'W')
        mel.connect_material_expressions(vc, 'A', c, 'WA')
        for k, s in tiles: mel.connect_material_expressions(s, '', c, k + 'T')
        mel.connect_material_property(c, '', prop)
    finish(m)
    log('material M_TC_Terrain')


def water_material():
    """Single Layer Water: Gerstner waves (WPO), analytic + ripple normals (world space), depth-driven shore foam.
    Vertex colour: R = water depth (0..1 over 8 m), G = 1 near the shore line."""
    # a fresh asset: the earlier single-layer-water version kept its shading model when edited in place
    m = new_material('M_TC_Sea')
    # translucent, lit per pixel: colour and opacity come from the known water depth (vertex colour R)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    m.set_editor_property('tangent_space_normal', False)
    m.set_editor_property('two_sided', False)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1400, 0)
    vc = node(m, unreal.MaterialExpressionVertexColor, -1400, 150)
    tm = node(m, unreal.MaterialExpressionTime, -1400, 300)
    amp = scalar(m, 'WaveScale', 1.0, -1400, 420)
    waves = ('float2 D[5]={float2(0.81,0.59),float2(0.94,-0.34),float2(0.47,0.88),float2(0.99,0.12),float2(0.62,-0.78)};'
             'float Lw[5]={2600,1500,900,520,330}; float A[5]={26,14,8,4.5,2.6}; float Q=0.55;'
             'float shore=lerp(0.25,1,saturate(Dp*1.6));')
    wpo = waves + ('float3 o=0; for(int i=0;i<5;i++){float k=6.2831/Lw[i]; float c=sqrt(980.0/k); float f=k*dot(D[i],P.xy)-c*k*T*0.55;'
                   'o.xy+=D[i]*Q*A[i]*cos(f); o.z+=A[i]*sin(f);} return o*shore*S;')
    nrm = waves + ('float3 n=float3(0,0,1); for(int i=0;i<5;i++){float k=6.2831/Lw[i]; float c=sqrt(980.0/k); float f=k*dot(D[i],P.xy)-c*k*T*0.55;'
                   'float wa=k*A[i]*shore*S; n.xy-=D[i]*wa*cos(f); n.z-=Q*wa*sin(f);}'
                   # fine ripples: many short sine trains in different directions
                   'float2 g=0; for(int j=0;j<8;j++){float a=j*0.785+0.3; float2 d=float2(cos(a),sin(a)); float k=6.2831/(60+j*23);'
                   'g+=d*cos(k*dot(d,P.xy)+T*(2.1+j*0.37))*(0.017+0.004*j);} n.xy-=g*0.9;'
                   'return normalize(n);')
    # shore foam: a lacy band on the waterline, and swash lines running up the beach (depth in R, 0..1 = 0..8 m)
    foam = ('float t=T; float2 p=P.xy*0.01;'
            'float l1=sin(p.x*4.1+t*0.7+sin(p.y*3.3))*sin(p.y*3.7-t*0.6+sin(p.x*2.9));'
            'float l2=sin(p.x*9.3-t*1.1+sin(p.y*7.1))*sin(p.y*8.7+t*0.9);'
            'float lace=saturate(0.55+0.55*l1+0.35*l2);'
            'float band=saturate(1-Dp/0.018)*saturate(Dp/0.004+0.2);'
            'float swash=pow(saturate(sin(Dp*55-t*1.6)*0.5+0.5),5)*saturate(1-Dp/0.055);'
            'return saturate((band*0.75+swash*0.23+Sh*0.06)*lace);')
    cw = custom(m, wpo, ['P', 'Dp', 'T', 'S'], F3, -900, 0, 'gerstner wpo')
    cn = custom(m, nrm, ['P', 'Dp', 'T', 'S'], F3, -900, 250, 'wave normal')
    cf = custom(m, foam, ['P', 'Dp', 'T', 'Sh'], F1, -900, 500, 'shore foam')
    for c in (cw, cn, cf):
        mel.connect_material_expressions(wp, '', c, 'P')
        mel.connect_material_expressions(vc, 'R', c, 'Dp')
        mel.connect_material_expressions(tm, '', c, 'T')
    mel.connect_material_expressions(amp, '', cw, 'S')
    mel.connect_material_expressions(amp, '', cn, 'S')
    mel.connect_material_expressions(vc, 'G', cf, 'Sh')
    mel.connect_material_property(cw, '', MP.MP_WORLD_POSITION_OFFSET)
    mel.connect_material_property(cn, '', MP.MP_NORMAL)
    shallow = vector(m, 'Shallow', (0.12, 0.52, 0.45, 1), -900, 700)
    deep = vector(m, 'Deep', (0.015, 0.16, 0.28, 1), -900, 850)
    col = custom(m, 'float d=saturate(Dp*1.25); float3 c=lerp(Sh.rgb,Dc.rgb,pow(d,0.6)); return lerp(c,float3(0.93,0.96,0.96),F);',
                 ['Dp', 'Sh', 'Dc', 'F'], F3, -500, 700, 'water colour')
    mel.connect_material_expressions(vc, 'R', col, 'Dp')
    mel.connect_material_expressions(shallow, '', col, 'Sh')
    mel.connect_material_expressions(deep, '', col, 'Dc')
    mel.connect_material_expressions(cf, '', col, 'F')
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    op = custom(m, 'return saturate(max(lerp(0.02,0.94,saturate(Dp*3.0)),F));', ['Dp', 'F'], F1, -500, 900, 'water opacity')
    mel.connect_material_expressions(vc, 'R', op, 'Dp')
    mel.connect_material_expressions(cf, '', op, 'F')
    df=node(m, unreal.MaterialExpressionDepthFade, -250, 900)
    df.set_editor_property('fade_distance_default', 25.0)
    mel.connect_material_expressions(op, '', df, 'Opacity')
    mel.connect_material_property(df, '', MP.MP_OPACITY)
    rough = custom(m, 'return lerp(0.095,0.64,F);', ['F'], F1, -500, 1050)
    mel.connect_material_expressions(cf, '', rough, 'F')
    mel.connect_material_property(rough, '', MP.MP_ROUGHNESS)
    spec = node(m, unreal.MaterialExpressionConstant, -500, 1150); spec.set_editor_property('r', 0.5)
    mel.connect_material_property(spec, '', MP.MP_SPECULAR)
    finish(m)
    log('material M_TC_Sea', m.get_editor_property('shading_model'), m.get_editor_property('blend_mode'))


def pbr_master(name, world):
    """Simple PBR master. world=True: triplanar world projection (boxes, procedural huts); else mesh UVs."""
    m = new_material(name)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    m.set_editor_property('used_with_nanite', True)
    bc = texobj(m, 'BaseTex', TEX.get('weathered_planks', {}).get('color'), -1400, -300)
    nt = texobj(m, 'NormalTex', TEX.get('weathered_planks', {}).get('normal'), -1400, -150)
    at = texobj(m, 'ARMTex', TEX.get('weathered_planks', {}).get('arm'), -1400, 0)
    tile = scalar(m, 'Tiling', 1.0, -1400, 150)
    tint = vector(m, 'Tint', (1, 1, 1, 1), -1400, 250)
    ao = scalar(m, 'AOStrength', 1.0, -1400, 400)
    rs = scalar(m, 'RoughScale', 1.0, -1400, 500)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1400, 600)
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -1400, 700)
    wn = node(m, unreal.MaterialExpressionVertexNormalWS, -1400, 800)
    if world:
        samp = ('float3 b=pow(abs(N),4); b/=dot(b,1); float3 p=P*0.01/Tl;'
                'float4 x=Texture2DSample(TX,TXSampler,p.yz), y=Texture2DSample(TX,TXSampler,p.xz), z=Texture2DSample(TX,TXSampler,p.xy);'
                'float4 s=x*b.x+y*b.y+z*b.z;')
    else:
        samp = 'float4 s=Texture2DSample(TX,TXSampler,UV*Tl);'
    ins = ['TX', 'P', 'UV', 'N', 'Tl']

    def mk(code, out_t, x, y, tx):
        # every declared custom input must be connected: only declare K where the code reads it
        c = custom(m, code, ins + (['K'] if 'K' in code.replace('Tl', '') else []), out_t, x, y)
        mel.connect_material_expressions(tx, '', c, 'TX')
        mel.connect_material_expressions(wp, '', c, 'P')
        mel.connect_material_expressions(tc, '', c, 'UV')
        mel.connect_material_expressions(wn, '', c, 'N')
        mel.connect_material_expressions(tile, '', c, 'Tl')
        return c
    cc = mk(samp + 'return s.rgb*K.rgb;', F3, -800, -300, bc); mel.connect_material_expressions(tint, '', cc, 'K')
    mel.connect_material_property(cc, '', MP.MP_BASE_COLOR)
    if world:
        # world projection: a world-space normal from the three projections' tangent normals (whiteout blend)
        nc = mk(samp.replace('float4 s=x*b.x+y*b.y+z*b.z;', '') +
                'float2 tx=x.xy*2-1, ty=y.xy*2-1, tz=z.xy*2-1; float3 n=normalize(float3(0,tx.yx)*b.x*sign(N.x)+float3(ty.x,0,ty.y)*b.y*sign(N.y)+float3(tz.xy,0)*b.z+N*1);'
                'return n;', F3, -800, 0, nt)
        m.set_editor_property('tangent_space_normal', False)
    else:
        nc = mk(samp + 'float2 nxy=s.rg*2-1; return float3(nxy,sqrt(saturate(1-dot(nxy,nxy))));', F3, -800, 0, nt)
    mel.connect_material_property(nc, '', MP.MP_NORMAL)
    rc = mk(samp + 'return saturate(s.g*K.r);', F1, -800, 300, at); mel.connect_material_expressions(rs, '', rc, 'K')
    mel.connect_material_property(rc, '', MP.MP_ROUGHNESS)
    oc = mk(samp + 'return lerp(1,s.r,K.r);', F1, -800, 500, at); mel.connect_material_expressions(ao, '', oc, 'K')
    mel.connect_material_property(oc, '', MP.MP_AMBIENT_OCCLUSION)
    finish(m)
    log('material', name)
    return m


def instance(name, parent, tid, tiling=1.0, tint=(1, 1, 1, 1), ao=1.0, rough=1.0):
    path = ROOT + '/Materials/' + name
    mi = eal.load_asset(path) if eal.does_asset_exist(path) else \
        tools.create_asset(name, ROOT + '/Materials', unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent)
    t = TEX.get(tid, {})
    if t.get('color'): mel.set_material_instance_texture_parameter_value(mi, 'BaseTex', t['color'])
    if t.get('normal'): mel.set_material_instance_texture_parameter_value(mi, 'NormalTex', t['normal'])
    if t.get('arm'): mel.set_material_instance_texture_parameter_value(mi, 'ARMTex', t['arm'])
    mel.set_material_instance_scalar_parameter_value(mi, 'Tiling', tiling)
    mel.set_material_instance_scalar_parameter_value(mi, 'AOStrength', ao)
    mel.set_material_instance_scalar_parameter_value(mi, 'RoughScale', rough)
    mel.set_material_instance_vector_parameter_value(mi, 'Tint', unreal.LinearColor(*tint))
    eal.save_asset(path)
    log('instance', name)


def frond_material():
    m = new_material('M_TC_Frond')
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    m.set_editor_property('used_with_nanite', True)
    t = node(m, unreal.MaterialExpressionTextureSampleParameter2D, -1000, -200)
    t.set_editor_property('parameter_name', 'LeafTex')
    if TEX.get('frond', {}).get('color'): t.set_editor_property('texture', TEX['frond']['color'])
    tint = vector(m, 'Tint', (1, 1, 1, 1), -1000, 50)
    pr = node(m, unreal.MaterialExpressionPerInstanceRandom, -1000, 150)
    col = custom(m, 'float3 c=C.rgb*K.rgb; c*=lerp(0.82,1.12,R); c=lerp(c,c*float3(1.12,1.0,0.7),saturate(R*2-1.2)); return c;', ['C', 'K', 'R'], F3, -600, -200)
    mel.connect_material_expressions(t, 'RGB', col, 'C')
    mel.connect_material_expressions(tint, '', col, 'K')
    mel.connect_material_expressions(pr, '', col, 'R')
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    mel.connect_material_property(t, 'A', MP.MP_OPACITY_MASK)
    ss = custom(m, 'return C.rgb*float3(0.55,0.75,0.22);', ['C'], F3, -600, 100)
    mel.connect_material_expressions(t, 'RGB', ss, 'C')
    mel.connect_material_property(ss, '', MP.MP_SUBSURFACE_COLOR)
    r = node(m, unreal.MaterialExpressionConstant, -600, 250); r.set_editor_property('r', 0.68)
    mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    # wind: the frond hangs from its rachis root (UV u = 0); tips bob and flutter, phase from the instance position
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -1000, 350)
    op = node(m, unreal.MaterialExpressionObjectPositionWS, -1000, 450)
    tm = node(m, unreal.MaterialExpressionTime, -1000, 550)
    sw = scalar(m, 'Sway', 1.0, -1000, 650)
    wind = custom(m, 'float ph=dot(O.xy,float2(0.0013,0.0021)); float u=UV.x*UV.x; float s=sin(T*1.3+ph)*0.6+sin(T*2.9+ph*1.7)*0.25;'
                     'float fl=sin(T*9.0+ph*5+UV.y*6)*0.15*UV.x; return float3(s*7,s*5+fl*4,-abs(s)*10+fl*6)*u*S;',
                  ['UV', 'O', 'T', 'S'], F3, -600, 450)
    mel.connect_material_expressions(tc, '', wind, 'UV')
    mel.connect_material_expressions(op, '', wind, 'O')
    mel.connect_material_expressions(tm, '', wind, 'T')
    mel.connect_material_expressions(sw, '', wind, 'S')
    mel.connect_material_property(wind, '', MP.MP_WORLD_POSITION_OFFSET)
    finish(m)
    log('material M_TC_Frond')


# ------------------------------------------------------------------ meshes

MODELS = ['coast_rocks_01', 'coast_rocks_02', 'coast_rocks_05', 'coast_land_rocks_03', 'coastal_cliff_01', 'coastal_cliff_04',
          'sand_rocks_small_01', 'boulder_01', 'modular_wooden_pier', 'wooden_crate_01', 'wooden_crate_02', 'wooden_barrels_01',
          'wooden_bucket_01', 'wooden_lantern_01', 'fern_02', 'pachira_aquatica_01', 'calathea_orbifolia_01', 'anthurium_botany_01',
          'shrub_sorrel_01', 'grass_bermuda_01', 'island_tree_01', 'island_tree_02', 'dead_tree_trunk_02', 'lambis_shell', 'root_cluster_01']
SOLID = ('rock', 'cliff', 'boulder', 'pier', 'crate', 'barrel', 'trunk', 'bucket')
REPORT = {}


def mesh_info(sm):
    b = sm.get_bounding_box()
    mn, mx = b.min, b.max
    return {'path': sm.get_path_name(), 'min': [mn.x, mn.y, mn.z], 'max': [mx.x, mx.y, mx.z],
            'materials': len(sm.get_editor_property('static_materials'))}


def setup_mesh(sm, solid, nanite=True):
    sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    if nanite:
        try:
            ns = sm.get_editor_property('nanite_settings')
            ns.set_editor_property('enabled', True)
            try: ns.set_editor_property('preserve_area', True)
            except Exception: pass
            sub.set_nanite_settings(sm, ns, apply_changes=True)
        except Exception as e:
            log('nanite failed', sm.get_name(), e)
    if solid:
        try:
            bs = sm.get_editor_property('body_setup')
            if bs:
                bs.set_editor_property('collision_trace_flag', unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        except Exception as e:
            log('collision failed', sm.get_name(), e)
    eal.save_asset(sm.get_path_name().split('.')[0])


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
                setup_mesh(a, any(s in mid for s in SOLID))
                meshes.append(mesh_info(a))
        REPORT[mid] = meshes
        log('model', mid, len(meshes), 'meshes')


def import_palm():
    dest = ROOT + '/Meshes/palm'
    for f, n in (('palm_trunk.obj', 'SM_TC_PalmTrunk'), ('palm_frond.obj', 'SM_TC_PalmFrond')):
        import_files([os.path.join(GEN, f)], dest, n)
    for p in eal.list_assets(dest, recursive=True):
        a = eal.load_asset(p)
        if isinstance(a, unreal.StaticMesh):
            # fronds sway with world position offset: keep them off Nanite's rigid path
            setup_mesh(a, 'Trunk' in a.get_name(), nanite='Frond' not in a.get_name())
            REPORT.setdefault('palm', []).append(mesh_info(a))
    log('palm', REPORT.get('palm'))


def step(name, fn):
    try: fn()
    except Exception:
        log('FAILED', name, traceback.format_exc())


def load_textures():
    """materials-only runs: pick up the textures a previous run imported"""
    for p in eal.list_assets(ROOT + '/Textures', recursive=True):
        n = p.split('.')[-1]
        for slot in ('color', 'normal', 'arm'):
            if n.endswith('_' + slot) and n.startswith('T_'):
                TEX.setdefault(n[2:-len(slot) - 1], {})[slot] = eal.load_asset(p)
        if n == 'T_TC_Frond': TEX['frond'] = {'color': eal.load_asset(p)}


MATERIALS_ONLY = os.environ.get('TROPICAL_STEPS', '') == 'materials'
step('textures', load_textures if MATERIALS_ONLY else import_textures)
step('terrain', terrain_material)
step('water', water_material)
step('frond', frond_material)


def masters():
    uv = pbr_master('M_TC_UVPBR', False)
    wm = pbr_master('M_TC_WorldPBR', True)
    instance('MI_TC_PalmBark', uv, 'palm_tree_bark', 1.0)
    instance('MI_TC_PalmChar', uv, 'palm_tree_bark', 1.0, (0.08, 0.07, 0.06, 1), 1.0, 1.1)
    instance('MI_TC_Thatch', wm, 'thatch_roof_angled', 2.0, (1.15, 0.97, 0.74, 1))
    instance('MI_TC_Planks', wm, 'weathered_planks', 2.0)
    instance('MI_TC_Deck', wm, 'wood_floor_deck', 2.5)
    instance('MI_TC_Bamboo', wm, 'Bamboo001A', 1.2, (0.66, 0.5, 0.33, 1), 0.0)
    instance('MI_TC_Rope', wm, 'Rope002', 0.5, (1, 1, 1, 1), 0.0)
    instance('MI_TC_Rock', wm, 'seaside_rock', 4.0)
    instance('MI_TC_Sand', wm, 'coast_sand_01', 4.0)
    instance('MI_TC_Hull', wm, 'weathered_planks', 1.5, (0.55, 0.62, 0.66, 1))


step('masters', masters)
if not MATERIALS_ONLY:
    step('models', import_models)
    step('palm', import_palm)
with open(os.path.join(OUT, 'report.json'), 'w') as f:
    json.dump({'meshes': REPORT, 'log': LOG}, f, indent=1)
unreal.log('TROPICAL: done')
