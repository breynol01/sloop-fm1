// fm1 emulator QA: scenarios run headless and deterministic (emulated time) in fm1-live, with evidence.
//
// A scenario (tests/emu/scenarios/*.mjs) exports:
//   name, about          what it shows, in a line
//   flash                optional: a fixture flash image (relative to tests/emu/, or absolute) the run starts from
//   fwsc                 optional: the firmware to play (default build/felucca.fwsc; a replay: its session's)
//   build(s)             the inputs, through the script builder `s` (Script below; times are emulated ms)
//   checks(r)            async: checks on the result `r` (frames, RAM, audio): r.check(name, ok, detail)
//
// Each run writes OUT/<scenario>/: video.mp4 (LCD + audio), marks/*.png (the LCD at each mark), sheet.png
// (the marks side by side), steps.log (time, action), keys.txt (the FM1_BENCH_KEYS script), result.json.
// RAM at a mark comes from a second run cut at that mark: runs are deterministic (same inputs, same bytes).
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';

export const ROOT = path.resolve(path.dirname(new URL(import.meta.url).pathname), '../..');
export const LIVE = process.env.FM1_LIVE || path.join(process.env.HOME, 'Documents/Codex/fm1-lab/work/fm1-emu/target/release/fm1-live');
export const FWSC = process.env.FM1_FWSC || path.join(ROOT, 'build/felucca.fwsc');
export const ELF = process.env.FM1_ELF || path.join(ROOT, 'build/felucca.elf');
const RAM_BASE = 0x01c00000;
export const FRAME_MS = 16;
/** a sixteenth at the default 90 BPM: input recorded on the grid lands one note per step */
export const STEP_MS = 60000 / 90 / 4;

export const BUTTON = { OCTM: 0, OCTP: 1, FX: 2, SCL: 3, ENV: 4, LFO: 5, EDIT: 6, GLO: 7, HOME: 8, SAVE: 9, ARP: 10, SEQ: 11, PLAY: 12, REC: 13 };
export const ENCODER = { SELECT: 0, ALGORITHM: 1, K1: 2, K2: 3, K3: 4, K4: 5, PRESETS: 6 };
const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
/** a panel key by note name (F3 .. G5) or MIDI number -> its id */
function keyId(k) {
  let midi = k;
  if (typeof k !== 'number') {
    const m = /^([A-G]#?)(\d)$/.exec(k); if (!m) throw new Error(`no button or key ${k}`);
    midi = NOTE_NAMES.indexOf(m[1]) + 12 * (Number(m[2]) + 1);
  }
  if (midi < 53 || midi > 79) throw new Error(`key ${k} is not on the panel (F3..G5)`);
  return 14 + midi - 53;
}
const hex = (bytes) => bytes.map((b) => b.toString(16).padStart(2, '0')).join('');

/** The input script: a cursor in emulated ms, the actions at their times, the marks. */
export class Script {
  constructor(start = 3000) { this.t = start; this.keys = []; this.log = []; this.marks = []; }
  at(entry) { this.keys.push(`${Math.round(this.t)}:${entry}`); }
  note(what) { this.log.push({ t: Math.round(this.t), what }); }
  wait(ms) { this.t += ms; return this; }
  /** move the cursor to the next grid point counted from `from` (PLAY's time): every `steps` sixteenths */
  toGrid(from, steps = 1) { const g = STEP_MS * steps; this.t = from + Math.ceil((this.t - from) / g) * g; return this; }
  /** press and release a button, or a panel key by name ('F3', 'C4') */
  press(name, ms = 100, gap = 150) {
    const id = name in BUTTON ? BUTTON[name] : keyId(name);
    this.note(`press ${name}${ms !== 100 ? ` ${ms}ms` : ''}`);
    this.at(`${id}`); this.t += ms; this.at(`${id}^`); this.t += gap; return this;
  }
  /** hold `mod` and press `name` with it (EDIT + OCTM = undo) */
  chord(mod, name, hold = 600) {
    const a = BUTTON[mod], b = name in BUTTON ? BUTTON[name] : keyId(name);
    this.note(`chord ${mod}+${name}`);
    this.at(`${a}`); this.t += hold / 2; this.at(`${b}`); this.t += 100; this.at(`${b}^`);
    this.t += hold / 2; this.at(`${a}^`); this.t += 150; return this;
  }
  /** turn an encoder `clicks` clicks, one every `every` ms (a hand turning it) */
  turn(name, clicks, every = 12) {
    const e = ENCODER[name]; if (e === undefined) throw new Error(`no encoder ${name}`);
    this.note(`turn ${name} ${clicks > 0 ? '+' : ''}${clicks}`);
    const one = Math.sign(clicks);
    for (let i = 0; i < Math.abs(clicks); i++) { this.at(`e${e}:${one}`); this.t += every; }
    this.t += 150; return this;
  }
  /** MIDI bytes into the DIN jack */
  midi(bytes, what) { this.note(what || `midi ${hex(bytes)}`); this.at(`m${hex(bytes)}`); return this; }
  /** a MIDI note: on, `len` ms, off, then `gap` ms (channel 1..16) */
  midiNote(n, { ch = 1, vel = 100, len = 80, gap = STEP_MS - 80 } = {}) { return this.midiHits([n], { ch, vel, len, gap }); }
  /** MIDI notes struck together */
  midiHits(ns, { ch = 1, vel = 100, len = 80, gap = STEP_MS - 80 } = {}) {
    this.note(`notes ${ns.join('+')} ch${ch} vel${vel}`);
    for (const n of ns) this.at(`m${hex([0x90 | (ch - 1), n, vel])}`); this.t += len;
    for (const n of ns) this.at(`m${hex([0x80 | (ch - 1), n, 0])}`); this.t += gap; return this;
  }
  /** a raw FM1_BENCH_KEYS entry at time `t` (replays of a played session) */
  raw(t, entry, what) { this.t = Math.max(this.t, t); this.keys.push(`${Math.round(t)}:${entry}`); if (what) this.log.push({ t: Math.round(t), what }); return this; }
  /** a named point: its LCD is kept, and RAM can be read there (r.ram(name)) */
  mark(name) { this.note(`mark ${name}`); this.marks.push({ name, t: Math.round(this.t) }); this.t += FRAME_MS * 2; return this; }
}

// ---- symbols and struct layout (the ELF and the firmware headers) ----
let symCache = null;
export function symbols() {
  if (symCache) return symCache;
  const out = spawnSync('nm', ['-S', ELF], { encoding: 'utf8' });
  if (out.status !== 0) throw new Error(`nm ${ELF}: ${out.stderr}`);
  symCache = {};
  for (const line of out.stdout.split('\n')) {
    const m = /^([0-9a-f]+) ([0-9a-f]+) \w (\S+)$/.exec(line.trim());
    if (m) symCache[m[3]] = { addr: parseInt(m[1], 16), size: parseInt(m[2], 16) };
  }
  return symCache;
}
const layoutCache = new Map();
/** C expressions (sizeof, offsetof, constants) for the firmware's 32-bit ABI: clang -S of the firmware headers
 *  for arm-none-eabi (same sizes and alignment: selfTest checks sizeof(track_t) against nm's size of trk) */
export function layout(exprs) {
  const key = exprs.join('|');
  if (layoutCache.has(key)) return layoutCache.get(key);
  const dir = fs.mkdtempSync('/tmp/fm1-layout-');
  const src = path.join(dir, 'l.c');
  fs.writeFileSync(src, `#include <stddef.h>\n#include <stdint.h>\n#include "core.h"\nconst long layout[] = { ${exprs.map((e) => `(long)(${e})`).join(', ')} };\n`);
  const r = spawnSync('clang', ['-target', 'arm-none-eabi', '-S', '-O0', '-w', '-o', '-', `-I${ROOT}/build/gen`, `-I${ROOT}/firmware/src`, src], { encoding: 'utf8' });
  fs.rmSync(dir, { recursive: true, force: true });
  if (r.status !== 0) throw new Error(`layout: ${r.stderr.split('\n').slice(0, 5).join(' ')}`);
  const vals = [...r.stdout.matchAll(/\.long\s+(-?\d+)/g)].map((m) => Number(m[1]));
  if (vals.length !== exprs.length) throw new Error(`layout: ${vals.length} values for ${exprs.length} expressions`);
  const res = Object.fromEntries(exprs.map((e, i) => [e, vals[i]]));
  layoutCache.set(key, res);
  return res;
}
/** the layout agrees with the ELF (a different ABI would read the wrong bytes) */
export function selfTest() {
  const L = layout(['sizeof(track_t)', 'NTRK']);
  const trk = symbols().trk;
  if (!trk || trk.size !== L['sizeof(track_t)'] * L.NTRK) throw new Error(`layout mismatch: sizeof(track_t)=${L['sizeof(track_t)']} x ${L.NTRK} vs trk ${trk && trk.size}`);
}

// ---- running the emulator ----
function runLive({ dir, ms, keys, flash, record, ramFile, keysBefore = ms, fwsc = FWSC }) {
  fs.mkdirSync(path.join(dir, 'work'), { recursive: true });
  const keyFile = path.join(dir, `keys-${ms}.txt`);
  fs.writeFileSync(keyFile, keys.filter((k) => Number(k.split(':')[0]) < keysBefore).join(','));
  const args = ['--fwsc', fwsc, '--shot', String(ms), '--lcd-only'];
  if (record) args.push('--record', record);
  if (flash) { const f = path.join(dir, `flash-${ms}.bin`); fs.copyFileSync(flash, f); args.push('--flash', f); }
  const env = { ...process.env, FM1_BENCH_KEYS: `@${keyFile}`, FM1_ADC_QUIET: '1' };
  if (ramFile) env.FM1_DUMPRAM = ramFile;
  const r = spawnSync(LIVE, args, { cwd: dir, env, encoding: 'utf8', maxBuffer: 64 << 20 });
  const log = (r.stdout || '') + (r.stderr || '');
  fs.writeFileSync(path.join(dir, `emu-${ms}.log`), log);
  fs.rmSync(keyFile, { force: true });
  const halt = /^halt: .*/m.exec(log);
  if (r.status !== 0 || halt) throw new Error(`fm1-live ${halt ? halt[0] : `exit ${r.status}`} (see emu-${ms}.log)`);
  return log;
}

/** a PPM (P6) file -> {w, h, px: RGB bytes} */
export function readPpm(file) {
  const b = fs.readFileSync(file);
  let i = 0;
  const ws = (c) => c === 0x20 || c === 0x0a || c === 0x0d || c === 0x09;
  const tok = () => { while (ws(b[i])) i++; let s = ''; while (!ws(b[i])) s += String.fromCharCode(b[i++]); return s; };
  if (tok() !== 'P6') throw new Error(`${file}: not a P6 PPM`);
  const w = Number(tok()), h = Number(tok()); tok(); i++;
  return { w, h, px: b.subarray(i, i + w * h * 3) };
}

/** an LCD frame (240 x 240) and what can be asked of it */
export class Frame {
  constructor(file, t) { Object.assign(this, readPpm(file)); this.file = file; this.t = t; }
  rgb(x, y) { const i = (y * this.w + x) * 3; return [this.px[i], this.px[i + 1], this.px[i + 2]]; }
  /** pixels in a region matching pred(r, g, b) (default: lit) */
  count({ x = 0, y = 0, w = this.w, h = this.h } = {}, pred = (r, g, b) => r + g + b > 120) {
    let n = 0;
    for (let yy = y; yy < y + h; yy++) for (let xx = x; xx < x + w; xx++) { const [r, g, b] = this.rgb(xx, yy); if (pred(r, g, b)) n++; }
    return n;
  }
  /** pixels that differ from frame `o` in a region */
  diff(o, { x = 0, y = 0, w = this.w, h = this.h } = {}) {
    let n = 0;
    for (let yy = y; yy < y + h; yy++) for (let xx = x; xx < x + w; xx++) {
      const i = (yy * this.w + xx) * 3;
      if (this.px[i] !== o.px[i] || this.px[i + 1] !== o.px[i + 1] || this.px[i + 2] !== o.px[i + 2]) n++;
    }
    return n;
  }
  /** FNV-1a of the pixels in a region (the whole LCD by default) */
  hash({ x = 0, y = 0, w = this.w, h = this.h } = {}) {
    let v = 2166136261;
    for (let yy = y; yy < y + h; yy++) for (let i = (yy * this.w + x) * 3, e = i + w * 3; i < e; i++) { v ^= this.px[i]; v = Math.imul(v, 16777619) >>> 0; }
    return v.toString(16).padStart(8, '0');
  }
  /** the column (x) in a region with the most pixels matching pred: a vertical line such as the playhead */
  brightestColumn({ x = 0, y = 0, w = this.w, h = this.h } = {}, pred = (r, g, b) => r > 200 && g > 200 && b > 200) {
    let best = -1, bestN = 0;
    for (let xx = x; xx < x + w; xx++) { let n = 0; for (let yy = y; yy < y + h; yy++) { const [r, g, b] = this.rgb(xx, yy); if (pred(r, g, b)) n++; } if (n > bestN) { bestN = n; best = xx; } }
    return { x: best, n: bestN };
  }
}

/** a RAM dump, read by symbol */
export class Ram {
  constructor(file) { this.b = fs.readFileSync(file); this.file = file; }
  sym(name) { const s = symbols()[name]; if (!s) throw new Error(`no symbol ${name} in ${ELF}`); return s; }
  bytes(name, off = 0, len) { const s = this.sym(name); const o = s.addr - RAM_BASE + off; return this.b.subarray(o, o + (len ?? s.size - off)); }
  u8(name, off = 0) { return this.bytes(name, off, 1)[0]; }
  i16(name, off = 0) { return this.bytes(name, off, 2).readInt16LE(0); }
  u32(name, off = 0) { return this.bytes(name, off, 4).readUInt32LE(0); }
}

const sh = (cmd, args) => { const r = spawnSync(cmd, args, { encoding: 'utf8' }); if (r.status !== 0) throw new Error(`${cmd}: ${(r.stderr || '').slice(-400)}`); return r; };

function contactSheet(dir, marks, pngs) {
  const cols = Math.min(4, pngs.length), rows = Math.ceil(pngs.length / cols), n = rows * cols;
  const lab = marks.map((m, i) => `[${i}]drawtext=text='${m.name.replace(/[':]/g, '')} ${m.t}ms':x=6:y=6:fontsize=18:fontcolor=yellow:box=1:boxcolor=black@0.7[m${i}]`);
  const pad = Array.from({ length: n - pngs.length }, (_, i) => `color=black:s=480x480:d=1[p${i}]`);
  const ins = [...marks.map((_, i) => `[m${i}]`), ...pad.map((_, i) => `[p${i}]`)].join('');
  const lay = Array.from({ length: n }, (_, i) => `${(i % cols) * 480}_${Math.floor(i / cols) * 480}`).join('|');
  const fc = [...lab, ...pad, `${ins}xstack=inputs=${n}:layout=${lay}:fill=black`].join(';');
  const out = path.join(dir, 'sheet.png');
  const r = spawnSync('ffmpeg', ['-loglevel', 'error', '-y', ...pngs.flatMap((p) => ['-i', p]), '-filter_complex', n > 1 ? fc : lab[0].replace(`[m0]`, ''), '-frames:v', '1', out], { encoding: 'utf8' });
  if (r.status !== 0) {   // (an ffmpeg without drawtext: no labels)
    const plain = n > 1 ? [...pad, `${[...pngs.map((_, i) => `[${i}]`), ...pad.map((_, i) => `[p${i}]`)].join('')}xstack=inputs=${n}:layout=${lay}:fill=black`].join(';') : 'null';
    sh('ffmpeg', ['-loglevel', 'error', '-y', ...pngs.flatMap((p) => ['-i', p]), '-filter_complex', plain, '-frames:v', '1', out]);
  }
}

/** Run one scenario module; returns its result (also written to result.json). */
export async function runScenario(mod, outRoot, { video = true } = {}) {
  const dir = path.join(outRoot, mod.name);
  fs.rmSync(dir, { recursive: true, force: true });
  fs.mkdirSync(path.join(dir, 'marks'), { recursive: true });
  const t0 = Date.now();
  const s = new Script();
  mod.build(s);
  const ms = Math.round(s.t + 300);
  const flash = mod.flash ? path.resolve(ROOT, 'tests/emu', mod.flash) : null;
  const fwsc = mod.fwsc || FWSC;   // (a replay plays the firmware its session ran)
  fs.writeFileSync(path.join(dir, 'keys.txt'), s.keys.join('\n') + '\n');
  fs.writeFileSync(path.join(dir, 'steps.log'), s.log.map((l) => `${String(l.t).padStart(7)} ms  ${l.what}`).join('\n') + '\n');
  const checks = [];
  let error = null, markPngs = [];
  const rec = path.join(dir, 'frames');
  try {
    runLive({ dir, ms, keys: s.keys, flash, fwsc, record: rec, ramFile: path.join(dir, 'ram-end.bin') });
    const nframes = fs.readdirSync(rec).filter((f) => f.endsWith('.ppm')).length;
    const frameAt = (t) => { const i = Math.min(nframes - 1, Math.max(0, Math.floor(t / FRAME_MS))); return new Frame(path.join(rec, `${String(i).padStart(6, '0')}.ppm`), i * FRAME_MS); };
    const markT = (name) => { const m = s.marks.find((k) => k.name === name); if (!m) throw new Error(`no mark ${name}`); return m.t; };
    for (const [i, m] of s.marks.entries()) {
      const png = path.join(dir, 'marks', `${String(i).padStart(2, '0')}-${m.name}.png`);
      sh('ffmpeg', ['-loglevel', 'error', '-y', '-i', frameAt(m.t).file, '-vf', 'scale=480:480:flags=neighbor', png]);
      markPngs.push(png);
    }
    if (markPngs.length) contactSheet(dir, s.marks, markPngs);
    if (video) {
      sh('ffmpeg', ['-loglevel', 'error', '-y', '-framerate', '62.5', '-i', path.join(rec, '%06d.ppm'), '-f', 's16le', '-ar', '44118', '-ac', '2', '-i', path.join(rec, 'audio.raw'),
        '-vf', 'scale=480:480:flags=neighbor,fps=60,format=yuv420p', '-c:v', 'libx264', '-crf', '18', '-c:a', 'aac', '-b:a', '160k', '-shortest', path.join(dir, 'video.mp4')]);
    }
    const ramCache = new Map();
    const ramAt = (name) => {
      if (!name) return new Ram(path.join(dir, 'ram-end.bin'));
      if (!ramCache.has(name)) {
        const f = path.join(dir, `ram-${name}.bin`);
        runLive({ dir, ms: markT(name) + 48, keysBefore: markT(name), keys: s.keys, flash, fwsc, ramFile: f });
        ramCache.set(name, new Ram(f));
      }
      return ramCache.get(name);
    };
    const audio = fs.readFileSync(path.join(rec, 'audio.raw'));
    const r = {
      dir, marks: s.marks, ms,
      frame: (m) => frameAt(typeof m === 'number' ? m : markT(m)),
      frameAt, markT,
      ram: ramAt,
      layout,
      /** peak |sample| between two times (ms) */
      audioPeak(from = 0, to = ms) {
        let p = 0; const a = Math.floor(from * 44.118) * 4, b = Math.min(audio.length, Math.floor(to * 44.118) * 4);
        for (let i = a; i + 1 < b; i += 2) p = Math.max(p, Math.abs(audio.readInt16LE(i)));
        return p;
      },
      check(name, ok, detail = '') { checks.push({ name, ok: !!ok, detail: String(detail) }); },
      /** the frame (or a region of it) is pixel-identical to the blessed one (tests/emu/golden/<scenario>.json).
       *  FM1_QA_UPDATE=1 (run.mjs --update) blesses what this run shows: look at the mark first */
      golden(key, frame, rect) {
        const file = path.join(ROOT, 'tests/emu/golden', `${mod.name}.json`);
        const g = fs.existsSync(file) ? JSON.parse(fs.readFileSync(file, 'utf8')) : {};
        const now = frame.hash(rect);
        if (process.env.FM1_QA_UPDATE === '1') {
          g[key] = now; fs.mkdirSync(path.dirname(file), { recursive: true });
          fs.writeFileSync(file, JSON.stringify(Object.fromEntries(Object.entries(g).sort()), null, 2) + '\n');
          checks.push({ name: `golden ${key}`, ok: true, detail: `blessed ${now}` }); return;
        }
        checks.push({ name: `golden ${key}`, ok: g[key] === now, detail: g[key] === undefined ? `not blessed (${now}): review the mark, then run with --update` : g[key] === now ? now : `was ${g[key]}, now ${now}` });
      },
    };
    await mod.checks(r);
  } catch (e) { error = e.stack || String(e); }
  const pass = !error && checks.length > 0 && checks.every((c) => c.ok);
  const result = {
    name: mod.name, about: mod.about, pass, error, checks, ms, seconds: (Date.now() - t0) / 1000,
    evidence: { video: video && fs.existsSync(path.join(dir, 'video.mp4')) ? 'video.mp4' : null, sheet: fs.existsSync(path.join(dir, 'sheet.png')) ? 'sheet.png' : null,
      marks: markPngs.map((p) => path.relative(dir, p)), steps: 'steps.log', keys: 'keys.txt' },
  };
  fs.writeFileSync(path.join(dir, 'result.json'), JSON.stringify(result, null, 2));
  fs.rmSync(rec, { recursive: true, force: true });   // (the video keeps the frames)
  fs.rmSync(path.join(dir, 'work'), { recursive: true, force: true });
  for (const f of fs.readdirSync(dir)) if (/^flash-\d+\.bin$/.test(f)) fs.rmSync(path.join(dir, f));
  return result;
}
