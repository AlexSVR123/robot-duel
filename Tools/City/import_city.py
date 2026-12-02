"""Sunshine City: Afterlight texture import and materials (run headless):
  UnrealEditor-Cmd.exe RobotDuel.uproject -run=pythonscript -script="<this file>"
Reads the CC0 downloads in Saved/CityDownloads (download_city.py), imports them into /Game/City/Textures and
builds the city's materials in /Game/City/Materials. The city reuses the Alesino texture sets, leaf atlas and
wind (MPC_Autumn, driven by ARobotAutumnWind), so /Game/Alesino has to be there first.
CITY_STEPS=materials rebuilds only the materials. The meshes come afterwards: -ExecCmds="rd.CityImport quit".

Vertex data the materials read is described in Tools/City/citylib.py (surfaces) and city_growth.py (foliage)."""
import json, os, traceback
import unreal

PROJ = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
_src = open(os.path.join(PROJ, 'Tools/Alesino/import_alesino.py'), encoding='utf-8').read()
exec(compile(_src[:_src.rindex('\nMATERIALS_ONLY =')], '<alesino-helpers>', 'exec'))

load_textures()                      # the Alesino sets, by id
AL_MATS = MATS
MPC = eal.load_asset(AL_MATS + '/MPC_Autumn')
ROOT = '/Game/City'
MATS = ROOT + '/Materials'
DL = os.path.join(PROJ, 'Saved', 'CityDownloads')
GEN = os.path.join(PROJ, 'Saved', 'CityGenerated', 'textures')
OUT = os.path.join(PROJ, 'Saved', 'CityImport')
os.makedirs(OUT, exist_ok=True)
SETS = ['precast_concrete_wall', 'concrete_wall_008', 'concrete_debris', 'green_metal_rust', 'rusty_metal_02', 'road_damaged',
        'overgrown_concrete_pavers', 'concrete_moss', 'roots']
GENERATED = {}
LOG = []


def log(*a):
    s = ' '.join(str(x) for x in a)
    LOG.append(s)
    unreal.log('CITY: ' + s)


def T(tid, slot): return TEX.get(tid, {}).get(slot)


def surface_master():
    """Everything built: panels, concrete, metal, floors. UV0 is metres. Vertex colour R grime, G damp, B shade.
    Params: BaseTex / NormalTex / ARMTex, Tile, Tint, Desat, Bright, Metal, RoughScale, RoughAdd, Moss (how readily
    moss takes on it), Grime, GrimeColor, Wet, and for cladding: Joints (0 = one skin, 1 = hung panels), JointU /
    JointV (the panel module in metres) and PanelVary (how much one panel's tone differs from the next).
    Moss grows in patches where the mesh says it is damp, on upward faces first and along the joints; grime runs
    down in streaks; rain darkens what faces the sky; the joints are open, dark and a little mossy."""
    m = new_material('M_SC_Surface', MATS)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    d0 = TEX.get('concrete_wall_008', {})
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -1900, -700)
    objs = [('BC', texobj(m, 'BaseTex', d0.get('color'), -1700, -700)), ('NT', texobj(m, 'NormalTex', d0.get('normal'), -1700, -580)),
            ('AT', texobj(m, 'ARMTex', d0.get('arm'), -1700, -460)), ('MC', texobj(m, 'MossTex', T('concrete_moss', 'color'), -1700, -340))]
    P = {'Tl': scalar(m, 'Tile', 2.5, -1700, 0), 'K': vector(m, 'Tint', (1, 1, 1, 1), -1700, 80), 'Ds': scalar(m, 'Desat', 0.0, -1700, 180),
         'Br': scalar(m, 'Bright', 1.0, -1700, 260), 'Mt': scalar(m, 'Metal', 0.0, -1700, 340), 'Rs': scalar(m, 'RoughScale', 1.0, -1700, 420),
         'Ra': scalar(m, 'RoughAdd', 0.0, -1700, 500), 'Mo': scalar(m, 'Moss', 0.7, -1700, 580), 'Gr': scalar(m, 'Grime', 0.7, -1700, 660),
         'GC': vector(m, 'GrimeColor', (0.16, 0.14, 0.11, 1), -1700, 740), 'Wt': scalar(m, 'Wet', 0.6, -1700, 840), 'Wet': mpc(m, 'Wet', -1700, 920),
         'Jn': scalar(m, 'Joints', 0.0, -1700, 1000), 'JU': scalar(m, 'JointU', 2.0, -1700, 1080), 'JV': scalar(m, 'JointV', 1.2, -1700, 1160),
         'PV': scalar(m, 'PanelVary', 0.07, -1700, 1240)}
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1700, 1320)
    wn = node(m, unreal.MaterialExpressionVertexNormalWS, -1700, 1400)
    vc = node(m, unreal.MaterialExpressionVertexColor, -1700, 1480)
    names = [k for k, _ in objs] + ['UV', 'P', 'N', 'W'] + list(P.keys())
    pro = ('float2 uv=UV/max(Tl,0.01); float3 p=P*0.01; float4 s=Texture2DSample(BC,{ws},uv);'
           'float n1=fan.fbm(float2(p.x+p.y*0.7,p.z)*0.55), n2=fan.vn(float2((p.x+p.y)*2.3,p.z*0.13)), n3=fan.vn(float2(p.x-p.y,p.z)*3.7+1.3);'
           'float up=saturate(N.z);'
           # the cladding module: distance to the nearest joint (m), a tone of its own for every panel
           'float2 jm=float2(max(JU,0.05),max(JV,0.05)); float2 ju=UV/jm; float2 jd=(0.5-abs(frac(ju)-0.5))*jm;'
           'float fw=max(max(abs(ddx(UV.x)),abs(ddy(UV.x))),max(abs(ddx(UV.y)),abs(ddy(UV.y))));'
           'float jw=max(0.014,fw*1.15); float joint=saturate(Jn)*(1.0-smoothstep(jw*0.35,jw,min(jd.x,jd.y)))*saturate(0.024/jw);'
           'float ptone=(fan.h2(floor(ju)+17.0)-0.5)*2.0*PV*saturate(Jn);'
           'float moss=saturate(Mo)*saturate((W.g*(0.42+0.6*up)+(n1-0.5)*1.15+(n3-0.5)*0.45+joint*0.35*W.g-0.60)*3.2);'
           'float grime=saturate(Gr)*saturate(W.r*1.1+(n2-0.55)*1.1*saturate(W.r*2.5+0.25)*(1.0-up)+(n1-0.5)*0.35);'
           'float wet=saturate(Wet*Wt)*(0.3+0.7*up);').format(ws=WS)
    col = (pro + 'float3 c=s.rgb; float l=dot(c,float3(.3,.59,.11)); c=lerp(c,l.xxx,Ds)*K.rgb*Br; c*=lerp(0.9,1.06,n1)*(1.0+ptone);'
           'c=lerp(c,GC.rgb*(0.6+0.8*l),grime*0.78); c*=lerp(1.0,0.42,joint);'
           'float3 mc=Texture2DSample(MC,{ws},p.xy*0.45+p.z*0.31).rgb*float3(0.5,0.62,0.4); c=lerp(c,mc*(0.55+0.6*n3),moss*0.9);'
           'c*=lerp(0.55,1.0,W.b); c*=lerp(1.0,0.8,wet); return c;').format(ws=WS)
    nrm = (pro + 'float2 t=Texture2DSample(NT,{ws},uv).rg*2-1; t*=(1.0-0.6*moss); return float3(t,sqrt(saturate(1-dot(t,t))));').format(ws=WS)
    rgh = (pro + 'float r=saturate(Texture2DSample(AT,{ws},uv).g*Rs+Ra); r=lerp(r,0.9,grime*0.6); r=lerp(r,0.92,max(moss,joint)); return lerp(r,r*0.45+0.04,wet);').format(ws=WS)
    met = (pro + 'return Mt*saturate(Texture2DSample(AT,{ws},uv).b+0.35)*(1.0-moss)*(1.0-grime*0.6);').format(ws=WS)
    ao = (pro + 'return Texture2DSample(AT,{ws},uv).r*lerp(0.55,1.0,W.b)*lerp(1.0,0.5,joint);').format(ws=WS)
    for i, (code, prop, t2) in enumerate(((col, MP.MP_BASE_COLOR, F3), (nrm, MP.MP_NORMAL, F3), (rgh, MP.MP_ROUGHNESS, F1), (met, MP.MP_METALLIC, F1), (ao, MP.MP_AMBIENT_OCCLUSION, F1))):
        c = custom(m, HELP + code, names, t2, -700, -600 + i * 300, 'city surface')
        for n, o in objs: mel.connect_material_expressions(o, '', c, n)
        wire(m, c, (('UV', tc, ''), ('P', wp, ''), ('N', wn, ''), ('W', vc, '')))
        for k, v in P.items(): mel.connect_material_expressions(v, '', c, k)
        mel.connect_material_property(c, '', prop)
    finish(m)
    log('material M_SC_Surface')
    return m


def glass_master():
    """architectural glass decades unwashed: a dark pane that still mirrors the sky where the dirt lets it.
    Vertex colour R dirt, G algae creeping up from the sill."""
    m = new_material('M_SC_Glass', MATS)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    P = {'K': vector(m, 'Tint', (0.018, 0.03, 0.034, 1), -1200, -300), 'Dt': scalar(m, 'Dirt', 0.8, -1200, -200)}
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1200, -100)
    vc = node(m, unreal.MaterialExpressionVertexColor, -1200, 0)
    ins = ['P', 'W'] + list(P.keys())
    pro = ('float3 p=P*0.01; float n1=fan.fbm(float2(p.x+p.y,p.z)*0.9), n2=fan.vn(float2((p.x+p.y)*3.1,p.z*0.2));'
           'float d=saturate(Dt)*saturate(W.r*0.9+(n1-0.45)*0.9+(n2-0.5)*0.35); float al=saturate(W.g*1.6+(n1-0.5)*0.8-0.35);')
    def mk(code, t, x, y):
        c = custom(m, HELP + pro + code, ins, t, x, y)
        wire(m, c, (('P', wp, ''), ('W', vc, '')))
        for k, v in P.items(): mel.connect_material_expressions(v, '', c, k)
        return c
    mel.connect_material_property(mk('float3 c=lerp(K.rgb,float3(0.2,0.2,0.17),d*0.7); return lerp(c,float3(0.06,0.1,0.04),al*0.8);', F3, -500, -300), '', MP.MP_BASE_COLOR)
    mel.connect_material_property(mk('return lerp(0.06,0.8,saturate(d*1.1+al));', F1, -500, -100), '', MP.MP_ROUGHNESS)
    mel.connect_material_property(mk('return lerp(0.7,0.3,d);', F1, -500, 60), '', MP.MP_SPECULAR)
    finish(m)
    log('material M_SC_Glass')
    return m


FOL_RAMP = ('float3 c=float3(0.050,0.098,0.034); c=lerp(c,float3(0.105,0.150,0.045),saturate(st/0.35));'
            'c=lerp(c,float3(0.230,0.215,0.065),saturate((st-0.35)/0.35)); c=lerp(c,float3(0.200,0.135,0.070),saturate((st-0.70)/0.30));')


def foliage_master():
    """The city's leaves: the Alesino leaf atlas (R shade, G a tone id per leaf, B wood, A coverage) in a muted,
    damp palette. Per-instance data: 0 = leaves lost, 1 = tone (0 deep green .. 0.35 olive .. 0.7 yellowing .. 1 dry),
    2 = how mixed, 3 = shelter from the wind; without instance data it is a deep green, mixed a little. The wind is
    the map's (MPC_Autumn): the same sway, gust fronts and flutter as the trees."""
    m = new_material('M_SC_Foliage', MATS)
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
    for i, dv in enumerate((0.0, 0.12, 0.4, 0.0)):
        d = node(m, unreal.MaterialExpressionPerInstanceCustomData, -1500, -100 + i * 90)
        d.set_editor_property('data_index', i); d.set_editor_property('const_default_value', dv)
        D.append(d)
    br = scalar(m, 'Bright', 1.5, -1500, 300)
    wood = vector(m, 'WoodColor', (0.1, 0.08, 0.06, 1), -1500, 380)
    wetp = mpc(m, 'Wet', -1500, 460)
    col = custom(m, HELP + 'float st=saturate(ST+(T.g-0.5)*SP+(U1.x-0.5)*0.16);' + FOL_RAMP +
                 'c*=T.r*BR*lerp(1.0,0.86,saturate(Wet)); return lerp(c,WD.rgb*(0.5+T.r),saturate(T.b*2.0));', ['T', 'U1', 'ST', 'SP', 'BR', 'WD', 'Wet'], F3, -700, -500)
    wire(m, col, (('T', tx, ''), ('U1', t1, ''), ('ST', D[1], ''), ('SP', D[2], ''), ('BR', br, ''), ('WD', wood, ''), ('Wet', wetp, '')))
    mel.connect_material_property(col, '', MP.MP_BASE_COLOR)
    msk = custom(m, 'float keep=T.b>0.5?1.0:step(LS,frac(T.g*7.31+0.137)); return TA*keep;', ['T', 'TA', 'LS'], F1, -700, -300)
    wire(m, msk, (('T', tx, ''), ('TA', tx, 'A'), ('LS', D[0], '')))
    mel.connect_material_property(msk, '', MP.MP_OPACITY_MASK)
    sss = custom(m, 'return C*float3(0.8,1.0,0.4)*0.7*(1.0-saturate(T.b*2.0));', ['C', 'T'], F3, -400, -420)
    wire(m, sss, (('C', col, ''), ('T', tx, '')))
    mel.connect_material_property(sss, '', MP.MP_SUBSURFACE_COLOR)
    nr = custom(m, 'return normalize(float3(C.xy*0.7,C.z));', ['C'], F3, -700, -150)
    mel.connect_material_expressions(tn, '', nr, 'C')
    mel.connect_material_property(nr, '', MP.MP_NORMAL)
    r = const1(m, 0.5, -700, 0); mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    sp = const1(m, 0.3, -700, 80); mel.connect_material_property(sp, '', MP.MP_SPECULAR)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1500, 560)
    vc = node(m, unreal.MaterialExpressionVertexColor, -1500, 640)
    _, _, _, org = instance_axes(m, -1500, 760)
    wn_ = wind_nodes(m, -1200, 560)
    wpo = custom(m, HELP + WIND + TREE_WPO, ['P', 'O', 'VC', 'SH'] + WIND_IN, F3, -700, 560)
    wire(m, wpo, [('P', wp, ''), ('O', org, ''), ('VC', vc, ''), ('SH', D[3], '')] + [(k, n, '') for k, n in wn_])
    mel.connect_material_property(wpo, '', MP.MP_WORLD_POSITION_OFFSET)
    finish(m)
    log('material M_SC_Foliage')
    return m


def ground_material():
    """The city's ground: one sheet for carriageway, pavements, courts and what has grown over them.
    Vertex colour: R pavement slabs, G overgrowth (earth, grass, moss), B cavity shade, A court paving; what is left
    is asphalt. UV1: x = standing water (puddles gather where it is high: the gutters, the subsidence bowls, the
    flooded court), y = repairs and cracks in the asphalt. Layers blend by noise, so no boundary is a straight line."""
    m = new_material('M_SC_Ground', MATS)
    m.set_editor_property('tangent_space_normal', False)
    objs = []
    y = -1100
    for key, tid, slot in (('AsC', 'asphalt_04', 'color'), ('AsN', 'asphalt_04', 'normal'), ('RdC', 'road_damaged', 'color'), ('PvC', 'concrete_pavement_02', 'color'),
                           ('PvN', 'concrete_pavement_02', 'normal'), ('PzC', 'overgrown_concrete_pavers', 'color'), ('PzN', 'overgrown_concrete_pavers', 'normal'),
                           ('GrC', 'leafy_grass', 'color'), ('GfC', 'forrest_ground_01', 'color'), ('GfN', 'forrest_ground_01', 'normal'), ('MoC', 'concrete_moss', 'color'), ('RtC', 'roots', 'color')):
        objs.append((key, texobj(m, key, T(tid, slot), -1700, y))); y += 120
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1700, y)
    vc = node(m, unreal.MaterialExpressionVertexColor, -1700, y + 110)
    vn = node(m, unreal.MaterialExpressionVertexNormalWS, -1700, y + 220)
    t1 = node(m, unreal.MaterialExpressionTextureCoordinate, -1700, y + 330); t1.set_editor_property('coordinate_index', 1)
    wetp = mpc(m, 'Wet', -1700, y + 440); ck = mpc(m, 'Clock', -1700, y + 520); wx = mpc(m, 'WindX', -1700, y + 600); wy = mpc(m, 'WindY', -1700, y + 680)
    names = [k for k, _ in objs] + ['P', 'W', 'WA', 'N', 'U1', 'Wet', 'CK', 'WX', 'WY']
    pro = ('float2 xy=P.xy*0.01; float m1=fan.fbm(xy*0.05), m2=fan.vn(xy*0.33+3.1), m3=fan.vn(xy*1.9+1.7), m4=fan.fbm(xy*0.6+9.2);'
           'float3 ca=lerp(Texture2DSample(AsC,{ws},xy/3.2).rgb,Texture2DSample(AsC,{ws},xy/10.9+0.31).rgb,0.3); ca=lerp(dot(ca,float3(.3,.59,.11)).xxx,ca,0.5)*float3(0.60,0.60,0.62)*lerp(0.82,1.06,m1);'
           'float3 cr=Texture2DSample(RdC,{ws},xy/4.3).rgb; cr=dot(cr,float3(.3,.59,.11)).xxx*float3(0.9,0.88,0.86)+0.02;'
           'float rep=saturate(U1.y*1.5+(m2-0.5)*0.9*saturate(U1.y*3.0)); float patch=saturate((fan.vn(floor(xy*0.29)*1.7+0.5)-0.66)*20.0)*saturate((m2-0.25)*3.0); ca=lerp(ca,cr,rep*0.85); ca=lerp(ca,ca*0.62,patch*(1.0-rep));'
           'float3 cp=Texture2DSample(PvC,{ws},xy/2.0).rgb*float3(0.80,0.79,0.76)*lerp(0.86,1.05,m2);'
           'float3 cz=Texture2DSample(PzC,{ws},xy/2.4).rgb; cz=lerp(dot(cz,float3(.3,.59,.11)).xxx,cz,0.38)*float3(0.86,0.80,0.76);'
           'float3 cg=lerp(Texture2DSample(GfC,{ws},xy/3.1).rgb,Texture2DSample(GrC,{ws},xy/2.6+0.11).rgb,saturate(m1*1.5-0.2))*float3(0.62,0.74,0.50);'
           'float3 cs=Texture2DSample(RtC,{ws},xy/2.8).rgb*float3(0.62,0.56,0.48);'
           'float3 cm=Texture2DSample(MoC,{ws},xy/2.2).rgb*float3(0.48,0.60,0.38);'
           'float pav=saturate(W.r*1.6+(m3-0.5)*0.5*saturate(W.r*4.0)*saturate(4.0-W.r*4.0)); float plz=saturate(WA*1.6+(m3-0.5)*0.5*saturate(WA*4.0)*saturate(4.0-WA*4.0));'
           'float3 c=lerp(lerp(ca,cp,pav),cz,plz); float lh=dot(c,float3(.3,.59,.11));'
           'float mos=saturate((U1.x*0.8+W.g*0.9+(m4-0.5)*1.0+(m3-0.5)*0.35-0.62)*3.5);'
           'float og=saturate(W.g*1.7+(m3-0.5)*1.1*saturate(W.g*3.0)+(m4-0.5)*0.5*saturate(W.g*3.0)-lh*0.5*(1.0-W.g));'
           'float m5=fan.fbm(float2(xy.x*0.83+xy.y*0.56,xy.y*0.83-xy.x*0.56)*0.23+5.7); float bare=saturate((m5-0.60)*5.0)*og*0.8;'
           'float pud=saturate((U1.x+(m4-0.5)*0.5+(m3-0.5)*0.18-0.6)*7.0)*(1.0-og*0.55);'
           'float damp=saturate(Wet)*(0.4+0.6*saturate(U1.x*1.6+mos*0.5));').format(ws=WS)
    col = (pro + 'c=lerp(c,cm*(0.7+0.5*m3),mos*0.85); c=lerp(c,cg,og); c=lerp(c,cs,bare*0.8); c*=W.b; c*=lerp(1.0,0.68,damp); c=lerp(c,float3(0.028,0.03,0.026),pud*0.9); return c;')
    nrm = (pro + 'float2 an=(Texture2DSample(AsN,{ws},xy/3.2).rg*2-1)*0.9, pn=(Texture2DSample(PvN,{ws},xy/2.0).rg*2-1), zn=(Texture2DSample(PzN,{ws},xy/2.4).rg*2-1), gn=(Texture2DSample(GfN,{ws},xy/3.1).rg*2-1)*0.9;'
           'float2 t=lerp(lerp(an,pn,pav),zn,plz); t=lerp(t,gn,saturate(og+mos*0.5));'
           'float2 rp=float2(fan.vn(xy*3.1+float2(WX,WY)*CK*0.35)-0.5,fan.vn(xy*3.7-float2(WX,WY)*CK*0.28+5.3)-0.5)*0.045;'
           'return normalize(N+float3(t.x,-t.y,0)*(1.0-0.95*pud)+float3(rp,0)*pud);').format(ws=WS)
    rgh = (pro + 'float r=lerp(lerp(0.86,0.8,pav),0.78,plz); r=lerp(r,0.9,saturate(og+mos)); r=lerp(r,r*0.5,damp); return lerp(r,0.03,pud);')
    spc = (pro + 'return lerp(0.35,0.62,pud);')
    for i, (code, prop, t) in enumerate(((col, MP.MP_BASE_COLOR, F3), (nrm, MP.MP_NORMAL, F3), (rgh, MP.MP_ROUGHNESS, F1), (spc, MP.MP_SPECULAR, F1))):
        c = custom(m, HELP + code, names, t, -700, -400 + i * 320, 'city ground')
        for n, o in objs: mel.connect_material_expressions(o, '', c, n)
        wire(m, c, (('P', wp, ''), ('W', vc, ''), ('WA', vc, 'A'), ('N', vn, ''), ('U1', t1, ''), ('Wet', wetp, ''), ('CK', ck, ''), ('WX', wx, ''), ('WY', wy, '')))
        mel.connect_material_property(c, '', prop)
    finish(m)
    log('material M_SC_Ground')


def marking_material():
    """road paint decades old: draped strips whose paint has flaked to islands. Color, Wear (0 fresh .. 1 nearly gone)"""
    m = new_material('M_SC_Marking', MATS)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED)
    m.set_editor_property('opacity_mask_clip_value', 0.5)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    try: m.set_editor_property('dither_opacity_mask', True)
    except Exception as e: log('dither', e)
    P = {'K': vector(m, 'Color', (0.62, 0.61, 0.56, 1), -1200, -300), 'Wr': scalar(m, 'Wear', 0.62, -1200, -200)}
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1200, -100)
    ins = ['P'] + list(P.keys())
    pro = 'float2 xy=P.xy*0.01; float n=fan.fbm(xy*1.7)*0.6+fan.vn(xy*7.3)*0.4; float big=fan.fbm(xy*0.13+4.0);'
    def mk(code, t, x, y):
        c = custom(m, HELP + pro + code, ins, t, x, y)
        wire(m, c, (('P', wp, ''),))
        for k, v in P.items(): mel.connect_material_expressions(v, '', c, k)
        return c
    mel.connect_material_property(mk('return K.rgb*lerp(0.7,1.0,n);', F3, -500, -300), '', MP.MP_BASE_COLOR)
    mel.connect_material_property(mk('return saturate((n-Wr-(big-0.5)*0.5)*6.0+0.5);', F1, -500, -100), '', MP.MP_OPACITY_MASK)
    r = const1(m, 0.7, -500, 60); mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    finish(m)
    log('material M_SC_Marking')


def water_material_city():
    """still, shallow flood water: dark, a little green, mirrors the sky; slow wind ripples (MPC_Autumn)"""
    m = new_material('M_SC_Water', MATS)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    m.set_editor_property('tangent_space_normal', False)
    wp = node(m, unreal.MaterialExpressionWorldPosition, -1200, 0)
    ck = mpc(m, 'Clock', -1200, 100); wx = mpc(m, 'WindX', -1200, 180); wy = mpc(m, 'WindY', -1200, 260)
    nr = custom(m, HELP + 'float2 xy=P.xy*0.01; float2 rp=float2(fan.vn(xy*2.3+float2(WX,WY)*CK*0.3)-0.5,fan.vn(xy*2.9-float2(WX,WY)*CK*0.22+5.3)-0.5)*0.06; return normalize(float3(rp,1));', ['P', 'CK', 'WX', 'WY'], F3, -600, 0)
    wire(m, nr, (('P', wp, ''), ('CK', ck, ''), ('WX', wx, ''), ('WY', wy, '')))
    mel.connect_material_property(nr, '', MP.MP_NORMAL)
    c = const3(m, (0.012, 0.02, 0.012), -600, -200); mel.connect_material_property(c, '', MP.MP_BASE_COLOR)
    r = const1(m, 0.04, -600, 200); mel.connect_material_property(r, '', MP.MP_ROUGHNESS)
    sp = const1(m, 0.6, -600, 280); mel.connect_material_property(sp, '', MP.MP_SPECULAR)
    op = const1(m, 0.82, -900, 360)
    df = node(m, unreal.MaterialExpressionDepthFade, -600, 360)
    df.set_editor_property('fade_distance_default', 22.0)
    mel.connect_material_expressions(op, '', df, 'Opacity')
    mel.connect_material_property(df, '', MP.MP_OPACITY)
    finish(m)
    log('material M_SC_Water')


def mote_material():
    """the sprite of NS_SC_Air (dust, drips, motes): a soft unlit dot in the particle's colour, faded where it meets a surface"""
    m = new_material('M_SC_Mote', MATS)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('used_with_niagara_sprites', True)
    m.set_editor_property('two_sided', True)
    tc = node(m, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    pc = node(m, unreal.MaterialExpressionParticleColor, -900, 120)
    mel.connect_material_property(pc, '', MP.MP_EMISSIVE_COLOR)
    op = custom(m, 'float2 d=(UV-0.5)*2.0; float r=saturate(1.0-dot(d,d)); return A*r*r;', ['UV', 'A'], F1, -500, 0)
    wire(m, op, (('UV', tc, ''), ('A', pc, 'A')))
    df = node(m, unreal.MaterialExpressionDepthFade, -250, 0)
    df.set_editor_property('fade_distance_default', 40.0)
    mel.connect_material_expressions(op, '', df, 'Opacity')
    mel.connect_material_property(df, '', MP.MP_OPACITY)
    finish(m)
    log('material M_SC_Mote')


def S(name, parent, tid, tile, tint, **kw):
    names = {'desat': 'Desat', 'bright': 'Bright', 'metal': 'Metal', 'rough': 'RoughScale', 'rough_add': 'RoughAdd', 'moss': 'Moss', 'grime': 'Grime', 'wet': 'Wet',
             'joints': 'Joints', 'joint_u': 'JointU', 'joint_v': 'JointV', 'vary': 'PanelVary'}
    sc = {'Tile': tile}
    vec = {'Tint': tint}
    for k, v in kw.items():
        if k == 'grime_color': vec['GrimeColor'] = v
        else: sc[names[k]] = v
    return inst(name, parent, sc, vec, {'BaseTex': T(tid, 'color'), 'NormalTex': T(tid, 'normal'), 'ARMTex': T(tid, 'arm')})


def instances(srf, glass, fol):
    # ---- the pale mineral panel in three tones (a building takes one), the frame's concrete, the dark wet plinth
    S('MI_SC_Panel', srf, 'concrete_wall_008', 3.0, (1.34, 1.30, 1.20), desat=0.35, bright=1.45, moss=0.6, grime=0.75, joints=1.0, joint_u=2.0, joint_v=1.2, vary=0.1)
    S('MI_SC_Panel1', srf, 'concrete_wall_008', 3.0, (1.20, 1.22, 1.22), desat=0.5, bright=1.4, moss=0.6, grime=0.8, joints=1.0, joint_u=2.0, joint_v=1.2, vary=0.07)
    S('MI_SC_Panel2', srf, 'concrete_wall_008', 3.0, (1.36, 1.24, 1.06), desat=0.3, bright=1.38, moss=0.65, grime=0.75, joints=1.0, joint_u=2.0, joint_v=1.2, vary=0.07)
    S('MI_SC_Concrete', srf, 'concrete_wall_008', 2.2, (0.74, 0.74, 0.72), desat=0.4, moss=0.8, grime=0.95, grime_color=(0.12, 0.1, 0.08))
    S('MI_SC_Plinth', srf, 'precast_concrete_wall', 2.4, (0.36, 0.37, 0.39), desat=0.8, moss=1.0, grime=0.9, rough=0.8, wet=1.0)
    S('MI_SC_Inner', srf, 'grey_plaster', 3.0, (0.72, 0.68, 0.6), desat=0.6, moss=0.5, grime=1.0, wet=0.0)
    S('MI_SC_Floor', srf, 'concrete_pavement_02', 2.0, (0.6, 0.58, 0.55), moss=0.9, grime=0.9)
    S('MI_SC_Rubble', srf, 'concrete_debris', 1.8, (0.82, 0.8, 0.76), desat=0.4, moss=0.6, grime=0.8)
    S('MI_SC_Roof', srf, 'bitumen', 2.4, (0.62, 0.62, 0.64), moss=1.0, grime=0.8, wet=1.0)
    S('MI_SC_Soil', srf, 'farm_soil', 1.6, (0.4, 0.34, 0.27), moss=1.0, grime=0.5, wet=0.9)
    # ---- metal: bronze gone to verdigris, rusted steel, pale paint with rust blooming through, the train's shell
    S('MI_SC_Bronze', srf, 'green_metal_rust', 1.5, (0.62, 0.95, 0.80), desat=0.25, bright=0.9, metal=0.45, rough=0.9, moss=0.25, grime=0.7, grime_color=(0.1, 0.08, 0.05))
    S('MI_SC_Rust', srf, 'rusty_metal_02', 1.2, (0.52, 0.27, 0.15), bright=0.9, metal=0.3, rough=1.1, moss=0.2, grime=0.8, grime_color=(0.12, 0.06, 0.03))
    S('MI_SC_Trim', srf, 'rusty_metal_02', 1.6, (0.86, 0.88, 0.86), metal=0.25, moss=0.3, grime=0.8, grime_color=(0.2, 0.11, 0.05))
    S('MI_SC_Train', srf, 'rusty_metal_02', 4.5, (0.98, 1.0, 1.0), desat=0.25, bright=1.05, metal=0.3, rough=0.8, moss=0.45, grime=0.9, grime_color=(0.14, 0.12, 0.08))
    S('MI_SC_Sign', srf, 'rusty_metal_02', 1.6, (0.86, 0.52, 0.10), metal=0.15, moss=0.3, grime=0.85, grime_color=(0.16, 0.09, 0.04))
    S('MI_SC_Dark', srf, 'grey_plaster', 3.0, (0.02, 0.02, 0.022), desat=1.0, moss=0.0, grime=0.0, wet=0.0)
    S('MI_SC_Rubber', srf, 'bitumen', 1.0, (0.06, 0.06, 0.065), desat=1.0, moss=0.2, grime=0.5)
    inst('MI_SC_Glass', glass, {'Dirt': 0.85})
    inst('MI_SC_GlassClear', glass, {'Dirt': 0.45})
    inst('MI_SC_Ivy', fol, {'Bright': 1.5})
    pnt = eal.load_asset(AL_MATS + '/M_AL_Paint')
    uvm = eal.load_asset(AL_MATS + '/M_AL_UV')
    grs = eal.load_asset(AL_MATS + '/M_AL_Grass')
    if pnt:
        paint('MI_SC_Lamp', pnt, (1.0, 0.55, 0.12), 0.3, 0.0, 0.0, glow=14.0, wet=0.0)
        for i, c in enumerate(((0.2, 0.1, 0.06), (0.3, 0.31, 0.3), (0.1, 0.14, 0.16), (0.24, 0.2, 0.1))):
            paint('MI_SC_CarPaint%d' % i, pnt, c, 0.8, 0.2, 1.0)
        paint('MI_SC_CarGlass', pnt, (0.03, 0.035, 0.03), 0.5, 0.2, 1.0)
    if uvm:
        inst('MI_SC_Stem', uvm, {'Wet': 0.6, 'Desat': 0.3, 'Bright': 0.8}, {'Tint': (0.6, 0.52, 0.44), 'TileUV': (1.0, 1.0, 0, 0)},
             {'BaseTex': T('bark_brown_02', 'color'), 'NormalTex': T('bark_brown_02', 'normal'), 'ARMTex': T('bark_brown_02', 'arm')})
    kit = eal.load_asset(AL_MATS + '/M_AL_Kit')
    if kit:
        # world-mapped looks for the plain boxes the map still builds from (slabs, cores, piers, the boundary wall)
        surf('MI_SC_KitConcrete', kit, 'concrete_wall_008', 2.4, (0.72, 0.72, 0.7), desat=0.4, splash=0.6, stain=0.8)
        surf('MI_SC_KitPanel', kit, 'concrete_wall_008', 3.0, (1.3, 1.26, 1.16), desat=0.35, bright=1.1, splash=0.5, stain=0.7)
        surf('MI_SC_KitRoof', kit, 'bitumen', 2.4, (0.55, 0.57, 0.56), wet=1.0, stain=0.0)
        surf('MI_SC_KitFloor', kit, 'concrete_pavement_02', 2.0, (0.6, 0.58, 0.55), stain=0.3)
        surf('MI_SC_KitDark', kit, 'grey_plaster', 3.0, (0.03, 0.03, 0.032), desat=1.0, wet=0.0, stain=0.0)
        surf('MI_SC_KitMoss', kit, 'concrete_moss', 2.2, (0.5, 0.6, 0.4), stain=0.0)
        surf('MI_SC_KitRust', kit, 'rusty_metal_02', 1.4, (0.5, 0.28, 0.16), metal=0.3, stain=0.6)
        for i, c in enumerate(((0.5, 0.28, 0.16), (0.78, 0.79, 0.76), (0.38, 0.45, 0.47), (0.58, 0.52, 0.34))):
            surf('MI_SC_KitWreck%d' % i, kit, 'rusty_metal_02', 1.1 + 0.2 * i, c, desat=0.15, metal=0.25, splash=0.8, stain=0.9, bright=0.95)
        surf('MI_SC_KitPylon', kit, 'green_metal_rust', 1.6, (0.62, 0.95, 0.8), desat=0.25, metal=0.4, splash=0.5, stain=0.6)
    if grs: inst('MI_SC_Weeds', grs, {}, {'Green': (0.06, 0.11, 0.035, 1), 'Straw': (0.2, 0.2, 0.08, 1)})
    log('instances done')


def step(name, fn):
    try: return fn()
    except Exception:
        log('FAILED', name, traceback.format_exc())


MATERIALS_ONLY = os.environ.get('CITY_STEPS', '') == 'materials'
if not MPC: log('FAILED: /Game/Alesino/Materials/MPC_Autumn is missing (run Tools/Alesino/import_alesino.py first)')
if not MATERIALS_ONLY: step('textures', lambda: import_textures(False))
# pick up everything under /Game/City/Textures (and keep the Alesino sets)
for p in eal.list_assets(ROOT + '/Textures', recursive=True):
    n = p.split('.')[-1]
    for slot in ('color', 'normal', 'arm'):
        if n.startswith('T_') and n.endswith('_' + slot): TEX.setdefault(n[2:-len(slot) - 1], {})[slot] = eal.load_asset(p)
srf_m = step('surface', surface_master)
gls = step('glass', glass_master)
fol = step('foliage', foliage_master)
step('ground', ground_material)
step('marking', marking_material)
step('water', water_material_city)
step('mote', mote_material)
if srf_m and gls and fol: step('instances', lambda: instances(srf_m, gls, fol))
with open(os.path.join(OUT, 'report.json'), 'w') as f:
    json.dump({'log': LOG}, f, indent=1)
unreal.log('CITY: done')
