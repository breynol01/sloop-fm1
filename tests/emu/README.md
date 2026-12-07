# Emulator QA scenarios

Firmware behaviour checked in the FM-1 emulator, headless and deterministic: the same inputs always give the
same frames, audio and RAM. Each scenario records its evidence (a video, the LCD at named marks, the steps
it took) and passes or fails on checks of the screen, the firmware's RAM and the audio.

    sh tests/emu/qa.sh                        # build, run them all: build/qa/<time>/report.md
    node tests/emu/run.mjs vary-lock          # one (name filter), on the current build
    node tests/emu/run.mjs --no-video         # quicker
    node tests/emu/run.mjs --update NAME      # bless the golden frames this run shows (look at them first)
    node tests/emu/run.mjs --scenarios ~/Documents/Codex/fm1-lab/work/replays NAME   # a replayed session

Needs `build/felucca.fwsc` and `.elf` (`sh ./build.sh`), fm1-live (`FM1_LIVE`; default fm1-lab's
`work/fm1-emu/target/release/fm1-live`), ffmpeg and clang.

## Writing a scenario
`scenarios/<name>.mjs` exports `name`, `about`, `build(s)` and `checks(r)` (optional: `flash`, a fixture
image the run starts from). See `lib.mjs` for the full API.

- **Inputs (`s`):**
  - `press('SEQ')`, `press('F#3')`, `chord('EDIT', 'OCTM')`, `turn('K1', 60)`
  - `midiNote(60, {vel})`, `midiHits([36, 42], {ch: 10})`
  - `wait(ms)`, `toGrid(t0, 4)` (the next beat after PLAY at `t0`)
  - `mark('name')`
  - MIDI notes land one per sixteenth at 90 BPM by default (`STEP_MS`).
- **Checks (`r`):**
  - `r.frame(mark)` returns a Frame, with `count`, `diff`, `hash`, `brightestColumn`, `rgb`.
  - `r.ram(mark?)` returns RAM at a mark (a second run cut there), or at the end: `bytes('trk', off, len)`, `u8`, `i16`, `u32` by ELF symbol.
  - `r.layout(['offsetof(track_t, step)'])` gives struct offsets for the firmware's ABI.
  - `r.audioPeak(from, to)`
  - `r.golden(key, frame, rect?)`
  - `r.check(name, ok, detail)`
- **Statics are readable:** `nm` lists them (`mut_drum`, `undo`, `trk`, ...). The layout comes from a 32-bit ARM
  compile of `core.h`; `selfTest` checks it against the ELF.

## What the current scenarios cover
| Scenario | Shows |
|---|---|
| `vary-lock-undo` | LOCK rewrites track 1 from what VARY plays; EDIT+OCT- restores it byte for byte |
| `drum-vary-mutate` | Drums reach SEQ > VARY; MUTATE adds hits and ratchets only on used lanes, never drops a written hit |
| `synth-drift-bound` | 40 s of SPICE + MUTATE at 100 %: no note further than an octave from its written note |
| `vary-roll-views` | The VARY roll scrolls under a fixed playhead; the velocity lane matches the note bars (goldens) |
