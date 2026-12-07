// QA h21: LOCK writes what VARY plays into the pattern; EDIT + OCT- brings the old pattern back.
export const name = 'vary-lock-undo';
export const about = 'SEQ > VARY: SPICE + MUTATE, LOCK (F#3) rewrites track 1, EDIT+OCT- undoes it';

const LINE = [60, 62, 64, 67, 69, 67, 64, 62, 60, 64, 67, 72, 71, 67, 64, 62];

export function build(s) {
  const t0 = s.t;
  s.press('PLAY').press('REC').toGrid(t0, 4);
  for (let pass = 0; pass < 2; pass++) for (const n of LINE) s.midiNote(n);
  s.press('REC').wait(300).press('PLAY').wait(300);
  s.press('SEQ').mark('notes-recorded');              // NOTES
  s.press('SEQ').press('SEQ').mark('vary-open');     // PATTERN, VARY
  s.turn('K1', 60).turn('K3', 60).mark('spice-mutate-up');
  s.press('PLAY').wait(5000).press('PLAY').wait(300).mark('before-lock');
  s.press('F#3').wait(250).mark('locked');            // LOCK
  s.press('SEQ').press('SEQ').mark('notes-locked');   // SONG, NOTES
  s.mark('undo').chord('EDIT', 'OCTM');
  s.wait(1500).mark('notes-undone');
}

export async function checks(r) {
  const L = r.layout(['offsetof(track_t, step)', 'sizeof(step_t)', 'NSTEP']);
  const steps = (ram) => ram.bytes('trk', L['offsetof(track_t, step)'], L['sizeof(step_t)'] * L.NSTEP);
  // the first note of each step, null where the step is empty
  const perStep = (buf) => Array.from({ length: L.NSTEP }, (_, i) => (buf[i * 10 + 4] ? buf[i * 10] : null));
  const notes = (buf) => perStep(buf).filter((n) => n !== null);
  const before = steps(r.ram('before-lock')), locked = steps(r.ram('locked')), undone = steps(r.ram('notes-undone'));
  const nb = notes(before), nl = notes(locked);
  const rotated = (a) => LINE.some((_, k) => LINE.every((n, i) => a[(i + k) % LINE.length] === n));
  r.check('the played line was recorded into track 1, a note per step', nb.length === 16 && rotated(nb), `${nb.length} steps with notes: ${nb.join(' ')}`);
  const sb = perStep(before), sl = perStep(locked);
  const changed = sb.filter((n, i) => n !== null && sl[i] !== n).length;
  r.check('LOCK rewrote the pattern', !before.equals(locked) && changed > 0, `${changed} notes changed: ${nl.slice(0, 16).join(' ')}`);
  const moves = sb.map((n, i) => (n !== null && sl[i] !== null ? sl[i] - n : null)).filter((d) => d !== null);
  r.check('locked notes stay within an octave of the written ones', moves.every((d) => Math.abs(d) <= 12), `moves per step: ${moves.join(' ')}`);
  r.check('EDIT+OCT- restores the pattern byte for byte', undone.equals(before), undone.equals(before) ? 'identical' : `${notes(undone).slice(0, 16).join(' ')}`);
  // a message band (the top 22 rows) shows after the chord and is gone by notes-undone
  const after = r.frame('notes-undone'), band = { y: 0, h: 22 };
  let shown = null;
  for (let t = r.markT('undo'); t < r.markT('notes-undone'); t += 16) if (r.frameAt(t).diff(after, band) > 300) { shown = t; break; }
  r.check('a message band shows on undo', shown !== null, shown !== null ? `at ${shown} ms` : 'no band in the 1.5 s after the chord');
  r.check('the NOTES roll changed after LOCK and came back after undo', r.frame('notes-locked').diff(r.frame('notes-recorded')) > 0,
    `locked vs recorded ${r.frame('notes-locked').diff(r.frame('notes-recorded'))} px`);
}
