// Run the emulator QA scenarios and write the evidence and a report.
//
//   node tests/emu/run.mjs [--out DIR] [--no-video] [--update] [--scenarios DIR] [NAME_FILTER...]
//   --update blesses the golden frames this run shows (look at them first)
//
// Needs build/felucca.fwsc + .elf (sh ./build.sh), fm1-live (FM1_LIVE, default fm1-lab's build), ffmpeg,
// clang. Writes DIR/<scenario>/... (lib.mjs), DIR/report.md and DIR/summary.json; the last line on stdout
// is the summary as JSON. Exit 0 when every scenario passed.
import fs from 'node:fs';
import path from 'node:path';
import { runScenario, selfTest, ROOT, LIVE, FWSC } from './lib.mjs';

const argv = process.argv.slice(2);
const opt = (k) => { const i = argv.indexOf(k); if (i < 0) return null; const v = argv[i + 1]; argv.splice(i, 2); return v; };
const flag = (k) => { const i = argv.indexOf(k); if (i < 0) return false; argv.splice(i, 1); return true; };
const stamp = new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19);
const out = path.resolve(opt('--out') || path.join(ROOT, 'build/qa', stamp));
const video = !flag('--no-video');
if (flag('--update')) process.env.FM1_QA_UPDATE = '1';
const extra = opt('--scenarios');   // another folder of scenarios (replays: fm1-lab work/replays)
const filters = argv;

for (const [what, f] of [['fm1-live', LIVE], ['firmware', FWSC]]) if (!fs.existsSync(f)) { console.error(`no ${what} at ${f}`); process.exit(2); }
selfTest();
fs.mkdirSync(out, { recursive: true });
const dir = path.resolve(extra || path.join(ROOT, 'tests/emu/scenarios'));
const files = fs.readdirSync(dir).filter((f) => f.endsWith('.mjs')).sort().filter((f) => !filters.length || filters.some((x) => f.includes(x)));
const results = [];
for (const f of files) {
  const mod = await import(path.join(dir, f));
  process.stderr.write(`${mod.name} ... `);
  const r = await runScenario(mod, out, { video });
  results.push(r);
  process.stderr.write(`${r.pass ? 'PASS' : 'FAIL'} (${r.seconds.toFixed(1)} s)\n`);
  for (const c of r.checks) if (!c.ok) process.stderr.write(`    x ${c.name}: ${c.detail}\n`);
  if (r.error) process.stderr.write(`    error: ${r.error.split('\n')[0]}\n`);
}
const git = (() => { try { return fs.readFileSync(path.join(ROOT, '.git/HEAD'), 'utf8').trim(); } catch { return ''; } })();
const md = [
  `# Emulator QA report`, '',
  `- Run: ${stamp}; firmware: \`${path.relative(ROOT, FWSC)}\` (${git})`,
  `- ${results.filter((r) => r.pass).length}/${results.length} scenarios passed`, '',
  '| Scenario | Result | Checks | Evidence |', '|---|---|---|---|',
  ...results.map((r) => `| **${r.name}**: ${r.about} | ${r.pass ? 'PASS' : '**FAIL**'} | ${r.checks.filter((c) => c.ok).length}/${r.checks.length} | [video](${r.name}/video.mp4) · [sheet](${r.name}/sheet.png) · [steps](${r.name}/steps.log) |`),
  '', ...results.flatMap((r) => [`## ${r.name}`, '', r.about, '', ...r.checks.map((c) => `- ${c.ok ? 'ok' : '**FAIL**'} ${c.name}${c.detail ? `: ${c.detail}` : ''}`), ...(r.error ? ['', '```', r.error, '```'] : []), '']),
].join('\n');
fs.writeFileSync(path.join(out, 'report.md'), md);
const summary = { out, passed: results.filter((r) => r.pass).length, total: results.length, failed: results.filter((r) => !r.pass).map((r) => r.name), report: path.join(out, 'report.md') };
fs.writeFileSync(path.join(out, 'summary.json'), JSON.stringify({ ...summary, results }, null, 2));
console.log(JSON.stringify(summary));
process.exit(summary.failed.length || !results.length ? 1 : 0);
