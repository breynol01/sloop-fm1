// QA h31: the drum track reaches SEQ > VARY, and MUTATE grooves: adds hits only on lanes that already have
// one, never removes a written hit, adds ratchets; the stored beat is untouched.
export const name = 'drum-vary-mutate';
export const about = 'Drums: SEQ x4 reaches VARY; MUTATE 100 % adds hits/ratchets on used lanes only, keeps written hits';

// kick 36, snare 38, closed hat 42, open hat 46 (channel 10)
const BEAT = [[36, 42], [42], [38, 42], [42], [36, 42], [42], [38, 42], [42, 46]];

export function build(s) {
  s.turn('ALGORITHM', 3).mark('drum-track');                    // track 4: DRUMS
  const t0 = s.t;
  s.press('PLAY').press('REC').toGrid(t0, 4);
  for (let pass = 0; pass < 2; pass++) for (const hits of [...BEAT, ...BEAT]) s.midiHits(hits, { ch: 10 });
  s.press('REC').wait(300);
  s.press('SEQ').mark('grid').press('SEQ').mark('kit').press('SEQ').mark('sound').press('SEQ').mark('vary');
  s.turn('K3', 60).mark('mutate-100');
  s.wait(6000).mark('mutating-6s');
  s.wait(9000).mark('mutating-15s');
}

const lanesOf = (st) => st[0] | (st[1] << 8);
const ratOf = (st, l) => (st[6 + (l >> 2)] >> ((l & 3) * 2)) & 3;

export async function checks(r) {
  const L = r.layout(['offsetof(track_t, step)', 'sizeof(track_t)', 'NSTEP', 'TRK_DRUM']);
  const ram = r.ram();
  const nstep = L.NSTEP;
  const stored = ram.bytes('trk', L['sizeof(track_t)'] * L.TRK_DRUM + L['offsetof(track_t, step)'], 10 * nstep);
  const base = ram.bytes('mut_dbase'), now = ram.bytes('mut_drum');
  const st = (buf, i) => buf.subarray(i * 10, i * 10 + 10);
  let used = 0, written = 0;
  for (let i = 0; i < nstep; i++) { used |= lanesOf(st(stored, i)); written += popcount(lanesOf(st(stored, i))); }
  r.check('the beat was recorded: 26 hits on KICK, SNARE, HAT, OPEN', used === 0x35 && written === 26, `lanes 0x${used.toString(16)}, ${written} hits`);
  r.check('MUTATE is live on the drum track', ram.u8('mut_dlive') === 1, `mut_dlive ${ram.u8('mut_dlive')}`);
  let baseSame = true;
  for (let i = 0; i < nstep; i++) if (lanesOf(st(stored, i)) && !st(stored, i).equals(st(base, i))) baseSame = false;
  r.check('MUTATE started from the stored beat (mut_dbase = trk[DRUM])', baseSame);
  let added = 0, offLane = 0, lost = 0, rats = 0, levels = 0;
  for (let i = 0; i < nstep; i++) {
    const b = lanesOf(st(stored, i)), m = lanesOf(st(now, i));
    added += popcount(m & ~b); offLane += popcount(m & ~used); lost += popcount(b & ~m);
    for (let l = 0; l < 16; l++) if (m >> l & 1 && ratOf(st(now, i), l) !== ratOf(st(stored, i), l)) rats++;
    if (b && st(now, i).subarray(2, 6).compare(st(stored, i).subarray(2, 6)) !== 0) levels++;
  }
  r.check('MUTATE added hits', added >= 3, `${added} added`);
  r.check('added hits only on lanes that had one', offLane === 0, `${offLane} on empty lanes`);
  r.check('no written hit removed by MUTATE', lost === 0, `${lost} lost`);
  r.check('MUTATE changed ratchets or levels', rats + levels > 0, `${rats} ratchets, ${levels} steps with new levels`);
  r.check('the drums sound while mutating', r.audioPeak(r.markT('mutate-100'), r.ms) > 2000, `peak ${r.audioPeak(r.markT('mutate-100'), r.ms)}`);
  // the VARY page: the screen changed from SOUND and keeps changing while MUTATE runs
  r.check('SEQ from SOUND opens a new page (VARY)', r.frame('vary').diff(r.frame('sound')) > 2000, `${r.frame('vary').diff(r.frame('sound'))} px`);
  r.golden('vary-label', r.frame('vary'), { x: 150, y: 222, w: 90, h: 18 });
  r.check('the drum VARY view moves as MUTATE works', r.frame('mutating-15s').diff(r.frame('mutating-6s')) > 200, `${r.frame('mutating-15s').diff(r.frame('mutating-6s'))} px`);
}

function popcount(v) { let n = 0; while (v) { n += v & 1; v >>>= 1; } return n; }
