// QA h27 + h30: the VARY page's roll scrolls under a fixed playhead as NOTES does, and its velocity lane
// draws each bar as the note above it (start, length, colour, SOFT hollow, ACC cap), only the height differs.
export const name = 'vary-roll-views';
export const about = 'VARY: the roll scrolls under a fixed playhead; the velocity lane matches the note bars (golden + review)';

const LINE = [60, 62, 64, 67, 69, 67, 64, 62, 60, 64, 67, 72, 71, 67, 64, 62];
const VELS = [100, 40, 127, 70];

export function build(s) {
  const t0 = s.t;
  s.press('PLAY').press('REC').toGrid(t0, 4);
  for (let pass = 0; pass < 2; pass++) LINE.forEach((n, i) => s.midiNote(n, { vel: VELS[i % 4] }));
  s.press('REC').wait(300).press('PLAY').wait(400);           // stopped: a still frame to bless
  s.press('SEQ').press('SEQ').press('SEQ').wait(300).mark('vary-plain');
  s.turn('K1', 40).wait(300).mark('vary-spice');
  s.press('PLAY');
  for (let i = 0; i < 6; i++) s.wait(250).mark(`play-${i}`);
}

const ROLL = { x: 0, y: 100, w: 240, h: 96 };

export async function checks(r) {
  r.golden('vary-plain', r.frame('vary-plain'));
  r.golden('vary-spice', r.frame('vary-spice'));
  const heads = [], moves = [];
  for (let i = 0; i < 6; i++) {
    const f = r.frame(`play-${i}`);
    heads.push(f.brightestColumn(ROLL).x);
    if (i) moves.push(f.diff(r.frame(`play-${i - 1}`), ROLL));
  }
  const spread = Math.max(...heads) - Math.min(...heads);
  r.check('the playhead stays put while playing', spread <= 1, `playhead x: ${heads.join(' ')}`);
  r.check('the roll scrolls under it', moves.every((d) => d > 150), `px changed between frames: ${moves.join(' ')}`);
  r.check('it sounds', r.audioPeak(r.markT('play-0'), r.ms) > 1000, `peak ${r.audioPeak(r.markT('play-0'), r.ms)}`);
}
