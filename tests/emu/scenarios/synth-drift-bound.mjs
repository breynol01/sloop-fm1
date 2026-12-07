// QA h32: on a synth track, MUTATE's notes never drift more than an octave from the written notes,
// however long it runs (SPICE's octave is bounded the same way: host test vary_test).
export const name = 'synth-drift-bound';
export const about = 'Track 1: SPICE + MUTATE 100 % for 40 s; every mutated note stays within 12 semitones of its written note';

const LINE = [60, 62, 64, 67, 69, 67, 64, 62, 60, 64, 67, 72, 71, 67, 64, 62];

export function build(s) {
  const t0 = s.t;
  s.press('PLAY').press('REC').toGrid(t0, 4);
  for (let pass = 0; pass < 2; pass++) for (const n of LINE) s.midiNote(n);
  s.press('REC').wait(300);
  s.press('SEQ').press('SEQ').press('SEQ').mark('vary');       // NOTES, PATTERN, VARY
  s.turn('K1', 60).turn('K3', 60).mark('spice-mutate-100');
  for (const sec of [10, 20, 30, 40]) s.wait(10000).mark(`t${sec}s`);
}

export async function checks(r) {
  const L = r.layout(['NSTEP']);
  const per = 4 * L.NSTEP;                                     // mut_note[NPART][NSTEP][4]
  let worst = 0, moved = 0, total = 0;
  const seen = [];
  for (const m of ['t10s', 't20s', 't30s', 't40s']) {
    const ram = r.ram(m);
    if (m === 't10s') r.check('MUTATE is live on track 1', ram.u8('mut_live') === 1, `mut_live[0] ${ram.u8('mut_live')}`);
    const note = ram.bytes('mut_note', 0, per), base = ram.bytes('mut_base', 0, per);
    let w = 0, mv = 0;
    for (let i = 0; i < per; i++) if (base[i]) { total++; const d = note[i] - base[i]; if (d) mv++; w = Math.max(w, Math.abs(d)); }
    worst = Math.max(worst, w); moved += mv; seen.push(`${m}: ${mv} moved, max ${w}`);
  }
  r.check('MUTATE moved notes', moved > 0, seen.join('; '));
  r.check('no mutated note is more than an octave from its written note', worst <= 12, `max ${worst} semitones`);
  r.check('it keeps playing', r.audioPeak(r.markT('t30s'), r.ms) > 1000, `peak ${r.audioPeak(r.markT('t30s'), r.ms)}`);
}
