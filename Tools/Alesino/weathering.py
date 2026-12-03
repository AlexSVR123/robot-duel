"""Alesino weathering recipe. No textures or runtime random state; all scales are metres.

Imported by the Unreal authoring script and the lightweight recipe tests. Changes require
regenerating the existing material assets; a source edit alone does not alter cooked art.
"""
import hashlib
import json
import math
from pathlib import Path

VERSION = 'alesino-wear-1'
PARAMETERS = ('Age', 'Fade', 'Dust', 'Moss', 'Rust', 'Repair', 'Roof', 'Wall')
TEXTURE_SETS = ('red_brick_03', 'red_bricks_04', 'yellow_brick', 'white_planks_clean', 'grey_plaster',
                'weathered_plank_siding', 'blue_painted_planks', 'green_rough_planks', 'beam_wall_01',
                'weathered_brown_planks', 'box_profile_metal_sheet', 'asbestos_sheet_02', 'grey_roof_01',
                'bitumen', 'corrugated_iron_02', 'asphalt_04', 'gravel_road', 'muddy_tracks',
                'dry_decay_leaves', 'concrete_pavement_02')


def profile(age=.75, fade=.25, dust=.35, moss=0., rust=0., repair=.15, roof=0., wall=1.):
    return dict(zip(PARAMETERS, (age, fade, dust, moss, rust, repair, roof, wall)))


# Modest differences within the same maintained village, rather than a ruin overlay.
PROFILES = {
    'brick': profile(.78, .12, .38, .08, repair=.10),
    'siding': profile(.82, .40, .36, .05, repair=.17),
    'plaster': profile(.80, .25, .42, .06, repair=.35),
    'wood': profile(.82, .34, .32, .10, repair=.12),
    'sheet': profile(.86, .32, .35, .03, .48, .18),
    'stone': profile(.82, .08, .48, .12, repair=.12),
    'roof_steel': profile(.86, .42, .32, .09, .50, .30, 1., 0.),
    'roof_zinc': profile(.86, .15, .36, .10, .34, .22, 1., 0.),
    'roof_tile': profile(.88, .22, .30, .52, repair=.20, roof=1., wall=0.),
    'roof_fibre': profile(.90, .18, .34, .62, repair=.18, roof=1., wall=0.),
    'roof_felt': profile(.84, .20, .40, .24, repair=.48, roof=1., wall=0.),
    'church_roof': profile(.54, .22, .22, .06, .18, .12, 1., 0.),
    'trim': profile(.76, .28, .24, repair=.08),
    'iron': profile(.86, .12, .25, rust=.42, repair=.08),
    'tower_tank': profile(.94, .46, .28, .04, .62, .30),
}

INSTANCE_PROFILES = {}
for _family, _names in {
    'brick': ('BrickRed', 'BrickYellow', 'ChurchBrick', 'TowerBrick'),
    'siding': ('SidingCream', 'SidingWhite', 'PlanksGreen', 'PlanksBlue'),
    'plaster': ('PlasterWhite', 'PlasterGrey', 'TowerPlaster'),
    'wood': ('Logs', 'PlanksOld', 'PlanksBrown', 'PlanksFence', 'WoodPost'),
    'sheet': ('SheetWall', 'SheetFence'),
    'stone': ('Plinth', 'Concrete', 'PoleConcrete', 'ChurchStone'),
    'trim': ('TrimWhite', 'TrimWood', 'TrimBlue', 'TrimGreen', 'TrimBrown', 'Soffit',
             'Fascia', 'FasciaBrown', 'Door', 'DoorWood', 'ChurchWhite', 'ChurchDoor'),
    'iron': ('Metal', 'Iron', 'PostSteel', 'DoorGate', 'ChurchIron', 'BarrierRed', 'TowerIron'),
    'church_roof': ('ChurchBlue',),
    'tower_tank': ('TowerTank',),
}.items():
    for _name in _names:
        INSTANCE_PROFILES['MI_AL_' + _name] = _family
for _i in range(10):
    INSTANCE_PROFILES['MI_AL_Roof%d' % _i] = ('roof_tile' if _i in (2, 3) else 'roof_fibre' if _i == 5 else
                                            'roof_felt' if _i == 9 else 'roof_zinc' if _i == 8 else 'roof_steel')

ROAD_PROFILES = {
    'MI_AL_Asphalt': {'Cracks': .74, 'Dust': .48},
    'MI_AL_PathConcrete': {'Cracks': .22, 'Dust': .40},
    'MI_AL_Gravel': {'Cracks': 0., 'Dust': .32},
    'MI_AL_DirtLane': {'Cracks': 0., 'Dust': .30},
}

# The curved tower shaft supplies real circumferential UVs in metres. Hard planar
# kit projection creates four angular texture joins on a cylinder; preserve its UVs.
METRIC_UV_INSTANCES = {'MI_AL_TowerBrick': 1.9, 'MI_AL_TowerPlaster': 3.2}


LOOK = {'patch_scale': .73, 'grain_scale': 2.7, 'trail_gain': .24, 'porous_floor': .84, 'coating_floor': .86}


class NumericMath:
    """The same value-noise definition as FAN. Tests use statistics, not CPU/GPU bit equality."""
    @staticmethod
    def sat(x): return min(1., max(0., x))
    @staticmethod
    def lerp(x, y, amount): return x + (y - x) * amount
    def smooth(self, lo, hi, x):
        t = self.sat((x - lo) / (hi - lo))
        return t * t * (3. - 2. * t)
    def noise(self, x, y):
        def h(a, b):
            v = math.sin(a * 127.1 + b * 311.7) * 43758.5453
            return v - math.floor(v)
        ix, iy = math.floor(x), math.floor(y)
        fx, fy = x - ix, y - iy
        fx, fy = fx * fx * (3. - 2. * fx), fy * fy * (3. - 2. * fy)
        return self.lerp(self.lerp(h(ix, iy), h(ix + 1, iy), fx), self.lerp(h(ix, iy + 1), h(ix + 1, iy + 1), fx), fy)
    def fbm(self, x, y): return self.noise(x, y) * .55 + self.noise(x * 2.13 + 3.1, y * 2.13 + 3.1) * .3 + self.noise(x * 4.7 + 7.7, y * 4.7 + 7.7) * .15


def sample_fields(x, y, z, seed, macro, rivulet, up, age, dust_amount, moss_amount,
                   rust_amount, roof, roof_low, cool, foot, metal):
    """Bounded CPU coverage reference for the HLSL below; native images remain authoritative."""
    op = NumericMath()
    patch = op.noise(x * LOOK['patch_scale'] + z * .19 + seed * 9.7, y * LOOK['patch_scale'] + z * .23 + seed * 17.3)
    grain = op.noise(x * LOOK['grain_scale'] + z * 1.9 + seed * 23.1, y * LOOK['grain_scale'] - z * 1.7 + seed * 4.9)
    islands = op.smooth(.53, .77, patch * .78 + macro * .22)
    pitting = op.smooth(.24, .64, grain)
    trail = rivulet * op.smooth(.54, .76, grain) * op.smooth(.44, .65, patch) * (1. - op.smooth(.62, .88, up))
    rust = age * op.sat(rust_amount) * op.sat(islands * pitting * .92 + trail * LOOK['trail_gain'])
    dust = age * op.sat(dust_amount) * (.30 + .70 * patch) * (.60 + .40 * up)
    bio = op.smooth(.39, .66, patch * .75 + macro * .25) * (.65 + .35 * grain)
    moss = age * op.sat(moss_amount) * bio * op.lerp(foot * .6, op.sat(.36 + cool * .42 + roof_low * .34), op.sat(roof))
    patina = age * op.sat(roof) * (1. - op.smooth(.05, .25, metal)) * op.smooth(.32, .71, patch) * (.55 + .45 * roof_low)
    return {'rust': rust, 'dust': dust, 'moss': moss, 'roofPatina': patina, 'trail': trail}


def post_wet_roughness(dry, wet, age, roof, metal, dust, moss, rust):
    """Porous aged roofs stay matte; clean steel keeps its original wet response."""
    op = NumericMath()
    damp = op.lerp(dry, dry * .42 + .04, wet)
    damp = op.lerp(damp, max(damp, LOOK['coating_floor']), op.sat(max(dust, moss, rust) * 1.7))
    porous = op.sat(roof) * (1. - op.smooth(.05, .25, metal))
    return op.sat(op.lerp(damp, max(damp, LOOK['porous_floor']), porous * (.60 + .40 * age)))


# Two additional scalar-noise calls, shared by corrosion, dust and lichen. No samplers.
FIELDS_HLSL = r'''
float wearPatch=fan.vn(wpos.xy*{patch_scale}+wpos.z*float2(.19,.23)+seed*float2(9.7,17.3));
float wearGrain=fan.vn(wpos.xy*{grain_scale}+wpos.z*float2(1.9,-1.7)+seed*float2(23.1,4.9));
float rustIslands=smoothstep(.53,.77,wearPatch*.78+macro*.22);
float rustPitting=smoothstep(.24,.64,wearGrain);
float rustTrail=rivulet*smoothstep(.54,.76,wearGrain)*smoothstep(.44,.65,wearPatch)*(1.0-smoothstep(.62,.88,up));
float rust=age*saturate(Ru)*saturate(rustIslands*rustPitting*.92+rustTrail*{trail_gain});
float dust=age*saturate(Du)*(.30+.70*wearPatch)*(.60+.40*up);
float lichenPatch=smoothstep(.39,.66,wearPatch*.75+macro*.25)*(.65+.35*wearGrain);
float moss=age*saturate(Mo)*lichenPatch*lerp(foot*.6,saturate(.36+cool*.42+roofLow*.34),saturate(Rf));
float roofPatina=age*saturate(Rf)*(1.0-smoothstep(.05,.25,Mt))*smoothstep(.32,.71,wearPatch)*(.55+.45*roofLow);
'''.format(**LOOK)
ROUGHNESS_POST = r'''
float weatherDampRough=lerp(r,r*.42+.04,wet);
float weatherRoughCoat=saturate(max(dust,max(moss,rust))*1.7);
weatherDampRough=lerp(weatherDampRough,max(weatherDampRough,{coating_floor}),weatherRoughCoat);
float weatherPorousRoof=saturate(Rf)*(1.0-smoothstep(.05,.25,Mt));
return saturate(lerp(weatherDampRough,max(weatherDampRough,{porous_floor}),weatherPorousRoof*(.60+.40*age)));
'''.format(**LOOK)

# Used inside M_AL_Kit's existing metric projection. Geometry supplies CX=(base Z,
# eave Z, seed, valid); untagged props retain their old piece-foot splash behaviour.
# Macro masks are continuous over wall panels, and runoff follows gravity / roof slope.
SURFACE_MASK = r'''
float3 wpos=P*0.01;
float hasHouse=step(0.5,CX.w);
float seed=lerp(fan.h2(floor(O.xy*0.002)),saturate(CX.z),hasHouse);
float age=saturate(Ag)*(0.76+0.24*seed);
float macro=fan.fbm(wpos.xy*0.16+wpos.z*0.07+seed*27.3);
float crossrun=lerp(p.x+p.y,p.y,saturate(Rf));
float downhill=lerp(wpos.z,p.x,saturate(Rf));
float runoff=fan.vn(float2(crossrun*3.7+seed*11.1,downhill*0.13));
float rivulet=smoothstep(0.54,0.79,runoff);
float baseH=lerp(hloc,(P.z-CX.x)*0.01,hasHouse);
float belowEave=(CX.y-P.z)*0.01;
float eave=hasHouse*saturate(Wl)*step(0.0,belowEave)*(1.0-smoothstep(0.12,1.45,belowEave));
float foot=(1.0-smoothstep(0.08,0.65+macro*0.45,baseH))*(0.40+0.60*macro);
// Replace the old panel-relative band when building context exists (including gables).
splash=saturate(Sp)*foot*(1.0-saturate(Rf));
float drip=age*(eave*(0.24+0.76*rivulet)+saturate(St)*rivulet*0.24*(1.0-up));
float sun=0.45+0.55*saturate(dot(N,float3(0.56,-0.83,0.35)));
float fade=age*saturate(Fd)*(0.48+0.52*macro)*lerp(sun,0.95,saturate(Rf));
float roofVerticalSpan=max(abs(ux.z)*sx+abs(uy.z)*sy+abs(uz.z)*sz,0.2);
float roofLow=saturate(0.5+(O.z-P.z)*0.01/roofVerticalSpan);
float cool=saturate(0.50+dot(N,float3(-0.65,0.45,0.0)));
''' + FIELDS_HLSL + r'''
float2 repairUV=uv/float2(2.6,1.2)+seed*8.7;
float2 repairCell=floor(repairUV), repairP=abs(frac(repairUV)-0.5);
float repair=age*saturate(Rp)*step(0.88,fan.h2(repairCell+13.1))*
    (1.0-smoothstep(0.30,0.44,max(repairP.x,repairP.y)+(macro-0.5)*0.12));
float coating=saturate(max(dust,max(moss,rust)));
wet*=1.0-0.45*max(dust,moss);
'''

# Real-UV roofs and painted trim use the same mask recipe without replacing their UVs.
SURFACE_FRAME = r'''
float sx=max(length(AX),0.001), sy=max(length(AY),0.001), sz=max(length(AZ),0.001);
float3 ux=AX/sx, uy=AY/sy, uz=AZ/sz;
float3 p=float3(dot(P,ux),dot(P,uy),dot(P,uz))*0.01;
float2 uv=float2(p.x+p.y,-p.z);
float hloc=dot(P-O,uz)*0.01+sz*0.5;
float up=saturate(N.z), wet=saturate(Wet*Wt)*(0.35+0.65*up);
float splash=0.0, stain=0.0;
'''

SURFACE_COLOR = r'''
c=lerp(c,c*0.82+dot(c,float3(.3,.59,.11)).xxx*0.18+float3(.035,.032,.025),fade);
c=lerp(c,c*float3(.64,.61,.56),saturate(drip*0.55+stain*0.20));
c=lerp(c,float3(.22,.18,.13),splash*0.60);
c*=lerp(1.0,0.84,roofPatina);
c=lerp(c,float3(.30,.27,.21),dust*lerp(0.36,0.62,saturate(Rf)));
c=lerp(c,float3(.075,.105,.045)*(0.65+0.65*macro),moss*0.70);
c=lerp(c,float3(.155,.072,.038)*(0.75+0.50*macro),rust*0.80);
c=lerp(c,c*0.80+float3(.045,.044,.040),repair);
c*=lerp(1.0,0.76,wet);
return max(c,0.0);
'''

SURFACE_ROUGHNESS = r'''
float r=saturate(s.g*Rs+Ra+fade*0.14);
r=lerp(r,0.84,saturate(dust+drip*0.25+splash));
r=lerp(r,0.94,saturate(moss+rust));
r=lerp(r,0.74,repair*0.65);
''' + ROUGHNESS_POST

# M_AL_Road: one rare shaped repair per large cell, centimetre-scale branching
# fracture contours plus wider tar sealing; derivative AA removes subpixel cracks.
ROAD_MASK = r'''
float2 repairUV=xy/float2(4.6,3.1);
float2 repairCell=floor(repairUV), repairP=abs(frac(repairUV)-0.5);
float repairNoise=fan.vn(xy*3.2+7.1);
float patch=saturate(Pt)*step(0.81,fan.h2(repairCell+4.9))*
    (1.0-smoothstep(0.29,0.42,max(repairP.x,repairP.y)+(repairNoise-0.5)*0.10));
float2 warp=float2(m2,m3)*0.16;
float fracture=abs(fan.vn(xy*0.82+warp)-0.5);
float aa=max(fwidth(fracture),0.001);
float crackRegion=saturate(Cr)*smoothstep(0.40,0.64,m1)*(1.0-edge*0.75);
float crack=(1.0-smoothstep(0.003-aa,0.008+aa,fracture))*crackRegion*saturate(0.008/max(aa,0.008));
float seal=(1.0-smoothstep(0.012-aa,0.026+aa,fracture))*crackRegion*saturate(0.026/max(aa,0.026))*
    smoothstep(0.48,0.67,m4)*(1.0-patch);
float roadDust=saturate(Du)*(0.15+0.85*edge)*(0.5+0.5*m2);
'''


def manifest(project, assets):
    """Record exactly which recipe produced saved packages; no timestamps or absolute paths."""
    root = Path(project)
    sources = ('Tools/Alesino/weathering.py', 'Tools/Alesino/import_alesino.py',
               'Tools/Tropical/import_tropical.py')
    return {'recipe': VERSION, 'sources_sha256': {p: hashlib.sha256((root / p).read_bytes()).hexdigest() for p in sources},
            'assets': sorted(assets), 'profiles': PROFILES, 'instances': INSTANCE_PROFILES, 'roads': ROAD_PROFILES, 'look': LOOK,
            'metric_uv_metres_per_repeat': METRIC_UV_INSTANCES,
            'context': {'units': 'world_cm', 'indices': ['foundation_z', 'eave_z', 'seed01', 'valid'],
                        'storage': 'building CPD or building PICD 0..3; not foliage'},
            'textures': {'sets': TEXTURE_SETS, 'credits': 'existing CC0 Poly Haven sets; Content/Alesino/LICENSES.md'},
            'note': 'Recipe provenance, not proof of shader compilation or rendered acceptance.'}


def write_manifest(project, assets, output):
    Path(output).write_text(json.dumps(manifest(project, assets), indent=2, sort_keys=True) + '\n', encoding='utf-8')
