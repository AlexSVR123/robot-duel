// Renders every main-menu sound into Content/Audio/Menu: the theme (two stems that loop
// seamlessly), the hangar ambience bed, the random ambience events and the interface sounds.
// Everything is synthesised here from oscillators, noise and filters: no samples, no recordings
// and no third-party generator. Deterministic: the same script gives the same files.
//
//   node Tools/Music/make_menu_audio.js            render everything
//   node Tools/Music/make_menu_audio.js theme      only the theme (also: amb, ui)
//   node Tools/Music/make_menu_audio.js --report <dir>   also write a preview mix, statistics and a spectrogram
//
// To replace a sound with licensed or commissioned audio, drop a 16-bit PCM .wav with the same
// name into Content/Audio/Menu (see docs/MENU_AUDIO.md) and stop running this script for it.
'use strict';
const fs = require('fs'), path = require('path'), zlib = require('zlib');

const SR = 44100, TAU = Math.PI * 2;
const ROOT = path.resolve(__dirname, '..', '..');
const OUT = path.join(ROOT, 'Content', 'Audio', 'Menu');
const args = process.argv.slice(2);
const reportAt = args.indexOf('--report');
const REPORT = reportAt >= 0 ? path.resolve(args[reportAt + 1]) : null;
const PARTS = args.filter((x, i) => !x.startsWith('--') && (reportAt < 0 || i !== reportAt + 1));
const want = (k) => PARTS.length === 0 || PARTS.includes(k);

// ------------------------------------------------------------------ helpers
function rng(seed) { let s = seed >>> 0; return () => { s = (s + 0x6D2B79F5) >>> 0; let t = s; t = Math.imul(t ^ (t >>> 15), t | 1); t ^= t + Math.imul(t ^ (t >>> 7), t | 61); return ((t ^ (t >>> 14)) >>> 0) / 4294967296; }; }
const clamp = (x, a, b) => x < a ? a : x > b ? b : x;
const hz = (m) => 440 * Math.pow(2, (m - 69) / 12);
const st = (n) => ({ L: new Float32Array(n), R: new Float32Array(n), n });
const panGains = (p) => { const a = (clamp(p, -1, 1) + 1) * Math.PI / 4; return [Math.cos(a), Math.sin(a)]; };
function polyblep(t, dt) { if (t < dt) { t /= dt; return t + t - t * t - 1; } if (t > 1 - dt) { t = (t - 1) / dt; return t * t + t + t + 1; } return 0; }

/** RBJ biquad run in place over a mono array. */
function biquad(x, type, f, q, gainDb = 0) {
	const w = TAU * clamp(f, 10, SR * 0.45) / SR, c = Math.cos(w), s = Math.sin(w), al = s / (2 * q), A = Math.pow(10, gainDb / 40);
	let b0, b1, b2, a0, a1, a2;
	if (type === 'lp') { b0 = (1 - c) / 2; b1 = 1 - c; b2 = b0; a0 = 1 + al; a1 = -2 * c; a2 = 1 - al; }
	else if (type === 'hp') { b0 = (1 + c) / 2; b1 = -(1 + c); b2 = b0; a0 = 1 + al; a1 = -2 * c; a2 = 1 - al; }
	else if (type === 'bp') { b0 = al; b1 = 0; b2 = -al; a0 = 1 + al; a1 = -2 * c; a2 = 1 - al; }
	else { b0 = 1 + al * A; b1 = -2 * c; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * c; a2 = 1 - al / A; } // peak
	b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
	let x1 = 0, x2 = 0, y1 = 0, y2 = 0;
	for (let i = 0; i < x.length; i++) { const v = x[i], y = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = v; y2 = y1; y1 = y; x[i] = y; }
	return x;
}
const both = (b, fn) => { fn(b.L); fn(b.R); return b; };
function noise(n, r, color = 'white') {
	const o = new Float32Array(n);
	if (color === 'white') { for (let i = 0; i < n; i++) o[i] = r() * 2 - 1; return o; }
	if (color === 'pink') { let b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0; for (let i = 0; i < n; i++) { const w = r() * 2 - 1; b0 = 0.99886 * b0 + w * 0.0555179; b1 = 0.99332 * b1 + w * 0.0750759; b2 = 0.969 * b2 + w * 0.153852; b3 = 0.8665 * b3 + w * 0.3104856; b4 = 0.55 * b4 + w * 0.5329522; b5 = -0.7616 * b5 - w * 0.016898; o[i] = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362) * 0.11; b6 = w * 0.115926; } return o; }
	let z = 0; for (let i = 0; i < n; i++) { z = z * 0.997 + (r() * 2 - 1) * 0.06; o[i] = z; } return o; // brown
}
function mixMono(bus, mono, at, gain = 1, pan = 0) {
	const [gl, gr] = panGains(pan); at = Math.floor(at);
	for (let i = 0; i < mono.length; i++) { let k = at + i; if (k < 0) { if (!bus.wrap) continue; k += bus.wrap; } if (k >= bus.n) break; bus.L[k] += mono[i] * gain * gl; bus.R[k] += mono[i] * gain * gr; }
}
function add(dst, src, gain = 1) { const n = Math.min(dst.n, src.n); for (let i = 0; i < n; i++) { dst.L[i] += src.L[i] * gain; dst.R[i] += src.R[i] * gain; } return dst; }
function peak(b) { let p = 0; for (let i = 0; i < b.n; i++) { const a = Math.abs(b.L[i]), c = Math.abs(b.R[i]); if (a > p) p = a; if (c > p) p = c; } return p; }
function scale(b, g) { for (let i = 0; i < b.n; i++) { b.L[i] *= g; b.R[i] *= g; } return b; }
function monoOf(b) { const o = new Float32Array(b.n); for (let i = 0; i < b.n; i++) o[i] = (b.L[i] + b.R[i]) * 0.5; return o; }
function normMono(x, to = 0.8) { let p = 0; for (const v of x) if (Math.abs(v) > p) p = Math.abs(v); if (p > 0) { const g = to / p; for (let i = 0; i < x.length; i++) x[i] *= g; } return x; }
function fadeEnds(x, inS = 0.004, outS = 0.03) { const a = Math.floor(inS * SR), b = Math.floor(outS * SR); for (let i = 0; i < a && i < x.length; i++) x[i] *= i / a; for (let i = 0; i < b && i < x.length; i++) x[x.length - 1 - i] *= i / b; return x; }

/** Hall: 8-line feedback delay network with a Hadamard mix, damping and input diffusion. Returns the wet signal only. */
function reverb(src, { rt = 3, damp = 4500, pre = 0.025, lowcut = 110, size = 1 } = {}) {
	const n = src.n, out = st(n);
	const dl = [1933, 2143, 2473, 2767, 3217, 3557, 3907, 4127].map((d) => Math.round(d * size));
	const buf = dl.map((d) => new Float32Array(d)), idx = new Int32Array(8), lz = new Float64Array(8);
	const g = dl.map((d) => Math.pow(10, -3 * d / (rt * SR))), a = Math.exp(-TAU * damp / SR);
	const apD = [[142, 379], [107, 277]].map((p) => p.map((d) => ({ b: new Float32Array(d), i: 0 })));
	const preN = Math.max(1, Math.floor(pre * SR)), pL = new Float32Array(preN), pR = new Float32Array(preN); let pi = 0;
	const hc = Math.exp(-TAU * lowcut / SR); let hl = 0, hr = 0;
	const v = new Float64Array(8), norm = 1 / Math.sqrt(8);
	for (let i = 0; i < n; i++) {
		let xl = pL[pi], xr = pR[pi]; pL[pi] = src.L[i]; pR[pi] = src.R[i]; if (++pi >= preN) pi = 0;
		hl = hl * hc + xl * (1 - hc); xl -= hl; hr = hr * hc + xr * (1 - hc); xr -= hr;
		for (let c = 0; c < 2; c++) { let x = c ? xr : xl; for (const ap of apD[c]) { const d = ap.b[ap.i], y = d - 0.62 * x; ap.b[ap.i] = x + 0.62 * y; if (++ap.i >= ap.b.length) ap.i = 0; x = y; } if (c) xr = x; else xl = x; }
		for (let k = 0; k < 8; k++) { const o = buf[k][idx[k]]; lz[k] = o * (1 - a) + lz[k] * a; v[k] = lz[k] * g[k]; }
		out.L[i] = (v[0] - v[2] + v[4] - v[6]) * 0.5; out.R[i] = (v[1] - v[3] + v[5] - v[7]) * 0.5;
		for (let h = 1; h < 8; h <<= 1) for (let k = 0; k < 8; k += h << 1) for (let j = k; j < k + h; j++) { const p = v[j], q = v[j + h]; v[j] = p + q; v[j + h] = p - q; }
		for (let k = 0; k < 8; k++) { buf[k][idx[k]] = v[k] * norm + (k & 1 ? xr : xl) * 0.5; if (++idx[k] >= dl[k]) idx[k] = 0; }
	}
	return out;
}
function withReverb(mono, tail, opt, wet) { const n = mono.length + Math.floor(tail * SR), b = st(n); mixMono(b, mono, 0, 1, 0); const w = reverb(b, opt); return monoOf(add(b, w, wet)); }

function writeWav(file, chans, to16 = true) {
	const n = chans[0].length, ch = chans.length, data = Buffer.alloc(n * ch * 2), r = rng(977);
	for (let i = 0; i < n; i++) for (let c = 0; c < ch; c++) { const d = (r() - r()) / 32768; data.writeInt16LE(Math.round(clamp(chans[c][i] + d, -1, 1) * 32767), (i * ch + c) * 2); }
	const h = Buffer.alloc(44); h.write('RIFF', 0); h.writeUInt32LE(36 + data.length, 4); h.write('WAVEfmt ', 8); h.writeUInt32LE(16, 16); h.writeUInt16LE(1, 20); h.writeUInt16LE(ch, 22); h.writeUInt32LE(SR, 24); h.writeUInt32LE(SR * ch * 2, 28); h.writeUInt16LE(ch * 2, 32); h.writeUInt16LE(16, 34); h.write('data', 36); h.writeUInt32LE(data.length, 40);
	fs.mkdirSync(path.dirname(file), { recursive: true }); fs.writeFileSync(file, Buffer.concat([h, data]));
	console.log(`${path.relative(ROOT, file)}  ${(n / SR).toFixed(2)} s  ${ch} ch  ${((44 + data.length) / 1048576).toFixed(2)} MB`);
}

// ------------------------------------------------------------------ instruments
/** A section of detuned saw voices through an envelope-following low-pass: brass, strings and synth pads all come from here. */
function ens(bus, start, f, dur, vel, o, r) {
	const voices = o.voices || 4, det = o.det === undefined ? 10 : o.det, att = o.att || 0.05, rel = o.rel || 0.3, decay = o.decay || 0;
	const pan = o.pan || 0, spread = o.spread === undefined ? 0.2 : o.spread, fcBase = o.fcBase === undefined ? 800 : o.fcBase, fcEnv = o.fcEnv === undefined ? 3000 : o.fcEnv, fcKey = o.fcKey || 1.5;
	const vibD = o.vib === undefined ? 0.003 : o.vib, vibR = o.vibRate || 5, q = o.q || 1, tremD = o.trem || 0, tremR = o.tremRate || 11, jit = o.jit === undefined ? 0.015 : o.jit, scoop = o.scoop || 0, swell = o.swell || 0, pulse = o.pulse || 0;
	const n = Math.floor((dur + rel * 4) * SR), g = vel / Math.sqrt(voices) * (o.gain || 1), fadeN = 441;
	for (let v = 0; v < voices; v++) {
		const pos = voices > 1 ? (v / (voices - 1) - 0.5) * 2 : 0;
		const d = Math.pow(2, (pos * det + (r() - 0.5) * det * 0.6) / 1200), [gl, gr] = panGains(pan + pos * spread);
		const off = Math.floor(start + r() * jit * SR), vr = vibR * (0.9 + 0.2 * r()), vph = r() * TAU, tph = r() * TAU, tr = tremR * (0.92 + 0.16 * r());
		let ph = r(), lp = 0, bp = 0, lp2 = 0, bp2 = 0;
		for (let i = 0; i < n; i++) {
			const t = i / SR;
			let e = t < att ? t / att : 1; e = e * e * (3 - 2 * e);
			if (decay > 0 && t > att) e *= Math.exp(-(t - att) / decay);
			if (swell) e *= (1 - swell) + swell * Math.min(1, t / dur);
			if (t > dur) e *= Math.exp(-(t - dur) / rel);
			if (i > n - fadeN) e *= (n - i) / fadeN;
			const fr = f * d * (1 + vibD * Math.min(1, t * 2) * Math.sin(vph + TAU * vr * t)) * (1 - scoop * Math.exp(-t * 40)), dt = fr / SR;
			ph += dt; if (ph >= 1) ph -= 1;
			let s = 2 * ph - 1 - polyblep(ph, dt);
			if (pulse) { let p2 = ph + 0.5; if (p2 >= 1) p2 -= 1; s = s * (1 - pulse) + (s - (2 * p2 - 1 - polyblep(p2, dt))) * pulse; }
			let fc = fr * fcKey + fcBase + fcEnv * e * e; if (fc > 6500) fc = 6500;
			const k = 2 * Math.sin(Math.PI * fc / SR);
			lp += k * bp; bp += k * (s - lp - q * bp);
			lp2 += k * bp2; bp2 += k * (lp - lp2 - 1.4 * bp2);
			let a = lp2 * e * g; if (tremD) a *= 1 - tremD * (0.5 + 0.5 * Math.sin(tph + TAU * tr * t));
			let idx = off + i; if (idx < 0 && bus.wrap) idx += bus.wrap; if (idx >= 0 && idx < bus.n) { bus.L[idx] += a * gl; bus.R[idx] += a * gr; }
		}
	}
}
function taiko(vel, r, f0 = 70, len = 1.7) {
	const n = Math.floor(len * SR), o = new Float32Array(n); let ph = 0, nz = 0, ph2 = 0;
	const hard = 0.4 + 0.6 * vel, cut = Math.exp(-TAU * (500 + 900 * vel) / SR);
	for (let i = 0; i < n; i++) {
		const t = i / SR, f = f0 * (1 + (0.6 + 0.9 * vel) * Math.exp(-t * 28));
		ph += TAU * f / SR; ph2 += TAU * f * 1.593 / SR;
		nz = nz * cut + (r() * 2 - 1) * (1 - cut);
		o[i] = (Math.sin(ph) * Math.exp(-t * 3.4) + Math.sin(ph2) * Math.exp(-t * 8) * 0.28 * hard + nz * Math.exp(-t * 16) * 2.2 * hard + (r() * 2 - 1) * Math.exp(-t * 260) * 0.22 * hard) * vel;
	}
	return fadeEnds(o, 0.0005, 0.05);
}
function subBoom(vel, len = 3) { const n = Math.floor(len * SR), o = new Float32Array(n); let ph = 0; for (let i = 0; i < n; i++) { const t = i / SR; ph += TAU * (34 + 26 * Math.exp(-t * 9)) / SR; o[i] = Math.sin(ph) * Math.exp(-t * 1.5) * Math.min(1, t * 300) * vel; } return fadeEnds(o, 0, 0.1); }
function snare(vel, r) {
	const n = Math.floor(0.22 * SR), o = noise(n, r); biquad(o, 'bp', 2100, 0.7); biquad(o, 'hp', 320, 0.7);
	for (let i = 0; i < n; i++) { const t = i / SR; o[i] = (o[i] * Math.exp(-t * 26) * 1.6 + Math.sin(TAU * 185 * t) * Math.exp(-t * 34) * 0.5) * vel; }
	return fadeEnds(o, 0.0003, 0.01);
}
function anvil(vel, r, base = 520) {
	const n = Math.floor(2.4 * SR), o = new Float32Array(n), parts = [[1, 1, 1.4], [2.76, 0.6, 2.2], [4.07, 0.45, 3], [5.4, 0.35, 3.8], [8.93, 0.2, 6]];
	for (const [m, a, d] of parts) { const f = base * m * (1 + (r() - 0.5) * 0.01), p = r() * TAU; for (let i = 0; i < n; i++) { const t = i / SR; o[i] += Math.sin(p + TAU * f * t) * a * Math.exp(-t * d); } }
	for (let i = 0; i < 300; i++) o[i] += (r() * 2 - 1) * Math.exp(-i / 40) * 0.8;
	for (let i = 0; i < n; i++) o[i] *= vel * 0.5;
	return fadeEnds(o, 0.0003, 0.05);
}
function cymbalSwell(rise, r, tail = 2.5) {
	const n = Math.floor((rise + tail) * SR), o = noise(n, r); biquad(o, 'hp', 3200, 0.7); biquad(o, 'peak', 6500, 1, 5);
	for (let i = 0; i < n; i++) { const t = i / SR; o[i] *= t < rise ? Math.pow(t / rise, 3) : Math.exp(-(t - rise) * 2.2); }
	return o;
}

// ------------------------------------------------------------------ the theme
// "Iron Vigil": D minor, 72 BPM, 28 bars (93.3 s). Bars 1-8 a quiet march, 9-16 the horn theme,
// 17-24 the full statement, 25-28 a fall back into bar 1.
function renderTheme() {
	const r = rng(20261202), BPM = 72, SPB = SR * 60 / BPM, BARS = 28, N = Math.round(BARS * 4 * SPB), TAIL = 9 * SR;
	const at = (bar, beat) => ((bar - 1) * 4 + (beat - 1)) * SPB, sec = (beats) => beats * 60 / BPM;
	const mk = () => { const b = st(N + TAIL); b.wrap = N; return b; }; // anything that starts before bar 1 belongs to the end of the loop
	// buses: lead stem (brass, choir, drums, high strings) and bed stem (pads, pulse, low march)
	const brassB = mk(), choirB = mk(), drumB = mk(), hiB = mk(), padB = mk(), pulseB = mk(), ostB = mk(), softDrumB = mk();
	const CH = { Dm: [38, [62, 65, 69]], Bb: [34, [58, 62, 65]], F: [41, [60, 65, 69]], C: [36, [60, 64, 67]], Gm: [31, [58, 62, 67]], A: [33, [61, 64, 69]], DmA: [33, [62, 65, 69]] };
	const prog = ['Dm', 'Dm', 'Bb', 'Bb', 'Gm', 'Gm', 'A', 'A', 'Dm', 'Bb', 'F', 'C', 'Dm', 'Bb', 'Gm', 'A', 'Dm', 'Bb', 'F', 'C', 'Gm', 'DmA', 'Bb', 'A', 'Dm', 'Dm', 'Bb', 'A'];
	const sect = (bar) => bar <= 8 ? 0 : bar <= 16 ? 1 : bar <= 24 ? 2 : 3;

	for (let bar = 1; bar <= BARS; bar++) {
		const [root, tri] = CH[prog[bar - 1]], s = sect(bar), fifth = prog[bar - 1] === 'DmA' ? 38 : root + 7;
		const held = bar < BARS && prog[bar] === prog[bar - 1] ? 1 : 0, first = bar === 1 || prog[bar - 2] !== prog[bar - 1];
		// --- bed: low pad (root + fifth), string pad on the triad
		if (first) {
			const len = sec(4 * (1 + held)) + 0.3, v = [0.42, 0.5, 0.6, 0.45][s];
			ens(padB, at(bar, 1) - 0.25 * SR, hz(root), len, v, { voices: 5, det: 9, att: 0.5, rel: 0.5, fcBase: 180, fcEnv: 240, fcKey: 1, vib: 0.001, spread: 0.5 }, r);
			ens(padB, at(bar, 1) - 0.25 * SR, hz(root + 7), len, v * 0.55, { voices: 4, det: 8, att: 0.6, rel: 0.5, fcBase: 200, fcEnv: 260, fcKey: 1, vib: 0.001, spread: 0.6 }, r);
			{ const n = Math.floor((len + 1.5) * SR), sub = new Float32Array(n), f = hz(root); for (let i = 0; i < n; i++) { const t = i / SR; sub[i] = Math.sin(TAU * f * t) * Math.min(1, t / 0.4) * (t > len ? Math.exp(-(t - len) * 4) : 1) * 0.3 * v; } mixMono(padB, fadeEnds(sub), at(bar, 1) - 0.25 * SR, 1, 0); }
			for (const m of tri) ens(padB, at(bar, 1) - 0.3 * SR, hz(m - (m > 64 ? 12 : 0)), len, [0.2, 0.26, 0.3, 0.22][s], { voices: 6, det: 13, att: 0.7, rel: 0.7, fcBase: 500, fcEnv: 1300, vib: 0.0035, vibRate: 5.3, spread: 0.8 }, r);
		}
		// --- bed: synth pulse in eighths, opening up through the piece
		for (let e = 0; e < 8; e++) {
			const v = [0.34, 0.44, 0.56, 0.36][s] * (e % 2 ? 0.72 : 1) * (e === 0 ? 1.15 : 1);
			ens(pulseB, at(bar, 1 + e * 0.5), hz(root), sec(0.32), v, { voices: 2, det: 6, att: 0.006, rel: 0.05, decay: 0.16, fcBase: 110 + [0, 60, 150, 30][s], fcEnv: 380 + [0, 200, 520, 80][s], fcKey: 1, vib: 0, spread: 0.15, jit: 0.001, pulse: 0.3 }, r);
		}
		// --- bed: the march in the low strings: eighth, two sixteenths
		for (let b = 1; b <= 4; b++) {
			const alt = b % 2 === 0, notes = alt ? [root + 12, fifth + 12, root + 24] : [root + 12, root + 12, root + 12];
			[[0, 1], [0.5, 0.62], [0.75, 0.74]].forEach(([o, a], k) => {
				const v = [0.3, 0.42, 0.56, 0.32][s] * a * (b === 1 && k === 0 ? 1.2 : 1);
				ens(ostB, at(bar, b + o), hz(notes[k]), sec(0.2), v, { voices: 5, det: 12, att: 0.012, rel: 0.07, decay: 0.13, fcBase: 500, fcEnv: 2400, vib: 0, pan: 0.3, spread: 0.35, jit: 0.012 }, r);
				if (s === 2) ens(ostB, at(bar, b + o), hz(notes[k] + 12), sec(0.18), v * 0.55, { voices: 4, det: 12, att: 0.01, rel: 0.06, decay: 0.11, fcBase: 700, fcEnv: 2800, vib: 0, pan: -0.25, spread: 0.35, jit: 0.012 }, r);
			});
		}
		// --- lead: low brass holding the harmony
		if (s === 1) ens(brassB, at(bar, 1), hz(root + 12), sec(3.7), 0.34, { voices: 3, det: 6, att: 0.09, rel: 0.2, fcBase: 150, fcEnv: 900, vib: 0.0015, pan: 0.3, spread: 0.1, scoop: 0.01 }, r);
		if (s === 2) {
			ens(brassB, at(bar, 1), hz(root + 12), sec(3.6), 0.6, { voices: 4, det: 7, att: 0.06, rel: 0.2, fcBase: 250, fcEnv: 2300, vib: 0.0015, pan: 0.35, spread: 0.15, scoop: 0.012 }, r);
			ens(brassB, at(bar, 1), hz(root), sec(3.6), 0.5, { voices: 3, det: 6, att: 0.07, rel: 0.2, fcBase: 150, fcEnv: 1500, vib: 0.001, pan: 0.1, spread: 0.1, scoop: 0.012 }, r);
			ens(brassB, at(bar, 1), hz(fifth + 12), sec(3.6), 0.42, { voices: 3, det: 7, att: 0.07, rel: 0.2, fcBase: 250, fcEnv: 2000, vib: 0.0015, pan: 0.2, spread: 0.15, scoop: 0.012 }, r);
		}
		// --- lead: choir and high strings in the full statement, thinning out after it
		if (s === 2 || bar === 25) {
			const len = sec(bar === 25 ? 7.5 : 3.9), v = bar === 25 ? 0.3 : 0.42;
			for (const m of tri) { ens(choirB, at(bar, 1) - 0.1 * SR, hz(m), len, v, { voices: 6, det: 16, att: 0.35, rel: 0.6, fcBase: 2600, fcEnv: 1500, vib: 0.006, vibRate: 5.6, spread: 0.9, pulse: 0.25 }, r); ens(choirB, at(bar, 1) - 0.1 * SR, hz(m - 12), len, v * 0.8, { voices: 5, det: 14, att: 0.35, rel: 0.6, fcBase: 2200, fcEnv: 1200, vib: 0.006, vibRate: 5.2, spread: 0.9, pulse: 0.25 }, r); }
		}
		if (s === 2 || (bar >= 13 && bar <= 16)) {
			const top = tri[2] + 12, v = s === 2 ? 0.34 : 0.17;
			ens(hiB, at(bar, 1) - 0.15 * SR, hz(top), sec(3.95), v, { voices: 7, det: 14, att: 0.3, rel: 0.5, fcBase: 1500, fcEnv: 3000, vib: 0.005, vibRate: 5.8, pan: -0.4, spread: 0.4, trem: s === 2 ? 0.45 : 0, tremRate: 12 }, r);
			if (s === 2) ens(hiB, at(bar, 1) - 0.15 * SR, hz(tri[0] + 12), sec(3.95), v * 0.8, { voices: 6, det: 14, att: 0.3, rel: 0.5, fcBase: 1400, fcEnv: 2600, vib: 0.005, vibRate: 5.5, pan: -0.2, spread: 0.4, trem: 0.45, tremRate: 11.3 }, r);
		}
	}
	// --- lead: the theme
	const mel = [[9, 1, 2, 62], [9, 3, 1, 65], [9, 4, 1, 64], [10, 1, 3, 62], [10, 4, 1, 58], [11, 1, 2, 60], [11, 3, 1, 65], [11, 4, 1, 69], [12, 1, 3, 67], [12, 4, 1, 64],
		[13, 1, 2, 65], [13, 3, 1, 69], [13, 4, 1, 67], [14, 1, 3, 65], [14, 4, 1, 62], [15, 1, 2, 67], [15, 3, 1, 70], [15, 4, 1, 69], [16, 1, 4, 69],
		[17, 1, 2, 62], [17, 3, 1, 65], [17, 4, 1, 64], [18, 1, 3, 62], [18, 4, 1, 58], [19, 1, 2, 60], [19, 3, 1, 65], [19, 4, 1, 69], [20, 1, 3, 67], [20, 4, 1, 64],
		[21, 1, 2, 70], [21, 3, 1, 74], [21, 4, 1, 72], [22, 1, 3, 69], [22, 4, 1, 65], [23, 1, 2, 67], [23, 3, 1, 65], [23, 4, 1, 62], [24, 1, 4, 64], [25, 1, 7, 62]];
	for (const [bar, beat, len, m] of mel) {
		const s = sect(bar), d = sec(len) * 0.97, swell = (bar === 16 || bar === 24) ? 0.5 : 0;
		const horn = { voices: 4, det: 8, att: 0.075, rel: 0.16, fcBase: 300, fcEnv: s === 2 ? 3400 : 1900, vib: 0.003, vibRate: 5, pan: -0.25, spread: 0.18, scoop: 0.012, swell, jit: 0.02 };
		if (s === 1) ens(brassB, at(bar, beat), hz(m), d, 0.62, horn, r);
		else if (s === 2) {
			ens(brassB, at(bar, beat), hz(m), d, 0.8, horn, r);
			ens(brassB, at(bar, beat), hz(m + 12), d, 0.42, { ...horn, voices: 3, att: 0.05, fcBase: 700, fcEnv: 4600, pan: 0.12, q: 0.8 }, r);
			ens(brassB, at(bar, beat), hz(m - 12), d, 0.66, { ...horn, att: 0.06, fcEnv: 2400, pan: 0.32 }, r);
		} else { ens(brassB, at(bar, beat), hz(m), d, 0.4, { ...horn, fcEnv: 900, rel: 0.9 }, r); ens(brassB, at(bar, beat), hz(m - 12), d, 0.36, { ...horn, fcEnv: 800, pan: 0.3, rel: 0.9 }, r); }
	}
	// the two low blasts that open each half of the full statement
	for (const [bar, m] of [[17, 26], [21, 31]]) for (const o of [0, 12]) ens(brassB, at(bar, 1), hz(m + o), sec(5.5), o ? 0.75 : 0.9, { voices: 5, det: 14, att: 0.05, rel: 0.5, fcBase: 200, fcEnv: 2800, vib: 0.001, spread: 0.6, scoop: 0.02, decay: 4 }, r);

	// --- drums
	const hit = (bus, bar, beat, vel, sub = 0) => {
		[[62, -0.3], [72, 0.05], [84, 0.3]].forEach(([f, p], k) => mixMono(bus, taiko(vel * (0.85 + 0.3 * r()), r, f * (0.97 + 0.06 * r())), at(bar, beat) + (k ? r() * 0.014 * SR : 0), 0.6, p));
		if (sub) mixMono(bus, subBoom(sub), at(bar, beat), 0.7, 0);
	};
	const gallop = (bar, v) => { for (let b = 1; b <= 4; b++) [[0, 1], [0.5, 0.6], [0.75, 0.72]].forEach(([o, a]) => mixMono(drumB, snare(v * a * (0.9 + 0.2 * r()), r), at(bar, b + o) + r() * 0.004 * SR, 0.5, 0.18)); };
	for (const bar of [1, 3, 5, 7]) hit(softDrumB, bar, 1, 0.42, 0.3);
	hit(softDrumB, 8, 3, 0.36); hit(softDrumB, 8, 4, 0.5); hit(softDrumB, 8, 4.5, 0.62);
	hit(softDrumB, 27, 1, 0.4, 0.25); hit(softDrumB, 28, 4.5, 0.3);
	mixMono(drumB, cymbalSwell(sec(4), r), at(8, 1), 0.1, -0.2);
	for (let bar = 9; bar <= 16; bar++) {
		hit(drumB, bar, 1, 0.8, 0.5); hit(drumB, bar, 2.5, 0.5); hit(drumB, bar, 4, 0.55);
		if (bar === 12 || bar === 16) { hit(drumB, bar, 4.5, 0.6); hit(drumB, bar, 4.75, 0.7); }
		gallop(bar, 0.2 + 0.012 * (bar - 9));
	}
	for (let i = 0; i < 16; i++) mixMono(drumB, snare(0.14 + 0.03 * i, r), at(16, 3 + i * 0.125), 0.5, 0.18);
	mixMono(drumB, cymbalSwell(sec(4), r), at(16, 1), 0.16, 0.2);
	for (let bar = 17; bar <= 24; bar++) {
		hit(drumB, bar, 1, 1, 0.85); hit(drumB, bar, 2.5, 0.6); hit(drumB, bar, 3, 0.7); hit(drumB, bar, 4, 0.65); hit(drumB, bar, 4.5, 0.72);
		if (bar === 20) { hit(drumB, bar, 4.25, 0.6); hit(drumB, bar, 4.75, 0.8); }
		if (bar % 2 === 1) mixMono(drumB, anvil(bar === 17 || bar === 21 ? 0.8 : 0.45, r), at(bar, 1), 0.32, 0.4);
		gallop(bar, 0.36);
	}
	for (let i = 0; i < 8; i++) hit(drumB, 24, 3 + i * 0.25, 0.4 + 0.07 * i);
	mixMono(drumB, cymbalSwell(sec(4), r), at(24, 1), 0.18, -0.2);
	mixMono(drumB, cymbalSwell(sec(2), r), at(20, 3), 0.1, 0.2);
	hit(drumB, 25, 1, 1, 1); mixMono(drumB, anvil(0.5, r, 392), at(25, 1), 0.3, -0.4); hit(drumB, 26, 1, 0.38);

	// --- tone shaping, then both stems through the same hall
	both(choirB, (x) => { const a = Float32Array.from(x), b = Float32Array.from(x), c = Float32Array.from(x); biquad(a, 'bp', 650, 2.2); biquad(b, 'bp', 1080, 3); biquad(c, 'bp', 2500, 3.5); for (let i = 0; i < x.length; i++) x[i] = a[i] * 1.6 + b[i] * 1.1 + c[i] * 0.5 + x[i] * 0.12; });
	both(brassB, (x) => { biquad(x, 'peak', 520, 1, 2.5); biquad(x, 'peak', 1500, 1.2, 2); biquad(x, 'peak', 3600, 0.7, 4); biquad(x, 'hp', 45, 0.7); });
	both(hiB, (x) => biquad(x, 'hp', 220, 0.7)); both(ostB, (x) => biquad(x, 'hp', 60, 0.7)); both(padB, (x) => biquad(x, 'hp', 28, 0.7));
	const lead = mk(), bed = mk(), sendL = mk(), sendB = mk();
	for (const [b, dry, send] of [[brassB, 0.85, 0.5], [choirB, 0.5, 0.6], [drumB, 1, 0.5], [hiB, 0.6, 0.6]]) { add(lead, b, dry); add(sendL, b, dry * send); }
	for (const [b, dry, send] of [[padB, 0.9, 0.35], [pulseB, 0.85, 0.12], [ostB, 0.8, 0.4], [softDrumB, 1, 0.55]]) { add(bed, b, dry); add(sendB, b, dry * send); }
	add(lead, reverb(sendL, { rt: 3.4, damp: 4200 }), 1); add(bed, reverb(sendB, { rt: 3.1, damp: 3600 }), 1);
	// fold the tail over the start: the hall of bar 28 rings into bar 1, so the loop has no seam
	const fold = (b) => { const o = st(N); for (let i = 0; i < N; i++) { o.L[i] = b.L[i]; o.R[i] = b.R[i]; } for (let i = 0; i < TAIL; i++) { o.L[i] += b.L[N + i]; o.R[i] += b.R[N + i]; } return o; };
	const leadF = fold(lead), bedF = fold(bed);
	// one limiter curve from the full mix, applied to both stems, so the stems still add up to the mix
	const pre = 0.5 / rmsOf(add(add(st(N), leadF), bedF), Math.floor(at(17, 1)), Math.floor(at(25, 1)));
	scale(leadF, pre * 0.36); scale(bedF, pre * 0.36); // the loud section sits near -15 dBFS RMS before limiting
	const sum = add(add(st(N), leadF), bedF), ceil = 0.86, look = Math.floor(0.006 * SR), gain = new Float32Array(N);
	const need = new Float32Array(N); for (let i = 0; i < N; i++) { const p = Math.max(Math.abs(sum.L[i]), Math.abs(sum.R[i])); need[i] = p > ceil ? ceil / p : 1; }
	let g = 1; const relC = Math.exp(-1 / (0.25 * SR));
	for (let pass = 0; pass < 2; pass++) for (let i = 0; i < N; i++) { let m = 1; for (let k = 0; k <= look; k += 4) { const v = need[(i + k) % N]; if (v < m) m = v; } g = m < g ? g + (m - g) * 0.02 : m + (g - m) * relC; if (need[i] < g) g = need[i]; gain[i] = g; }
	for (let i = 0; i < N; i++) { leadF.L[i] *= gain[i]; leadF.R[i] *= gain[i]; bedF.L[i] *= gain[i]; bedF.R[i] *= gain[i]; }
	let minG = 1; for (const v of gain) if (v < minG) minG = v;
	console.log(`theme: ${BARS} bars at ${BPM} BPM, ${(N / SR).toFixed(2)} s, limiter down to ${(20 * Math.log10(minG)).toFixed(1)} dB`);
	return { lead: leadF, bed: bedF, N, at };
}
function rmsOf(b, a = 0, z = b.n) { let s = 0; for (let i = a; i < z; i++) s += b.L[i] * b.L[i] + b.R[i] * b.R[i]; return Math.sqrt(s / (2 * Math.max(1, z - a))); }

// ------------------------------------------------------------------ ambience
/** 44 s of hangar air: low rumble, wind through the doors, ventilation hum. Loops with a 4 s crossfade. */
function renderAmbBed() {
	const r = rng(77001), LEN = 44 * SR, X = 4 * SR, n = LEN + X, b = st(n);
	for (const ch of ['L', 'R']) {
		const rum = noise(n, r, 'brown'); biquad(rum, 'lp', 95, 0.7); biquad(rum, 'hp', 24, 0.7);
		const wind = noise(n, r, 'pink'), air = noise(n, r); biquad(air, 'bp', 5200, 0.6);
		// wind: a band that wanders, in slow gusts
		let lp = 0, bp = 0; const p1 = r() * TAU, p2 = r() * TAU, p3 = r() * TAU;
		for (let i = 0; i < n; i++) {
			const t = i / SR, gust = 0.5 + 0.28 * Math.sin(p1 + TAU * t / 11) + 0.22 * Math.sin(p2 + TAU * t / 5.5);
			const fc = 330 + 260 * gust + 90 * Math.sin(p3 + TAU * t / 7.3), k = 2 * Math.sin(Math.PI * fc / SR);
			lp += k * bp; const hp = wind[i] - lp - 0.9 * bp; bp += k * hp;
			const hum = Math.sin(TAU * 50 * t) * 0.012 + Math.sin(TAU * 100 * t + 1) * 0.007 + Math.sin(TAU * 150 * t + 2) * 0.003;
			b[ch][i] = rum[i] * 2.4 * (0.8 + 0.2 * Math.sin(p2 + TAU * t / 22)) + bp * (0.1 + 0.5 * gust * gust) + air[i] * 0.01 * (0.6 + 0.4 * gust) + hum;
		}
	}
	// a little shared content keeps the image from being two unrelated channels
	for (let i = 0; i < n; i++) { const m = (b.L[i] + b.R[i]) * 0.5; b.L[i] = b.L[i] * 0.75 + m * 0.25; b.R[i] = b.R[i] * 0.75 + m * 0.25; }
	const o = st(LEN);
	for (let i = 0; i < LEN; i++) { let l = b.L[i], rr = b.R[i]; if (i < X) { const a = i / X, fi = Math.sin(a * Math.PI / 2), fo = Math.cos(a * Math.PI / 2); l = l * fi + b.L[LEN + i] * fo; rr = rr * fi + b.R[LEN + i] * fo; } o.L[i] = l; o.R[i] = rr; }
	return scale(o, 0.5 / peak(o));
}
function artillery(seed, shots) {
	const r = rng(seed), n = 6 * SR, o = new Float32Array(n); let t0 = 0.15;
	for (let s = 0; s < shots; s++) {
		const a = Math.floor(t0 * SR), v = 0.6 + 0.4 * r(), f0 = 44 + 14 * r(), nz = noise(Math.floor(2.5 * SR), r, 'brown'); biquad(nz, 'lp', 160 + 90 * r(), 0.7); let ph = 0;
		for (let i = 0; i < nz.length && a + i < n; i++) { const t = i / SR; ph += TAU * (f0 * (0.6 + 0.8 * Math.exp(-t * 7))) / SR; o[a + i] += (Math.sin(ph) * Math.exp(-t * 4.5) * 0.9 + nz[i] * 14 * Math.exp(-t * 1.9) * Math.min(1, t * 80)) * v; }
		t0 += 0.3 + 0.9 * r();
	}
	const e = new Float32Array(n); for (const [d, g] of [[0.41, 0.45], [0.97, 0.3], [1.8, 0.18]]) { const k = Math.floor(d * SR); for (let i = k; i < n; i++) e[i] += o[i - k] * g; }
	biquad(e, 'lp', 260, 0.7); for (let i = 0; i < n; i++) o[i] += e[i];
	biquad(o, 'lp', 520, 0.7);
	return fadeEnds(normMono(withReverb(o, 3.5, { rt: 4.5, damp: 1400, lowcut: 30 }, 0.9), 0.8), 0.01, 0.8);
}
function gunfire(seed) {
	const r = rng(seed), n = 5 * SR, o = new Float32Array(n); let t0 = 0.1;
	for (let b = 0, nb = 2 + Math.floor(r() * 2); b < nb; b++) {
		const rate = 8.5 + 3 * r(), shots = 4 + Math.floor(r() * 7), lvl = 0.5 + 0.5 * r();
		for (let s = 0; s < shots; s++) { const a = Math.floor((t0 + s / rate + r() * 0.006) * SR), v = lvl * (0.8 + 0.2 * r()); for (let i = 0; i < 2600 && a + i < n; i++) { const t = i / SR; o[a + i] += ((r() * 2 - 1) * Math.exp(-t * 70) + Math.sin(TAU * 95 * t) * Math.exp(-t * 45) * 0.8) * v; } }
		t0 += shots / rate + 0.5 + r();
	}
	biquad(o, 'bp', 520, 0.6); biquad(o, 'lp', 1300, 0.7);
	const e = Float32Array.from(o), k = Math.floor(0.33 * SR); for (let i = n - 1; i >= k; i--) o[i] += e[i - k] * 0.35;
	return fadeEnds(normMono(withReverb(o, 2.5, { rt: 2.8, damp: 1800, lowcut: 60 }, 0.8), 0.7), 0.01, 0.6);
}
function servo(seed) {
	const r = rng(seed), dur = 1.2 + 1.3 * r(), n = Math.floor((dur + 0.5) * SR), o = new Float32Array(n), fa = 70 + 50 * r(), fb = 170 + 120 * r(); let ph = 0, gp = 0;
	for (let i = 0; i < n; i++) {
		const t = i / SR, u = t / dur, sp = u < 0.25 ? u / 0.25 : u < 0.75 ? 1 : u < 1 ? (1 - u) / 0.25 : 0, f = fa + (fb - fa) * sp * sp;
		ph += f / SR; if (ph >= 1) ph -= 1; gp += TAU * f * 9.02 / SR;
		const env = Math.min(1, t * 30) * (u < 1 ? 1 : Math.exp(-(t - dur) * 40));
		o[i] = ((2 * ph - 1) * 0.5 + Math.sin(gp) * 0.3 * sp + (r() * 2 - 1) * 0.08 * sp) * env * (0.35 + 0.65 * sp);
	}
	biquad(o, 'bp', 900, 0.5); biquad(o, 'peak', 2100, 2, 6);
	const a = Math.floor(dur * SR); for (let i = 0; i < 6000 && a + i < n; i++) { const t = i / SR; o[a + i] += Math.sin(TAU * 78 * t) * Math.exp(-t * 28) * 0.9 + (r() * 2 - 1) * Math.exp(-t * 300) * 0.5; }
	return fadeEnds(normMono(withReverb(o, 1.6, { rt: 1.7, damp: 3800, size: 0.8 }, 0.45), 0.7), 0.005, 0.3);
}
function hydraulic(seed) {
	const r = rng(seed), n = Math.floor(1.4 * SR), o = noise(n, r); biquad(o, 'hp', 2400, 0.7); biquad(o, 'peak', 4800, 1.5, 6);
	for (let i = 0; i < n; i++) { const t = i / SR; o[i] *= Math.min(1, t * 200) * Math.exp(-t * 4.5) * 0.6; }
	for (let i = 0; i < 5000; i++) { const t = i / SR; o[i] += Math.sin(TAU * 64 * t) * Math.exp(-t * 30) * 0.9; }
	return fadeEnds(normMono(withReverb(o, 1.5, { rt: 1.6, damp: 4500, size: 0.8 }, 0.4), 0.65), 0.002, 0.3);
}
function wrench(seed) {
	const r = rng(seed), n = Math.floor(2.4 * SR), o = new Float32Array(n); let t0 = 0.05;
	for (let b = 0; b < 2; b++) { const len = 0.45 + 0.4 * r(), rate = 22 + 6 * r(); for (let k = 0; k < len * rate; k++) { const a = Math.floor((t0 + k / rate) * SR); for (let i = 0; i < 900 && a + i < n; i++) { const t = i / SR; o[a + i] += ((r() * 2 - 1) * Math.exp(-t * 240) + Math.sin(TAU * 1450 * t) * Math.exp(-t * 120) * 0.4) * (0.7 + 0.3 * r()); } } t0 += len + 0.25 + 0.3 * r(); }
	biquad(o, 'bp', 1900, 0.6);
	return fadeEnds(normMono(withReverb(o, 1.5, { rt: 1.8, damp: 3500, size: 0.8 }, 0.5), 0.6), 0.002, 0.3);
}
function clank(seed, mode) {
	const r = rng(seed), n = Math.floor(2.2 * SR), o = new Float32Array(n);
	const strike = (at, v, base, damp) => { const a = Math.floor(at * SR); for (const [m, g, d] of [[1, 1, 7], [2.32, 0.7, 9], [3.87, 0.5, 12], [5.21, 0.4, 16], [6.9, 0.25, 22]]) { const f = base * m * (1 + (r() - 0.5) * 0.02), p = r() * TAU; for (let i = 0; a + i < n && i < SR; i++) { const t = i / SR; o[a + i] += Math.sin(p + TAU * f * t) * g * v * Math.exp(-t * d * damp); } } for (let i = 0; i < 400 && a + i < n; i++) o[a + i] += (r() * 2 - 1) * Math.exp(-i / 50) * v; };
	if (mode === 0) strike(0.02, 1, 240 + 160 * r(), 1);
	else if (mode === 1) { let t = 0.02, v = 1, gap = 0.3; const base = 620 + 300 * r(); for (let k = 0; k < 6; k++) { strike(t, v, base * (0.97 + 0.06 * r()), 2.5); t += gap; gap *= 0.62; v *= 0.62; } }
	else { strike(0.02, 1, 96 + 30 * r(), 0.6); strike(0.05, 0.4, 410, 1.5); for (let i = 0; i < 9000; i++) { const t = i / SR; o[i] += Math.sin(TAU * 52 * t) * Math.exp(-t * 14) * 1.5; } }
	return fadeEnds(normMono(withReverb(o, 2.2, { rt: mode === 2 ? 2.6 : 1.9, damp: 3600, size: 0.9 }, 0.55), 0.7), 0.001, 0.4);
}
/** Radio traffic with no words in it: a pulse train through moving formants, band-limited, clipped, with squelch. */
function radio(seed) {
	const r = rng(seed), dur = 1.4 + 1.6 * r(), n = Math.floor((dur + 0.35) * SR), src = new Float32Array(n), V = [[700, 1150, 2500], [400, 1900, 2550], [320, 850, 2300], [520, 1500, 2450], [300, 2200, 2900], [600, 1000, 2400]];
	let ph = 0, f0 = 105 + 35 * r(), t0 = 0.08; const env = new Float32Array(n), sel = new Uint8Array(n), cons = new Float32Array(n);
	while (t0 < dur) { const len = 0.09 + 0.14 * r(), v = Math.floor(r() * V.length), a = Math.floor(t0 * SR), l = Math.floor(len * SR); for (let i = 0; i < l && a + i < n; i++) { env[a + i] = Math.sin(Math.PI * i / l) ** 0.6; sel[a + i] = v; } if (r() < 0.5) for (let i = 0; i < 700 && a - 700 + i >= 0; i++) cons[a - 700 + i] = (r() * 2 - 1) * 0.5 * Math.sin(Math.PI * i / 700); t0 += len + (r() < 0.22 ? 0.12 + 0.2 * r() : 0.015); }
	for (let i = 0; i < n; i++) { const t = i / SR; f0 += (r() - 0.5) * 0.02; const f = f0 * (1 + 0.08 * Math.sin(TAU * 0.9 * t) - 0.1 * t / dur); ph += f / SR; if (ph >= 1) ph -= 1; src[i] = (ph < 0.12 ? 1 : -0.14) * env[i]; }
	const o = new Float32Array(n);
	for (let k = 0; k < 3; k++) { let lp = 0, bp = 0, fc = V[0][k]; for (let i = 0; i < n; i++) { fc += (V[sel[i]][k] - fc) * 0.002; const c = 2 * Math.sin(Math.PI * fc / SR); lp += c * bp; const hp = src[i] - lp - 0.12 * bp; bp += c * hp; o[i] += bp * [1, 0.7, 0.4][k]; } }
	for (let i = 0; i < n; i++) o[i] += cons[i] * 3;
	biquad(o, 'hp', 420, 0.8); biquad(o, 'lp', 2900, 0.8); normMono(o, 1);
	const hiss = noise(n, r); biquad(hiss, 'bp', 1800, 0.5); const a = Math.floor(0.05 * SR), z = Math.floor((dur + 0.06) * SR);
	for (let i = 0; i < n; i++) { const open = i > a && i < z ? 1 : 0, sq = (i <= a ? Math.exp(-(a - i) / 500) : 0) + (i >= z && i < z + 0.11 * SR ? 1 : 0); o[i] = Math.tanh(o[i] * 3.5) * 0.6 * open + hiss[i] * (0.05 * open + 0.5 * sq); }
	if (seed % 2) { const b = Math.floor((dur + 0.19) * SR); for (let i = 0; i < 0.11 * SR && b + i < n; i++) o[b + i] += Math.sin(TAU * 1760 * i / SR) * 0.25 * Math.sin(Math.PI * i / (0.11 * SR)); }
	biquad(o, 'hp', 380, 0.8); biquad(o, 'lp', 3100, 0.8);
	return fadeEnds(normMono(withReverb(o, 0.8, { rt: 1.1, damp: 3000, size: 0.6 }, 0.18), 0.6), 0.002, 0.2);
}
function flyby(seed) {
	const r = rng(seed), n = 9 * SR, w = noise(n, r, 'pink'), o = new Float32Array(n), mid = 3.6 + r(); let lp = 0, bp = 0, ph = 0;
	for (let i = 0; i < n; i++) { const t = i / SR, x = (t - mid) / 1.7, a = Math.exp(-x * x), dop = 1 - 0.28 * Math.tanh(x * 1.4), fc = 650 * dop, k = 2 * Math.sin(Math.PI * fc / SR); lp += k * bp; const hp = w[i] - lp - 0.5 * bp; bp += k * hp; ph += TAU * 1500 * dop / SR; o[i] = (bp * 1.2 + lp * 0.8 + Math.sin(ph) * 0.02) * a; }
	biquad(o, 'lp', 1800, 0.7);
	return fadeEnds(normMono(withReverb(o, 2, { rt: 3, damp: 2000 }, 0.5), 0.7), 0.5, 1);
}
function siren(seed) {
	const r = rng(seed), n = 10 * SR, b = st(n); let ph = 0; const m = new Float32Array(n);
	for (let i = 0; i < n; i++) { const t = i / SR, f = 360 + 150 * (0.5 - 0.5 * Math.cos(TAU * t / 5.2)); ph += f / SR; if (ph >= 1) ph -= 1; m[i] = (2 * ph - 1) * Math.min(1, t / 2) * Math.min(1, (10 - t) / 3); }
	biquad(m, 'lp', 900, 0.8); biquad(m, 'bp', 520, 0.8);
	return fadeEnds(normMono(withReverb(m, 3, { rt: 5, damp: 1500 }, 2.5), 0.6), 1, 2);
}

// ------------------------------------------------------------------ interface
const UI = {
	ui_hover(r) { const n = 2200, o = new Float32Array(n); for (let i = 0; i < n; i++) { const t = i / SR; o[i] = Math.sin(TAU * 1250 * t) * Math.exp(-t * 520) * 0.5 + Math.sin(TAU * 210 * t) * Math.exp(-t * 160) * 0.7 + (r() * 2 - 1) * Math.exp(-t * 1500) * 0.3; } return normMono(fadeEnds(o, 0.0002, 0.005), 0.5); },
	ui_step(r) { const n = 3600, o = new Float32Array(n); for (const [a, v] of [[0, 1], [1300, 0.6]]) for (let i = 0; a + i < n; i++) { const t = i / SR; o[a + i] += (Math.sin(TAU * 760 * t) * Math.exp(-t * 330) + Math.sin(TAU * 150 * t) * Math.exp(-t * 120) * 0.9 + (r() * 2 - 1) * Math.exp(-t * 900) * 0.5) * v; } return normMono(fadeEnds(o, 0.0002, 0.005), 0.62); },
	ui_click(r) { const n = Math.floor(0.3 * SR), o = new Float32Array(n); for (const [a, v] of [[0, 0.7], [1500, 1]]) for (let i = 0; a + i < n; i++) { const t = i / SR; o[a + i] += (Math.sin(TAU * 96 * t * (1 + 0.6 * Math.exp(-t * 60))) * Math.exp(-t * 34) * 1.3 + Math.sin(TAU * 2350 * t) * Math.exp(-t * 60) * 0.12 + Math.sin(TAU * 640 * t) * Math.exp(-t * 110) * 0.5 + (r() * 2 - 1) * Math.exp(-t * 700) * 0.6) * v; } return normMono(withReverb(fadeEnds(o, 0.0002, 0.02), 0.5, { rt: 0.8, damp: 3500, size: 0.5 }, 0.2), 0.75); },
	ui_page(r) { const n = Math.floor(0.42 * SR), w = noise(n, r), o = new Float32Array(n); let lp = 0, bp = 0; for (let i = 0; i < n; i++) { const t = i / SR, u = Math.min(1, t / 0.24), k = 2 * Math.sin(Math.PI * (500 + 2600 * u * u) / SR); lp += k * bp; const hp = w[i] - lp - 0.35 * bp; bp += k * hp; o[i] = bp * Math.sin(Math.PI * u) * 0.35; } const a = Math.floor(0.23 * SR); for (let i = 0; a + i < n; i++) { const t = i / SR; o[a + i] += Math.sin(TAU * 84 * t * (1 + 0.5 * Math.exp(-t * 50))) * Math.exp(-t * 24) * 1.2 + Math.sin(TAU * 510 * t) * Math.exp(-t * 80) * 0.35 + (r() * 2 - 1) * Math.exp(-t * 500) * 0.5; } return normMono(withReverb(fadeEnds(o, 0.003, 0.02), 0.7, { rt: 1, damp: 3200, size: 0.6 }, 0.25), 0.75); },
	ui_back(r) { const n = Math.floor(0.3 * SR), o = new Float32Array(n); for (let i = 0; i < n; i++) { const t = i / SR; o[i] = Math.sin(TAU * (120 - 50 * Math.min(1, t / 0.12)) * t) * Math.exp(-t * 22) * 1.2 + Math.sin(TAU * 420 * t) * Math.exp(-t * 90) * 0.4 + (r() * 2 - 1) * Math.exp(-t * 600) * 0.4; } return normMono(withReverb(fadeEnds(o, 0.0003, 0.02), 0.5, { rt: 0.8, damp: 3000, size: 0.5 }, 0.2), 0.7); },
	/** Starting a match: a sub drop, a struck plate and a low brass stab in one hall. */
	ui_deploy(r) { const n = Math.floor(2.6 * SR), b = st(n + 2 * SR); mixMono(b, subBoom(1, 2.4), 0, 0.9); mixMono(b, taiko(1, r, 58), 0, 0.8); mixMono(b, anvil(0.9, r, 330), 0, 0.35); for (const m of [38, 45, 50]) ens(b, 0, hz(m), 0.9, 0.5, { voices: 4, det: 10, att: 0.03, rel: 0.25, fcBase: 250, fcEnv: 2800, vib: 0.001, spread: 0.3, scoop: 0.02, decay: 1.2 }, r); const m = monoOf(add(b, reverb(b, { rt: 2.2, damp: 3600 }), 0.5)); return fadeEnds(normMono(m, 0.85), 0.0003, 0.5); },
};

// ------------------------------------------------------------------ report
function png(file, w, h, rgb) {
	const crcT = new Uint32Array(256).map((_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
	const crc = (buf) => { let c = 0xFFFFFFFF; for (const x of buf) c = crcT[(c ^ x) & 255] ^ (c >>> 8); return (c ^ 0xFFFFFFFF) >>> 0; };
	const chunk = (t, d) => { const b = Buffer.alloc(12 + d.length); b.writeUInt32BE(d.length, 0); b.write(t, 4); d.copy(b, 8); b.writeUInt32BE(crc(b.subarray(4, 8 + d.length)), 8 + d.length); return b; };
	const raw = Buffer.alloc(h * (w * 3 + 1)); for (let y = 0; y < h; y++) rgb.copy(raw, y * (w * 3 + 1) + 1, y * w * 3, (y + 1) * w * 3);
	const ih = Buffer.alloc(13); ih.writeUInt32BE(w, 0); ih.writeUInt32BE(h, 4); ih[8] = 8; ih[9] = 2;
	fs.writeFileSync(file, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ih), chunk('IDAT', zlib.deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]));
}
function spectrogram(file, x, W = 1400, H = 420) {
	const F = 4096, re = new Float64Array(F), im = new Float64Array(F), rgb = Buffer.alloc(W * H * 3), hop = Math.floor((x.length - F) / W);
	for (let c = 0; c < W; c++) {
		for (let i = 0; i < F; i++) { re[i] = x[c * hop + i] * (0.5 - 0.5 * Math.cos(TAU * i / F)); im[i] = 0; }
		for (let i = 1, j = 0; i < F; i++) { let b = F >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) { const t = re[i]; re[i] = re[j]; re[j] = t; } }
		for (let len = 2; len <= F; len <<= 1) { const ang = -TAU / len; for (let i = 0; i < F; i += len) for (let k = 0; k < len / 2; k++) { const wr = Math.cos(ang * k), wi = Math.sin(ang * k), a = i + k, b = a + len / 2, tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr; re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti; } }
		for (let y = 0; y < H; y++) { const f = 30 * Math.pow(16000 / 30, 1 - y / (H - 1)), k = Math.min(F / 2 - 1, Math.round(f * F / SR)), db = 20 * Math.log10(Math.hypot(re[k], im[k]) / (F / 4) + 1e-9), v = clamp((db + 80) / 70, 0, 1), o = (y * W + c) * 3; rgb[o] = 255 * clamp(v * 2 - 0.6, 0, 1); rgb[o + 1] = 255 * clamp(v * 1.6 - 0.3, 0, 1) * v; rgb[o + 2] = 255 * clamp(0.25 + v - v * v * 1.1, 0, 1) * Math.min(1, v * 4); }
	}
	png(file, W, H, rgb);
}
const db = (v) => (20 * Math.log10(v + 1e-12)).toFixed(1);

// ------------------------------------------------------------------ main
const t0 = Date.now();
if (want('theme')) {
	const T = renderTheme();
	writeWav(path.join(OUT, 'theme_lead.wav'), [T.lead.L, T.lead.R]);
	writeWav(path.join(OUT, 'theme_bed.wav'), [T.bed.L, T.bed.R]);
	if (REPORT) {
		fs.mkdirSync(REPORT, { recursive: true });
		const mix = add(add(st(T.N), T.lead), T.bed), twice = st(T.N + 20 * SR);
		for (let i = 0; i < twice.n; i++) { twice.L[i] = mix.L[i % T.N]; twice.R[i] = mix.R[i % T.N]; }
		writeWav(path.join(REPORT, 'iron_vigil_preview.wav'), [twice.L, twice.R]);
		spectrogram(path.join(REPORT, 'theme_spectrogram.png'), monoOf(mix));
		const seam = st(2 * SR); for (let i = 0; i < seam.n; i++) { const k = (T.N - SR + i) % T.N; seam.L[i] = mix.L[k]; seam.R[i] = mix.R[k]; }
		spectrogram(path.join(REPORT, 'theme_seam.png'), monoOf(seam), 700, 300);
		const lines = [`peak mix ${db(peak(mix))} dBFS, lead ${db(peak(T.lead))}, bed ${db(peak(T.bed))}`, 'bar  mix dB  lead dB  bed dB'];
		for (let bar = 1; bar <= 28; bar++) { const a = Math.floor(T.at(bar, 1)), z = Math.floor(T.at(bar + 1, 1)); lines.push(`${String(bar).padStart(3)}  ${db(rmsOf(mix, a, z)).padStart(6)}  ${db(rmsOf(T.lead, a, z)).padStart(7)}  ${db(rmsOf(T.bed, a, z)).padStart(6)}`); }
		let jump = 0; for (let i = -8; i < 8; i++) { const a = (T.N + i) % T.N, b = (T.N + i + 1) % T.N; jump = Math.max(jump, Math.abs(mix.L[b] - mix.L[a])); }
		let typical = 0; for (let i = 1000; i < 3000; i++) typical = Math.max(typical, Math.abs(mix.L[i + 1] - mix.L[i]));
		let dc = 0; for (let i = 0; i < T.N; i++) dc += mix.L[i]; lines.push(`largest step across the loop point ${jump.toFixed(5)} (largest nearby step ${typical.toFixed(5)}), DC ${(dc / T.N).toFixed(5)}`);
		fs.writeFileSync(path.join(REPORT, 'theme_stats.txt'), lines.join('\n')); console.log(lines.join('\n'));
	}
}
if (want('amb')) {
	const bed = renderAmbBed(); writeWav(path.join(OUT, 'amb_bed.wav'), [bed.L, bed.R]);
	const ev = { amb_artillery_v1: () => artillery(11, 1), amb_artillery_v2: () => artillery(12, 2), amb_artillery_v3: () => artillery(13, 3), amb_artillery_v4: () => artillery(14, 5), amb_gunfire_v1: () => gunfire(21), amb_gunfire_v2: () => gunfire(22), amb_gunfire_v3: () => gunfire(23),
		amb_machine_v1: () => servo(31), amb_machine_v2: () => servo(32), amb_machine_v3: () => hydraulic(33), amb_machine_v4: () => wrench(34), amb_machine_v5: () => servo(35), amb_metal_v1: () => clank(41, 0), amb_metal_v2: () => clank(42, 1), amb_metal_v3: () => clank(43, 2), amb_metal_v4: () => clank(44, 0),
		amb_radio_v1: () => radio(51), amb_radio_v2: () => radio(52), amb_radio_v3: () => radio(53), amb_radio_v4: () => radio(54), amb_flyby_v1: () => flyby(61), amb_flyby_v2: () => flyby(62), amb_siren_v1: () => siren(71) };
	for (const [name, fn] of Object.entries(ev)) { const x = fn(); writeWav(path.join(OUT, name + '.wav'), [x]); if (REPORT) { fs.mkdirSync(REPORT, { recursive: true }); let s = 0; for (const v of x) s += v * v; console.log(`   rms ${db(Math.sqrt(s / x.length))} dB`); } }
	if (REPORT) spectrogram(path.join(REPORT, 'amb_bed.png'), monoOf(bed), 900, 300);
}
if (want('ui')) for (const [name, fn] of Object.entries(UI)) writeWav(path.join(OUT, name + '.wav'), [fn(rng(name.length * 7919 + name.charCodeAt(3)))]);
console.log(`done in ${((Date.now() - t0) / 1000).toFixed(1)} s`);
