# Rebuilds the weapon fusion tree in RobotDuelData.json: tier I (base+base), II (tier I + base), III (tier II + base).
import json, sys, copy
path = sys.argv[1]; out = sys.argv[2] if len(sys.argv) > 2 else None
s = open(path).read(); d = json.loads(s)
W = d['weapons']

def dps(v): return v['damage'] * v['pellets'] * v['salvo'] * v['fireRate']
def hps(v): return v['heat'] * v['fireRate']

MINUP = 1.1  # and always hits at least 10% harder than the stronger of the two
SHARE = 0.82   # merged gun keeps at least 82% of the pair's raw DPS (before its trait and the freed hand)

# ---- recipes: (a, b, result). Tier of the result = 1 + max tier of the inputs.
T1 = [
 ('mg','flamer','incMg'),('hmg','flamer','incHmg'),('scatter','flamer','dragon'),('flamer','flamer','napalm'),
 ('laser','flamer','plasmaL'),('laser','arc','plasmaH'),('laser','railgun','plasmaH'),('laser','laser','lance'),
 ('cwLaser','laser','lance'),('arc','arc','tesla'),('needler','arc','coil'),('needler','needler','flechette'),
 ('minigun','minigun','vulcan'),('minigun','mg','vulcan'),('mg','mg','stormMg'),('autocannon','hmg','battle'),
 ('autocannon','autocannon','twinCannon'),('mortar','grenade','heavyMortar'),('mortar','mortar','heavyMortar'),
 ('grenade','grenade','cluster'),('grenade','flamer','firebomb'),('rockets','rockets','rocketStorm'),
 ('rockets','atgm','swarm'),('railgun','railgun','gauss'),('scatter','scatter','breacher'),
 ('hmg','hmg','twinHmg'),('atgm','atgm','tandem'),('cwLaser','cwLaser','twinCutter'),
]
T2 = [
 ('vulcan','flamer','hellfire'),('incMg','minigun','hellfire'),('incHmg','minigun','hellfire'),
 ('dragon','scatter','dragonMaw'),('breacher','flamer','dragonMaw'),
 ('napalm','flamer','inferno'),('firebomb','flamer','inferno'),
 ('stormMg','hmg','typhoon'),('twinHmg','mg','typhoon'),('twinHmg','hmg','typhoon'),('incMg','hmg','typhoon'),('incHmg','hmg','typhoon'),
 ('vulcan','minigun','shredder'),('stormMg','minigun','shredder'),
 ('battle','autocannon','siege'),('twinCannon','autocannon','siege'),('breacher','autocannon','siege'),
 ('flechette','needler','railCarbine'),('coil','needler','railCarbine'),
 ('gauss','railgun','massDriver'),('coil','railgun','massDriver'),
 ('plasmaL','laser','plasmaRep'),('plasmaL','flamer','plasmaRep'),('lance','flamer','plasmaRep'),
 ('lance','laser','fusionLance'),('plasmaH','laser','fusionLance'),('twinCutter','laser','fusionLance'),('twinCutter','cwLaser','fusionLance'),
 ('tesla','arc','stormCoil'),('plasmaH','arc','stormCoil'),
 ('rocketStorm','rockets','hydra'),('swarm','rockets','hydra'),
 ('swarm','atgm','hunter'),('tandem','atgm','hunter'),('tandem','rockets','hunter'),
 ('heavyMortar','mortar','thunder'),('cluster','mortar','thunder'),
 ('cluster','grenade','carpet'),('firebomb','grenade','carpet'),
]
T3 = [
 ('inferno','flamer','phoenix'),('dragonMaw','flamer','phoenix'),('hellfire','flamer','phoenix'),
 ('shredder','minigun','reaper'),('hellfire','minigun','reaper'),('typhoon','minigun','reaper'),
 ('siege','autocannon','warhammer'),('typhoon','autocannon','warhammer'),('dragonMaw','autocannon','warhammer'),
 ('massDriver','railgun','starfall'),('railCarbine','railgun','starfall'),
 ('fusionLance','laser','sunLance'),('plasmaRep','laser','sunLance'),
 ('stormCoil','arc','tempest'),
 ('hydra','atgm','doomsday'),('hunter','rockets','doomsday'),
 ('thunder','mortar','earthshaker'),('carpet','mortar','earthshaker'),
]

Z = lambda: {'dps':0,'time':0}
# ---- new guns: template + overrides. 'share' overrides SHARE for guns whose trait carries them.
NEW = {
 # tier I twins (every base gun now has a "two of the same" recipe)
 'twinHmg': ('hmg', dict(name='Twin HMG', fireRate=12, spread=1.3, range=58, pen=12, col='#e0c070', fuseLook='coil',
   desc='Two heavy barrels on one cradle, fired in turn: a steady double stream that reaches a little further.')),
 'tandem': ('atgm', dict(name='Tandem missile', salvo=2, salvoGap=0.3, fireRate=0.45, pen=55, col='#ffb0b0', fuseLook='coil', share=0.78,
   desc='Fires two guided missiles a beat apart: the first strips the plate, the second goes through.')),
 'twinCutter': ('cwLaser', dict(name='Twin cutter', pen=24, range=50, col='#ff7ad0', fuseLook='coil',
   desc='Two cutting beams crossed on one spot. Hardly heats up, and burns through plate twice as fast.')),
 # tier II
 'hellfire': ('vulcan', dict(name='Hellfire rotary', fireRate=24, pen=10, range=50, col='#ff7a2a', tracer='#ffb070', fuseLook='tank',
   bHasIncend=True, incend={'chance':0.2,'dps':8,'time':3},
   desc='A rotary cannon on thermite belts. A wall of tracer, and every fifth round sets the spot on fire.')),
 'dragonMaw': ('dragon', dict(name="Dragon's maw", pellets=12, spread=6, range=28, pen=9, col='#ff5a1a', fuseLook='tank',
   bHasIncend=True, incend={'chance':0.5,'dps':9,'time':3},
   desc='A drum-fed fire shotgun. Twelve burning slugs per shot: at close range nothing survives the second blast.')),
 'inferno': ('napalm', dict(name='Inferno projector', range=27, pellets=3, col='#ff3a0a', fuseLook='tank', share=0.78,
   burn={'dps':18,'time':5},
   desc='Gel fuel under extreme pressure: the longest flame in the game, and the fire it leaves burns twice as long.')),
 'typhoon': ('hmg', dict(name='Typhoon HMG', fireRate=14, spread=1.0, range=68, pen=16, speed=185, col='#ffd27a', fuseLook='coil',
   desc='A long-barrel heavy MG on a stabilised mount: accurate at range and still punches through medium plate.')),
 'shredder': ('vulcan', dict(name='Shredder', fireRate=32, spread=2.6, range=44, pen=9, col='#ffe060', fuseLook='coil', heatMul=0.7,
   desc='Three rotary cannons on one drive. The highest raw damage of any hand gun, but it sprays and needs to be close.')),
 'siege': ('autocannon', dict(name='Siege cannon', fireRate=2.2, pen=40, range=72, splash=1.4, col='#ffb060', fuseLook='coil',
   desc='Autocannon with high-explosive shells: punches deep, and each shell bursts on the plate it hits.')),
 'railCarbine': ('coil', dict(name='Rail carbine', fireRate=2.6, pen=48, range=100, col='#9ae0ff', fuseLook='coil',
   desc='A rapid-fire coil rifle: hitscan slugs more than twice a second that pierce nearly any armour at range.')),
 'massDriver': ('gauss', dict(name='Mass driver', fireRate=0.32, pen=130, range=160, col='#b0e8ff', fuseLook='coil', share=0.78,
   desc='Three rail stages. One slug every three seconds that goes through anything, at any range.')),
 'plasmaRep': ('plasmaL', dict(name='Plasma repeater', salvo=3, salvoGap=0.12, fireRate=0.9, splash=1.8, pen=36, range=62, col='#7ff0ff', fuseLook='plasma',
   bHasIncend=True, incend={'chance':0.35,'dps':6,'time':3},
   desc='Fires plasma bolts in bursts of three. Each splashes, melts armour and can set the spot on fire.')),
 'fusionLance': ('lance', dict(name='Fusion lance', fireRate=1.8, pen=62, range=88, beamW=0.26, col='#ff2a8a', fuseLook='coil',
   desc='A beam fed by a small fusion cell: long reach and armour piercing that rivals a railgun.')),
 'stormCoil': ('tesla', dict(name='Storm coil', chain=0.85, chains=5, range=40, pen=60, col='#c0a8ff', fuseLook='coil', share=0.78,
   desc='Lightning that jumps five times between parts and drones. Wrecks swarms and clustered modules.')),
 'hydra': ('rocketStorm', dict(name='Hydra pod', col='#ffa070', fuseLook='coil', share=0.8,
   desc='A deep rocket pod that empties in one long salvo and saturates the area round the target.', bGuided=False)),
 'hunter': ('swarm', dict(name='Hunter-killer', salvo=3, salvoGap=0.25, fireRate=0.42, pen=60, splash=3, range=100, col='#ff9090', fuseLook='coil', share=0.78,
   bGuided=True, desc='Three heavy guided missiles with tandem warheads. Long range, high armour piercing, they find the target.')),
 'thunder': ('heavyMortar', dict(name='Thunder mortar', splash=7, range=90, col='#ffd070', fuseLook='coil', share=0.8,
   bHasCluster=True, cluster={'n':4,'damage':22,'splash':2.4},
   desc='A heavy mortar whose shells break into four bomblets on impact. Owns the open ground.')),
 'carpet': ('cluster', dict(name='Carpet launcher', fireRate=0.9, col='#ffb040', fuseLook='tank', share=0.8,
   cluster={'n':7,'damage':18,'splash':2.2}, bHasIncend=True, incend={'chance':0.4,'dps':6,'time':3},
   desc='Seven burning bomblets per grenade. The area round the target keeps burning.')),
 # tier III: the top of each line
 'phoenix': ('inferno', dict(name='Phoenix projector', range=32, pellets=3, col='#ffcf3a', fuseLook='tank', share=0.8,
   burn={'dps':26,'time':6}, bHasIncend=True, incend={'chance':0.25,'dps':10,'time':3},
   desc='The top of the fire line: white-hot plasma gel. Reaches 32 m, and the fire it leaves is the deadliest in the game.')),
 'reaper': ('shredder', dict(name='Reaper rotary', fireRate=34, spread=2.2, range=50, pen=14, col='#fff080', fuseLook='coil',
   bHasIncend=True, incend={'chance':0.1,'dps':8,'time':2},
   desc='The top of the rotary line: four barrels, tungsten-tipped thermite rounds. Nothing stays standing in front of it.')),
 'warhammer': ('siege', dict(name='Warhammer cannon', fireRate=1.6, pen=70, range=78, splash=2.4, impulse=14, bHeavy=True, col='#ff9040', fuseLook='coil',
   desc='The top of the cannon line: a short howitzer in your hand. Huge armour piercing shells that burst wide.')),
 'starfall': ('massDriver', dict(name='Starfall rail', fireRate=0.4, pen=170, range=180, col='#e0f6ff', fuseLook='coil', share=0.8,
   desc='The top of the rail line: four stages and a capacitor bank. The longest reach and the hardest hit there is.')),
 'sunLance': ('fusionLance', dict(name='Sun lance', fireRate=2, pen=80, range=95, beamW=0.32, col='#ffd0f0', fuseLook='plasma',
   bHasIncend=True, incend={'chance':0.3,'dps':8,'time':3},
   desc='The top of the beam line: a plasma-sheathed beam. Long reach, extreme piercing, and it sets the target alight.')),
 'tempest': ('stormCoil', dict(name='Tempest coil', chain=0.9, chains=7, range=46, pen=70, col='#e8d8ff', fuseLook='coil', share=0.8,
   desc='The top of the lightning line: each bolt jumps seven times. A whole robot lit up at once.')),
 'doomsday': ('hunter', dict(name='Doomsday battery', salvo=6, salvoGap=0.18, fireRate=0.3, pen=60, splash=4.5, range=110, col='#ff6a6a', fuseLook='coil', share=0.8,
   bHeavy=True, desc='The top of the missile line: six guided heavy missiles per salvo. Each one finds the target.')),
 'earthshaker': ('thunder', dict(name='Earthshaker', splash=9, range=100, col='#ffe090', fuseLook='coil', share=0.8,
   cluster={'n':6,'damage':26,'splash':2.8}, bHasIncend=True, incend={'chance':0.3,'dps':6,'time':3},
   desc='The top of the artillery line: a siege mortar. Each shell bursts into six burning bomblets.')),
}
# existing tier I guns whose trait carries them below the usual share (piercing, splash, guidance)
TRAIT_SHARE = {'gauss':0.7,'plasmaH':0.68,'swarm':0.72,'cluster':0.7,'heavyMortar':0.75,'coil':0.72,'tesla':0.75,'plasmaL':0.75,'firebomb':0.75,'incMg':0.72,'incHmg':0.75}

tiers = {}
for k, v in W.items(): tiers[k] = 0 if not v['bFused'] else None
recipes = [(a,b,r,1) for a,b,r in T1] + [(a,b,r,2) for a,b,r in T2] + [(a,b,r,3) for a,b,r in T3]
byres = {}
for a,b,r,t in recipes: byres.setdefault(r, []).append((a,b))

order = [r for _,_,r,_ in recipes]
seen = []
for r in order:
    if r not in seen: seen.append(r)
report = []
for r in seen:
    t = max(1 + max(tiers.get(a) or 0, tiers.get(b) or 0) for a,b in byres[r])
    tiers[r] = t
    if r in NEW:
        tpl, ov = NEW[r]
        v = copy.deepcopy(W[tpl]); ov = dict(ov)
        share = ov.pop('share', SHARE); hm = ov.pop('heatMul', 0.8)
        for kk, vv in ov.items(): v[kk] = vv
        if v['burn']['dps'] > 0: v['bHasBurn'] = True
        v['bFused'] = True; v['fuseBase'] = W[tpl].get('fuseBase') or tpl
        if 'bGuided' not in ov: v['bGuided'] = W[tpl]['bGuided']
        need = max(max(share * (dps(W[a]) + dps(W[b])), MINUP * max(dps(W[a]), dps(W[b]))) for a,b in byres[r])
        v['damage'] = round(need / (v['pellets'] * v['salvo'] * v['fireRate']), 1)
        v['weight'] = round(0.78 * min(W[a]['weight'] + W[b]['weight'] for a,b in byres[r]), 1)
        v['heat'] = round(hm * min(hps(W[a]) + hps(W[b]) for a,b in byres[r]) / v['fireRate'], 2)
        v['hp'] = round(max(W[a]['hp'] for a,b in byres[r] for a in (a,b)) * 1.1)
        W[r] = v
    v = W[r]
    v['fuseTier'] = t
    if r not in NEW:  # existing tier I gun: raise damage to the share floor if it falls short
        share = TRAIT_SHARE.get(r, SHARE)
        need = max(share * (dps(W[a]) + dps(W[b])) for a,b in byres[r])
        if dps(v) < need - 0.5:
            v['damage'] = round(need / (v['pellets'] * v['salvo'] * v['fireRate']), 1)
        mw = min(W[a]['weight'] + W[b]['weight'] for a,b in byres[r])
        if v['weight'] > 0.85 * mw: v['weight'] = round(0.8 * mw, 1)
for k, v in W.items():
    v.setdefault('fuseTier', 0)
    if not v['bFused']: v['fuseTier'] = 0
for k in list(W): # keep fuseTier right after bFused for readability
    v = W[k]; nv = {}
    for kk, vv in v.items():
        if kk == 'fuseTier': continue
        nv[kk] = vv
        if kk == 'bFused': nv['fuseTier'] = v['fuseTier']
    W[k] = nv

# signature effects of the tier II/III guns (RobotWeaponFx.h)
FX = {'hellfire':'thermite','reaper':'thermite','typhoon':'precision','shredder':'rotary','dragonMaw':'dragon',
      'inferno':'inferno','phoenix':'phoenix','siege':'he','warhammer':'he','railCarbine':'rail','massDriver':'rail',
      'starfall':'rail','plasmaRep':'plasma','fusionLance':'fusion','sunLance':'fusion','stormCoil':'storm','tempest':'storm',
      'hydra':'missile','hunter':'missile','doomsday':'missile','thunder':'artillery','carpet':'artillery','earthshaker':'artillery'}
for k, v in W.items():
    nv = {}
    for kk, vv in v.items():
        if kk == 'fx': continue
        nv[kk] = vv
        if kk == 'fuseLook': nv['fx'] = FX.get(k, '')
    W[k] = nv
d['fusions'] = [{'a':a,'b':b,'result':r} for a,b,r,_ in recipes]
# keep the balance keys (gainKeep, heavyKinds...): the game compresses these damage values when it loads (docs/BALANCE.md)
d['fusionRules'] = {**d.get('fusionRules', {}), 'costRate':[0.4,0.3,0.25], 'mkDrop':1, 'dpsShare':SHARE}

for r in seen:
    v = W[r]
    for a,b in byres[r]:
        sa, sb = dps(W[a]), dps(W[b])
        report.append((tiers[r], r, v['name'], a, b, round(sa), round(sb), round(dps(v)), round(dps(v)/(sa+sb),2), round(dps(v)/max(sa,sb),2), W[a]['weight']+W[b]['weight'], v['weight']))
for row in report: print(*row, sep='\t')
if out:
    open(out,'w').write(json.dumps(d, indent=1, ensure_ascii=False))
