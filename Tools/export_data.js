const fs = require('fs');
// Usage: node export_data.js path/to/index.html Content/Data/RobotDuelData.json
const html = fs.readFileSync(process.argv[2], 'utf8');
const a = html.indexOf('const DATA = {'), b = html.indexOf('DATA.warMap = genWarMap(7);');
if (a < 0 || b < 0) throw new Error('Could not find the DATA block in ' + process.argv[2]);
const src = html.slice(a, b + 'DATA.warMap = genWarMap(7);'.length);
const DATA = new Function(src + '\nreturn { DATA, FUSIONS };')();
const { DATA: D, FUSIONS } = DATA;
const v2 = a => ({ x: a[0], y: a[1] });
const map = (o, f) => Object.fromEntries(Object.entries(o).map(([k, v]) => [k, f(v, k)]));
const weapon = w => {
  const o = {
    name: w.name, shortName: w.short || '', kind: w.kind, desc: w.desc || '', ric: w.ric || 0, weight: w.weight || 0,
    damage: w.damage, pellets: w.pellets || 1, salvo: w.salvo || 1, salvoGap: w.salvoGap || 0, fireRate: w.fireRate || 1,
    speed: w.speed || 0, spread: w.spread || 0, pen: w.pen || 0, heat: w.heat || 0, range: w.range, impulse: w.impulse || 0,
    drop: w.drop || 0, hp: w.hp || 0, splash: w.splash || 0, chain: w.chain || 0, chains: w.chains || 1,
    bGuided: !!w.guided, bWarOnly: !!w.warOnly, bHeavy: !!w.heavy,
    bHasBurn: !!w.burn, burn: w.burn || { dps: 0, time: 0 },
    bHasIncend: !!w.incend, incend: w.incend || { chance: 0, dps: 0, time: 0 },
    bHasCluster: !!w.cluster, cluster: w.cluster || { n: 0, damage: 0, splash: 0 },
    size: w.size || 0, beamW: w.beamW || 0, boltW: w.boltW || 0, col: w.col || '', tracer: w.tracer || '', blast: w.blast || '', sfx: w.sfx || '',
    bFused: !!w.fuse, fuseBase: w.fuse ? w.fuse.base : '', fuseLook: w.fuse ? w.fuse.look : ''
  };
  return o;
};
const mapDef = M => ({
  radius: M.radius, wallHeight: M.wallHeight, spawnDistance: M.spawnDistance,
  pillars: (M.pillars || []).map(v2),
  lowWalls: (M.lowWalls || []).map(a => ({ x: a[0], z: a[1], length: a[2], rot: a[3] })),
  crates: (M.crates || []).map(a => ({ x: a[0], z: a[1], stack: a[2] || 0 })),
  barrels: (M.barrels || []).map(v2),
  containers: (M.containers || []).map(a => ({ x: a[0], z: a[1], rot: a[2], height: a[3], colorIdx: a[4] })),
  shops: (M.shops || []).map(v2),
  barrel: M.barrel
});
const out = {
  version: D.version,
  grades: D.grades,
  upgrades: D.upgrades,
  chassis: map(D.chassis, c => ({
    name: c.name, desc: c.desc, weight: c.weight, payload: c.payload, speedMult: c.speedMult, maneuver: c.maneuver,
    twistRate: c.twistRate, twistLimit: c.twistLimit, hp: c.hp, armor: c.armor, slots: c.slots, sockets: c.sockets,
    plateCols: c.plates.cols, plateRows: c.plates.rows, size: c.size, hip: c.hip, armScale: c.armScale || 1,
    cockpitStyle: c.cockpitStyle, ricochet: c.ricochet, cham: c.cham, superId: c.super
  })),
  legs: D.legs,
  reactors: D.reactors,
  armor: map(D.armor, a => ({ name: a.name, desc: a.desc, weight: a.weight, armor: a.armor, bHasTile: !!a.tile, tile: a.tile ? Object.assign({ slope: 0 }, a.tile) : { hp: 0, armor: 0, ricochet: 0, slope: 0 } })),
  weapons: map(D.weapons, weapon),
  supers: D.supers,
  droneGun: weapon(Object.assign({ range: 40 }, D.droneGun)),
  modules: map(D.modules, m => ({ name: m.name, type: m.type, weight: m.weight, desc: m.desc, mk: m.mk })),
  pilot: D.pilot,
  rules: Object.assign({}, D.rules, { crits: D.rules.crits.map(c => Object.assign({ cooling: 1, turn: 1, coreDamage: 0, pilotDamage: 0 }, c)) }),
  ai: D.ai,
  presets: D.presets.map(p => ({ name: p.name, loadout: { chassis: p.chassis, legs: p.legs, reactor: p.reactor, armor: p.armor, weapons: p.weapons, modules: p.modules } })),
  arena: mapDef(D.arena),
  warMap: mapDef(D.warMap),
  war: D.war,
  fusions: FUSIONS.map(f => ({ a: f[0], b: f[1], result: f[2] }))
};
fs.writeFileSync(process.argv[3], JSON.stringify(out, null, 1));
console.log('weapons', Object.keys(out.weapons).length, 'fusions', out.fusions.length, 'chassis', Object.keys(out.chassis).length);
