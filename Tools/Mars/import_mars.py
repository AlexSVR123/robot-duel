"""MARS 2230 asset import (run headless):
  UnrealEditor-Cmd.exe RobotDuel.uproject -run=pythonscript -script="<this file>"
Reads the CC0 downloads in Saved/MarsDownloads (Tools/Mars/download_mars.py), imports them into /Game/Mars
(textures with correct colour spaces, scanned meshes with Nanite and complex collision) and builds the Mars
materials. Writes Saved/MarsImport/report.json. Safe to run again: assets are replaced, materials rebuilt.
MARS_STEPS=materials rebuilds only the materials from textures imported earlier."""
import json, os, traceback
import unreal

PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
# reuse the Coral Cove importer's helpers (texture import, custom-node and parameter builders)
_src = open(os.path.join(PROJ, 'Tools/Tropical/import_tropical.py'), encoding='utf-8').read()
exec(compile(_src[:_src.index('MATERIALS_ONLY =')], '<tropical-helpers>', 'exec'))

ROOT = '/Game/Mars'
MATS = ROOT + '/Materials'
DL = os.path.join(PROJ, 'Saved', 'MarsDownloads')
OUT = os.path.join(PROJ, 'Saved', 'MarsImport')
os.makedirs(OUT, exist_ok=True)
TEX = {}
LOG = []


def log(*a):
    s = ' '.join(str(x) for x in a)
    LOG.append(s)
    unreal.log('MARS: ' + s)


TEXTURES = ['cracked_red_ground', 'red_sand', 'red_laterite_soil_stones', 'tiger_rock', 'rock_wall_10',
            'damaged_concrete_floor', 'rusty_painted_metal', 'painted_metal_shutter', 'metal_plate_02',
            'rusty_corrugated_iron', 'concrete_panels', 'metal_grate_rusty', 'sandstone_cracks']
MODELS = ['namaqualand_cliff_01', 'namaqualand_cliff_02', 'namaqualand_boulder_02', 'namaqualand_boulder_04',
          'namaqualand_boulder_05', 'namaqualand_rocks_01', 'namaqualand_stones_01', 'moon_rock_01', 'moon_rock_03',
          'moon_rock_05', 'modular_industrial_pipes_01', 'concrete_road_barrier', 'utility_box_01', 'flood_lights',
          'barrel_03', 'modular_airduct_circular_01']
SOLID = ('cliff', 'boulder', 'rock', 'barrier', 'utility', 'barrel', 'pipes')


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


def load_textures():
    for p in eal.list_assets(ROOT + '/Textures', recursive=True):
        n = p.split('.')[-1]
        for slot in ('color', 'normal', 'arm'):
            if n.startswith('T_') and n.endswith('_' + slot):
                TEX.setdefault(n[2:-len(slot) - 1], {})[slot] = eal.load_asset(p)


HELP = ('struct MRN{ float h2(float2 p){return frac(sin(dot(p,float2(127.1,311.7)))*43758.5453);} '
        'float vn(float2 p){float2 i=floor(p),f=frac(p);f=f*f*(3-2*f);'
        'return lerp(lerp(h2(i),h2(i+float2(1,0)),f.x),lerp(h2(i+float2(0,1)),h2(i+1),f.x),f.y);} '
        'float fbm(float2 p){return vn(p)*.55+vn(p*2.13+3.1)*.3+vn(p*4.7+7.7)*.15;} }; MRN mrn; ')


# ------------------------------------------------------------------ terrain

def terrain_material():
    """Base layer compacted regolith; vertex colour R loose dust, G stony gravel, B rock, A worked pads."""
    m = new_material('M_MR_Terrain', MATS)
    L = [('Base', 'cracked_red_ground', 'BaseTile', 5.0), ('Loose', 'red_sand', 'LooseTile', 4.0),
         ('Grav', 'red_laterite_soil_stones', 'GravTile', 3.5), ('Rock', 'tiger_rock', 'RockTile', 7.0),
         ('Pad', 'damaged_concrete_floor', 'PadTile', 4.0)]
    objs, y = [], -900
    for key, tid, _, _ in L:
        for slot, suf in (('color', 'C'), ('normal', 'N'), ('arm', 'A')):
            objs.append((key + suf, texobj(m, key + suf, TEX.get(tid, {}).get(slot), -1600, y))); y += 120
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1600, y)
    vc = node(m, unreal.MaterialExpressionVertexColor, -1600, y + 120)
    tiles = [(k, scalar(m, tn, tv, -1400, y + 240 + i * 80)) for i, (k, _, tn, tv) in enumerate(L)]
    names = [n for n, _ in objs] + ['P', 'W', 'WA'] + [k + 'T' for k, _ in tiles]
    keys = [k for k, _, _, _ in L]
    pro = ('float2 xy=P.xy*0.01; float m1=mrn.fbm(xy*0.021), m2=mrn.vn(xy*0.13+7.3);'
           'float2 uv[5]={xy/BaseT, xy/LooseT, xy/GravT, xy/RockT, xy/PadT};'
           'float2 uv2[5]; for(int i=0;i<5;i++) uv2[i]=uv[i]*0.31+float2(0.37,0.71);'
           'float wt[5]; wt[1]=W.r; wt[2]=W.g; wt[3]=W.b; wt[4]=WA; wt[0]=saturate(1-W.r-W.g-W.b-WA);'
           'float macro=lerp(0.84,1.12,m1)*lerp(0.95,1.04,m2);')

    def S(k, i, suf):
        return ('lerp(Texture2DSample({k}{s},View.MaterialTextureBilinearWrapedSampler,uv[{i}]),Texture2DSample({k}{s},View.MaterialTextureBilinearWrapedSampler,uv2[{i}]),0.4)'
                .format(k=k, s=suf, i=i))
    hw = ''.join('float3 c{i}={s}.rgb; float h{i}v=dot(c{i},float3(0.3,0.59,0.11));'.format(i=i, s=S(k, i, 'C')) for i, k in enumerate(keys))
    hw += ('float ww[5]; float tot=0; for(int j=0;j<5;j++){float hh=(j==0?h0v:j==1?h1v:j==2?h2v:j==3?h3v:h4v);'
           'ww[j]=pow(saturate(wt[j]*1.6+hh*wt[j]*1.3-0.05),2.4)+1e-4*wt[j]; tot+=ww[j];} for(int j2=0;j2<5;j2++) ww[j2]/=max(tot,1e-4);')
    # grade every scan into one Mars palette: iron-oxide ochre dust, darker basalt grit, rust-stained concrete
    grade = ('float3 mars(float3 c,float3 k,float s){float l=dot(c,float3(.3,.59,.11));return lerp(l.xxx,c,s)*k;}')
    col = ('c0=lerp(dot(c0,float3(.3,.59,.11)).xxx,c0,.55)*float3(1.32,.78,.5);'
           'c1=lerp(dot(c1,float3(.3,.59,.11)).xxx,c1,.6)*float3(1.28,.74,.46);'
           'c2=lerp(dot(c2,float3(.3,.59,.11)).xxx,c2,.5)*float3(1.05,.66,.46);'
           'c3=lerp(dot(c3,float3(.3,.59,.11)).xxx,c3,.35)*float3(.98,.6,.42);'
           'c4=lerp(dot(c4,float3(.3,.59,.11)).xxx,c4,.2)*float3(1.05,.82,.68);'
           'float3 col=c0*ww[0]+c1*ww[1]+c2*ww[2]+c3*ww[3]+c4*ww[4];'
           'float dust=saturate(mrn.fbm(xy*0.06)*1.6-0.55)*(1-ww[3])*0.35;'
           'col=lerp(col,float3(.5,.26,.13),dust);'
           # dark basaltic sand sheets and bright fines: the big colour contrast of a real Martian floor
           'float basalt=saturate((mrn.fbm(xy*0.0065+11.3)-0.5)*4.5)*(1-ww[4]);'
           'col=lerp(col,float3(.12,.08,.065),basalt*0.62);'
           'float fines=saturate((mrn.fbm(xy*0.011+4.1)-0.6)*4)*(ww[1]+ww[0]*0.5);'
           'col=lerp(col,col*float3(1.25,1.08,.92),fines);'
           'return col*macro;')
    code_col = pro + hw + col
    code_nrm = pro + hw + ''.join('float2 n{i}={s}.rg*2-1;'.format(i=i, s=S(k, i, 'N')) for i, k in enumerate(keys)) + \
        'float2 nxy=(n0*ww[0]+n1*ww[1]*.8+n2*ww[2]*1.1+n3*ww[3]*1.2+n4*ww[4])*0.85; return normalize(float3(nxy,sqrt(saturate(1-dot(nxy,nxy)))+0.04));'
    code_rgh = pro + hw + ''.join('float r{i}={s}.g;'.format(i=i, s=S(k, i, 'A')) for i, k in enumerate(keys)) + \
        'float r=r0*ww[0]+r1*ww[1]+r2*ww[2]+r3*ww[3]*0.95+r4*ww[4]*0.9; return saturate(lerp(0.72,1.0,r));'
    code_ao = pro + hw + ''.join('float a{i}={s}.r;'.format(i=i, s=S(k, i, 'A')) for i, k in enumerate(keys)) + \
        'return saturate(a0*ww[0]+a1*ww[1]+a2*ww[2]+a3*ww[3]+a4*ww[4]);'
    for i, (code, prop, t) in enumerate(((code_col, MP.MP_BASE_COLOR, F3), (code_nrm, MP.MP_NORMAL, F3), (code_rgh, MP.MP_ROUGHNESS, F1), (code_ao, MP.MP_AMBIENT_OCCLUSION, F1))):
        c = custom(m, HELP + code, names, t, -700, -300 + i * 300, 'mars terrain')
        for n, o in objs: mel.connect_material_expressions(o, '', c, n)
        mel.connect_material_expressions(wp, '', c, 'P')
        mel.connect_material_expressions(vc, '', c, 'W')
        mel.connect_material_expressions(vc, 'A', c, 'WA')
        for k, s in tiles: mel.connect_material_expressions(s, '', c, k + 'T')
        mel.connect_material_property(c, '', prop)
    finish(m)
    log('material M_MR_Terrain')


# ------------------------------------------------------------------ surfaces with wear and dust

def surface_master(name, world):
    """PBR master shared by every Mars structure. Params: BaseTex/NormalTex/ARMTex, Tiling, Tint, Desat
    (grey the scan before tinting), Metal, RoughScale; Wear + WearTex (paint burnt off down to bare metal at
    cavities and in noisy patches); Dust + DustColor (regolith settles on up-facing faces, in cavities and in a
    band at the foot of the object)."""
    m = new_material(name, MATS)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    m.set_editor_property('used_with_nanite', True)
    bc = texobj(m, 'BaseTex', TEX.get('rusty_painted_metal', {}).get('color'), -1500, -400)
    nt = texobj(m, 'NormalTex', TEX.get('rusty_painted_metal', {}).get('normal'), -1500, -250)
    at = texobj(m, 'ARMTex', TEX.get('rusty_painted_metal', {}).get('arm'), -1500, -100)
    wt = texobj(m, 'WearTex', TEX.get('metal_plate_02', {}).get('color'), -1500, 50)
    P = {
        'Tl': scalar(m, 'Tiling', 1.0, -1500, 200), 'K': vector(m, 'Tint', (1, 1, 1, 1), -1500, 280),
        'Ds': scalar(m, 'Desat', 0.0, -1500, 380), 'Mt': scalar(m, 'Metal', 0.0, -1500, 460),
        'Rs': scalar(m, 'RoughScale', 1.0, -1500, 540), 'Wr': scalar(m, 'Wear', 0.0, -1500, 620),
        'Du': scalar(m, 'Dust', 0.4, -1500, 700), 'DC': vector(m, 'DustColor', (0.5, 0.27, 0.15, 1), -1500, 780),
        'AOs': scalar(m, 'AOStrength', 1.0, -1500, 880),
    }
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1500, 960)
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -1500, 1040)
    wn = node(m, unreal.MaterialExpressionVertexNormalWS, -1500, 1120)
    op = node(m, unreal.MaterialExpressionObjectPositionWS, -1500, 1200)
    ob = node(m, unreal.MaterialExpressionObjectBounds, -1500, 1280)
    if world:
        samp = ('float3 b=pow(abs(N),4); b/=dot(b,1); float3 p=P*0.01/Tl;'
                'float4 x=Texture2DSample(TX,TXSampler,p.yz), y=Texture2DSample(TX,TXSampler,p.xz), z=Texture2DSample(TX,TXSampler,p.xy);'
                'float4 s=x*b.x+y*b.y+z*b.z;')
        wsamp = ('float4 wx=Texture2DSample(WT,WTSampler,p.yz*1.7), wy=Texture2DSample(WT,WTSampler,p.xz*1.7), wz=Texture2DSample(WT,WTSampler,p.xy*1.7);'
                 'float4 ws=wx*b.x+wy*b.y+wz*b.z;')
    else:
        samp = 'float4 s=Texture2DSample(TX,TXSampler,UV*Tl);'
        wsamp = 'float4 ws=Texture2DSample(WT,WTSampler,UV*Tl*1.7);'
    # masks: AO-texture cavities, world noise, up-facing faces and the foot band
    masks = ('float2 q=P.xy*0.01; float3 pm=P*0.01; float n1=mrn.fbm(q*0.35+pm.z*0.21), n2=mrn.fbm(q*2.3+pm.z*1.7+5.1);'
             'float up=saturate((N.z-0.3)*2.2); float foot=saturate(1-(P.z-(O.z-B.z*0.5))/140.0);'
             'float wear=saturate((n1*0.55+n2*0.45)*1.9+cav*0.9-1.55+Wr*1.1)*step(0.001,Wr);'
             'float dust=saturate(up*Du*(0.45+0.9*n2)+cav*Du*0.45+foot*Du*(0.55+0.5*n1)+Du*0.1);')
    ins = ['TX', 'P', 'UV', 'N', 'O', 'B'] + list(P.keys())

    def mk(code, out_t, x, y, tx, extra=None):
        c = custom(m, HELP + code, ins + (['AT'] if 'AT,' in code or 'AT)' in code else []) + (['WT'] if 'WT,' in code else []), out_t, x, y)
        mel.connect_material_expressions(tx, '', c, 'TX')
        for nm, nd in (('P', wp), ('UV', tc), ('N', wn), ('O', op), ('B', ob)): mel.connect_material_expressions(nd, '', c, nm)
        for k, v in P.items(): mel.connect_material_expressions(v, '', c, k)
        if 'AT,' in code or 'AT)' in code: mel.connect_material_expressions(at, '', c, 'AT')
        if 'WT,' in code: mel.connect_material_expressions(wt, '', c, 'WT')
        return c
    # AO sample shared by all outputs (cavities drive wear and dust)
    aos = samp.replace('TX,TXSampler', 'AT,ATSampler').replace('float4 x=', 'float4 ax=').replace(', y=', ', ay=').replace(', z=', ', az=') \
        .replace('float4 s=x*b.x+y*b.y+z*b.z;', 'float4 a4=ax*b.x+ay*b.y+az*b.z;').replace('float4 s=Texture2DSample', 'float4 a4=Texture2DSample')
    if world: aos = aos.replace('float3 b=pow(abs(N),4); b/=dot(b,1); float3 p=P*0.01/Tl;', '')
    head = samp + aos + 'float cav=saturate((1-a4.r)*1.6);' + masks
    col = mk(head + wsamp + 'float3 c=s.rgb; float l=dot(c,float3(.3,.59,.11)); c=lerp(c,l.xxx,Ds)*K.rgb;'
             'c*=lerp(0.9,1.08,n1); float3 bare=lerp(dot(ws.rgb,float3(.3,.59,.11)).xxx,ws.rgb,.4)*float3(.78,.74,.7);'
             'c=lerp(c,bare,wear); c=lerp(c,DC.rgb*lerp(.85,1.1,n2),dust); return c;', F3, -800, -400, bc)
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    if world:
        nrm = mk(samp.replace('float4 s=x*b.x+y*b.y+z*b.z;', '') + aos + 'float cav=saturate((1-a4.r)*1.6);' + masks +
                 'float2 tx=x.xy*2-1, ty=y.xy*2-1, tz=z.xy*2-1; float k=1-dust*0.6;'
                 'float3 n=normalize(float3(0,tx.yx)*b.x*sign(N.x)*k+float3(ty.x,0,ty.y)*b.y*sign(N.y)*k+float3(tz.xy,0)*b.z*k+N);'
                 'return n;', F3, -800, -100, nt)
        m.set_editor_property('tangent_space_normal', False)
    else:
        nrm = mk(head + 'float2 nxy=(s.rg*2-1)*(1-dust*0.6); return float3(nxy,sqrt(saturate(1-dot(nxy,nxy))));', F3, -800, -100, nt)
    mel.connect_material_property(nrm, '', MP.MP_NORMAL)
    rgh = mk(samp.replace('TX,TXSampler', 'AT,ATSampler') + aos + 'float cav=saturate((1-a4.r)*1.6);' + masks +
             'float r=saturate(s.g*Rs); r=lerp(r,0.42,wear*0.8); return lerp(r,0.96,dust);', F1, -800, 200, at)
    mel.connect_material_property(rgh, '', MP.MP_ROUGHNESS)
    met = mk(samp.replace('TX,TXSampler', 'AT,ATSampler') + aos + 'float cav=saturate((1-a4.r)*1.6);' + masks +
             'float mt=max(Mt*saturate(s.b+0.4),wear*0.92); return mt*(1-dust);', F1, -800, 450, at)
    mel.connect_material_property(met, '', MP.MP_METALLIC)
    ao = mk(samp.replace('TX,TXSampler', 'AT,ATSampler') + 'return lerp(1,s.r,AOs);', F1, -800, 700, at)
    mel.connect_material_property(ao, '', MP.MP_AMBIENT_OCCLUSION)
    finish(m)
    log('material', name)
    return m


def surface(name, parent, tid, tiling, tint, desat=0.0, metal=0.0, wear=0.0, dust=0.4, rough=1.0, wear_tid='metal_plate_02', dust_col=(0.5, 0.27, 0.15)):
    path = MATS + '/' + name
    mi = eal.load_asset(path) if eal.does_asset_exist(path) else \
        tools.create_asset(name, MATS, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent)
    t = TEX.get(tid, {})
    for slot, pn in (('color', 'BaseTex'), ('normal', 'NormalTex'), ('arm', 'ARMTex')):
        if t.get(slot): mel.set_material_instance_texture_parameter_value(mi, pn, t[slot])
    if TEX.get(wear_tid, {}).get('color'): mel.set_material_instance_texture_parameter_value(mi, 'WearTex', TEX[wear_tid]['color'])
    for pn, v in (('Tiling', tiling), ('Desat', desat), ('Metal', metal), ('Wear', wear), ('Dust', dust), ('RoughScale', rough)):
        mel.set_material_instance_scalar_parameter_value(mi, pn, v)
    mel.set_material_instance_vector_parameter_value(mi, 'Tint', unreal.LinearColor(*tint, 1))
    mel.set_material_instance_vector_parameter_value(mi, 'DustColor', unreal.LinearColor(*dust_col, 1))
    eal.save_asset(path)
    log('instance', name)
    return mi


def lamp_material():
    """Emissive lamp lens / indicator. BlinkRate 0 = steady; otherwise a short flash, phase from its position."""
    m = new_material('M_MR_Lamp', MATS)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    col = vector(m, 'Color', (0.6, 0.85, 1.0, 1), -900, 0)
    st = scalar(m, 'Strength', 6.0, -900, 120)
    br = scalar(m, 'BlinkRate', 0.0, -900, 200)
    tm = node(m, unreal.MaterialExpressionTime, -900, 280)
    op = node(m, unreal.MaterialExpressionObjectPositionWS, -900, 360)
    e = custom(m, 'float ph=frac(dot(O.xy,float2(0.00071,0.00113))); float b=Br>0?pow(saturate(sin((T*Br+ph)*6.2831)),24):1; return C.rgb*S*lerp(0.04,1,b);',
               ['C', 'S', 'Br', 'T', 'O'], F3, -500, 0)
    for nm, nd in (('C', col), ('S', st), ('Br', br), ('T', tm), ('O', op)): mel.connect_material_expressions(nd, '', e, nm)
    mel.connect_material_property(e, '', MP.MP_EMISSIVE_COLOR)
    bc = custom(m, 'return C.rgb*0.08;', ['C'], F3, -500, 200); mel.connect_material_expressions(col, '', bc, 'C')
    mel.connect_material_property(bc, '', MP.MP_BASE_COLOR)
    r = node(m, unreal.MaterialExpressionConstant, -500, 300); r.set_editor_property('r', 0.3)
    mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    finish(m)
    log('material M_MR_Lamp')


def coil_material():
    """Mass-driver coil windings: copper with an emissive charge level per instance (custom data 0)."""
    m = new_material('M_MR_Coil', MATS)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    cd = node(m, unreal.MaterialExpressionPerInstanceCustomData, -900, 0)
    cd.set_editor_property('data_index', 0)
    col = vector(m, 'Glow', (0.35, 0.75, 1.0, 1), -900, 150)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -900, 300)
    e = custom(m, HELP + 'return G.rgb*pow(saturate(D),1.6)*18;', ['D', 'G'], F3, -500, 0)
    mel.connect_material_expressions(cd, '', e, 'D'); mel.connect_material_expressions(col, '', e, 'G')
    mel.connect_material_property(e, '', MP.MP_EMISSIVE_COLOR)
    bc = custom(m, HELP + 'float n=mrn.fbm(P.xy*0.003+P.z*0.002); return lerp(float3(.32,.13,.06),float3(.55,.28,.14),n)*lerp(1,.55,saturate(P.z*0.0002));', ['P'], F3, -500, 200)
    mel.connect_material_expressions(wp, '', bc, 'P')
    mel.connect_material_property(bc, '', MP.MP_BASE_COLOR)
    mt = node(m, unreal.MaterialExpressionConstant, -500, 350); mt.set_editor_property('r', 0.85)
    mel.connect_material_property(mt, '', MP.MP_METALLIC)
    r = node(m, unreal.MaterialExpressionConstant, -500, 420); r.set_editor_property('r', 0.45)
    mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    finish(m)
    log('material M_MR_Coil')


def tracks_material():
    """Masked wheel and track ruts for a 3 m ribbon (UV x across in metres, y along): two tread lines with chevrons."""
    m = new_material('M_MR_Tracks', MATS)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -900, 120)
    mask = custom(m, HELP + 'float u=UV.x, v=UV.y; float r1=step(abs(u-0.55),0.32), r2=step(abs(u-2.45),0.32);'
                  'float ch=step(0.42,frac(v*2.6+abs(frac(u+0.5)-0.5)*1.4)); float br=mrn.fbm(P.xy*0.02);'
                  'float fade=saturate(mrn.fbm(float2(v*0.05,3.3))*2.4-0.7); return (r1+r2)*lerp(0.55,1,ch)*fade*step(0.36,br+0.25);',
                  ['UV', 'P'], F1, -500, 0)
    mel.connect_material_expressions(tc, '', mask, 'UV'); mel.connect_material_expressions(wp, '', mask, 'P')
    mel.connect_material_property(mask, '', MP.MP_OPACITY_MASK)
    bc = custom(m, HELP + 'return lerp(float3(.2,.1,.055),float3(.28,.15,.085),mrn.fbm(P.xy*0.05));', ['P'], F3, -500, 200)
    mel.connect_material_expressions(wp, '', bc, 'P'); mel.connect_material_property(bc, '', MP.MP_BASE_COLOR)
    nr = custom(m, 'float c=sin(UV.y*16.3+abs(frac(UV.x+0.5)-0.5)*9); return normalize(float3(0,c*0.35,1));', ['UV'], F3, -500, 350)
    mel.connect_material_expressions(tc, '', nr, 'UV'); mel.connect_material_property(nr, '', MP.MP_NORMAL)
    r = node(m, unreal.MaterialExpressionConstant, -500, 480); r.set_editor_property('r', 0.97)
    mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    finish(m)
    log('material M_MR_Tracks')


# ------------------------------------------------------------------ meshes

REPORT = {}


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


def scan_instances(uv):
    """Rocks: rebuild each scan's own texture set on the Mars surface master (ochre grade, dust on top)."""
    for mid in MODELS:
        if not any(s in mid for s in ('cliff', 'boulder', 'rock', 'stones')): continue
        found = {}
        for p in eal.list_assets(ROOT + '/Meshes/' + mid, recursive=True):
            a = eal.load_asset(p)
            if isinstance(a, unreal.Texture2D):
                n = a.get_name().lower()
                if 'diff' in n or 'color' in n or 'albedo' in n: found['color'] = a
                elif 'nor' in n: found['normal'] = a
                elif 'arm' in n or 'rough' in n: found['arm'] = a
        if 'color' not in found: log('no textures for', mid); continue
        TEX['scan_' + mid] = found
        moon = 'moon' in mid
        mi = surface('MI_MR_Scan_' + mid, uv, 'scan_' + mid, 1.0, (0.92, 0.5, 0.3) if moon else (1.02, 0.6, 0.38),
                     desat=0.75 if moon else 0.5, dust=0.55, rough=1.0)
        # assign it to the meshes so a plain placement already looks Martian
        for p in eal.list_assets(ROOT + '/Meshes/' + mid, recursive=True):
            a = eal.load_asset(p)
            if isinstance(a, unreal.StaticMesh):
                for i in range(len(a.get_editor_property('static_materials'))): a.set_material(i, mi)
                eal.save_asset(p.split('.')[0])


def step(name, fn):
    try: fn()
    except Exception:
        log('FAILED', name, traceback.format_exc())


MATERIALS_ONLY = os.environ.get('MARS_STEPS', '') == 'materials'
step('textures', load_textures if MATERIALS_ONLY else import_textures)
if not MATERIALS_ONLY: step('models', import_models)
step('terrain', terrain_material)
step('lamp', lamp_material)
step('coil', coil_material)
step('tracks', tracks_material)


def masters():
    wm = surface_master('M_MR_World', True)
    uv = surface_master('M_MR_UV', False)
    # structures: off-white station panels, safety orange, gunmetal, bare steel, rusted cladding, concrete
    surface('MI_MR_PaintWhite', wm, 'metal_plate_02', 3.0, (0.86, 0.84, 0.8), desat=1.0, wear=0.5, dust=0.32, rough=1.1)
    surface('MI_MR_PaintOrange', wm, 'painted_metal_shutter', 2.0, (0.95, 0.36, 0.09), desat=0.95, wear=0.5, dust=0.3)
    surface('MI_MR_PaintGrey', wm, 'metal_plate_02', 3.0, (0.36, 0.37, 0.38), desat=1.0, wear=0.4, dust=0.45)
    surface('MI_MR_PaintTeal', wm, 'painted_metal_shutter', 2.0, (0.16, 0.36, 0.38), desat=1.0, wear=0.5, dust=0.3)
    surface('MI_MR_Steel', wm, 'metal_plate_02', 2.0, (0.6, 0.58, 0.55), desat=0.8, metal=0.9, dust=0.35, rough=0.95)
    surface('MI_MR_Rust', wm, 'rusty_corrugated_iron', 2.2, (0.9, 0.66, 0.5), desat=0.25, dust=0.5, wear_tid='rusty_corrugated_iron')
    surface('MI_MR_Cladding', wm, 'rusty_corrugated_iron', 1.6, (0.72, 0.7, 0.66), desat=1.0, wear=0.62, dust=0.5, wear_tid='rusty_corrugated_iron')
    surface('MI_MR_Concrete', wm, 'concrete_panels', 3.0, (0.86, 0.72, 0.62), desat=0.65, dust=0.65)
    surface('MI_MR_Grate', wm, 'metal_grate_rusty', 1.2, (0.74, 0.58, 0.48), desat=0.3, metal=0.6, dust=0.4)
    # geology: banded basalt, a second cliff stone, cross-bedded sandstone
    surface('MI_MR_Rock', wm, 'tiger_rock', 7.0, (0.86, 0.47, 0.28), desat=0.55, dust=0.5, rough=1.05)
    surface('MI_MR_Rock2', wm, 'rock_wall_10', 6.0, (0.8, 0.44, 0.26), desat=0.6, dust=0.55)
    surface('MI_MR_Strata', wm, 'sandstone_cracks', 9.0, (0.95, 0.55, 0.33), desat=0.5, dust=0.5)
    surface('MI_MR_Regolith', wm, 'red_sand', 4.0, (1.2, 0.68, 0.42), desat=0.6, dust=0.2)
    if not MATERIALS_ONLY: scan_instances(uv)


step('masters', masters)
with open(os.path.join(OUT, 'report.json'), 'w') as f:
    json.dump({'meshes': REPORT, 'log': LOG}, f, indent=1)
unreal.log('MARS: done')
