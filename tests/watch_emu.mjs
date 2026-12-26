// VIEW and DUAL WATCH in the built image in the emulator: SINGLE VFO draws one side, A/B switches it, dual watch brings both
// back, a signal on both sides shows the edge and the bottom line, and the choice is kept over power-off. The screens are written to build/ui/watch_*.hex.
//   node tests/watch_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
const FILE = 'build/tmp/watch_ext.bin';
mkdirSync('build/tmp', { recursive: true });
mkdirSync('build/ui', { recursive: true });

class Emu extends LineLink {
  constructor(ext) {
    super();
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--lcd', ...(ext ? ['--ext', ext] : [])], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l.startsWith('EXT WRITE OUTSIDE')) check(false, l);
      else if (l.startsWith('#lcd ')) { const x = l.split(' ')[2]; if (x !== 'same') this.lcd = x; }
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(10); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 300); }
  async freq() { return /freq (\S+)/.exec(await this.state())[1]; }
  async row(n = 'VIEW') {
    for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === n) return x;
  }
  // 2: both sides, with dual watch, as WATCH MODE's DUAL WATCH was
  async mode(k) { await putSetting(this, (await this.row('DUAL WATCH')).id, k === 2 ? 1 : 0); return (await putSetting(this, (await this.row()).id, k)).value; }
  // the panels' rows only: the status bar and the bottom line change by themselves
  async shot(name) {
    await this.wait(600);
    this.lcd = undefined;
    this.p.stdin.write('LCD\n');
    await this.idle(3);
    if (this.lcd) { this.last = this.lcd; }
    writeFileSync(`build/ui/watch_${name}.hex`, this.last);
    return this.last.slice(13 * 128 * 4, 112 * 128 * 4);
  }
  async save(f) { await this.wait(8000); this.p.stdin.write(`EXT ${f}\n`); await this.idle(5); }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

const r = new Emu();
await r.cmd('ping');
check(await r.mode(0) === 'SCOPE VIEW', 'SCOPE VIEW');
// side B on another frequency: one side is shown, so A/B exchanges the sides' channels and A is tuned twice
await r.key('AB');
for (const c of '446000') await r.key(c);
await r.wait(1700);
check(await r.freq() === '446.000', 'B on 446.000');
await r.key('AB');
check(await r.freq() === '145.520', 'A on 145.520');
const scope = await r.shot('scope');
// one side: always A, so that PTT-A sends on what is shown; A/B exchanges the two sides' channels
const badge = hex => [...Array(9).keys()].map(y => hex.slice(((14 + y) * 128 + 2) * 4, ((14 + y) * 128 + 11) * 4)).join('');
check(await r.mode(1) === 'SINGLE VFO', 'SINGLE VFO');
const oneA = await r.shot('one_a');
const badgeA = badge(r.last);
check(oneA !== scope, 'SINGLE VFO is drawn differently from SCOPE VIEW');
await r.key('AB');
const oneB = await r.shot('one_b');
check(oneB !== oneA && await r.freq() === '446.000', 'A/B: the other channel shown (446.000)');
check(badge(r.last) === badgeA, 'still side A (the A badge)');
await r.key('AB');
check(await r.shot('one_a2') === oneA && await r.freq() === '145.520', 'A/B back: the first channel again, on A');
// B selected on two sides, then SINGLE VFO: B's channel moves to A and is shown there
check(await r.mode(2) === 'SPLIT VIEW', 'SPLIT VIEW, B selected');
await r.key('AB');
check(await r.mode(1) === 'SINGLE VFO', 'SINGLE VFO again');
await r.shot('one_from_b');
check(await r.freq() === '446.000' && badge(r.last) === badgeA, "B's channel (446.000) shown as A");
await r.key('AB');
check(await r.shot('one_a3') === oneA, 'A/B: 145.520 on A again');
check(await r.mode(2) === 'SPLIT VIEW', 'SPLIT VIEW');
const both = await r.shot('dual');
check(both !== oneA && both !== scope, 'dual watch shows both sides');
// a signal on both sides: the side heard gets its bar across the panel (rows 31-33 of the panel, x 4 on), no edge at
// x 0, and the bottom line says how strong it is
const px = (hex, x, y) => hex.slice((y * 128 + x) * 4, (y * 128 + x) * 4 + 4);
r.p.stdin.write('RX 1\n');
await r.shot('dual_rx');
const heard = r.last;
check([0, 1].some(s => px(heard, 4, 45 + s * 51) !== px(both, 4, 45 + s * 51)), 'a side receiving has its bar');
check([0, 1].every(s => [26, 35, 45, 55].every(y => px(heard, 0, y + s * 51) === px(heard, 2, 25 + s * 51))), 'and no edge at the left (the panel background there)');
// "A 0:02 S9+20 -70": past the first second the time joins the signal (alone, "RX 0:02" would end at x 42)
await r.wait(2000);
await r.shot('dual_rx2');
let line = false;
for (let y = 118; y < 126; y++) for (let x = 60; x < 96; x++) line ||= px(r.last, x, y) !== px(r.last, 127, y);
check(line, 'the bottom line keeps the signal past the first second, with the time');
r.p.stdin.write('RX 0\n');
await r.wait(1500);
check(await r.mode(1) === 'SINGLE VFO', 'SINGLE VFO again');
await r.save(FILE);
r.end();

const t = new Emu(FILE);
await t.cmd('ping');
check((await t.row()).value === 'SINGLE VFO', 'kept over power-off');
check(await t.shot('restart') === oneA, 'and the screen shows one side');
t.end();
// dual watch and squelch 0 (issue 89): the side with its squelch open is not left
const d = new Emu();
await d.cmd('ping');
await d.key('AB');
for (const k of '446000') await d.key(k);
await d.key('MENU');
await d.wait(3000);
await d.key('AB');
await d.mode(2);
const squelch = async v => {
  for (const x of (await readConf(d)).sections) for (const row of await readSection(d, x.id)) if (row.name === 'SQUELCH') await putSetting(d, row.id, v);
  await d.wait(3000);
  const seen = new Set();
  for (let i = 0; i < 30; i++) { await d.wait(100); seen.add(/freq (\S+)/.exec(await d.state())[1]); }
  return seen.size;
};
check(await squelch(3) === 2, 'dual watch looks at both sides');
check(await squelch(0) === 1, 'at squelch 0 it stays on the side in use');
check(await squelch(3) === 2, 'and looks again with the squelch raised');
await d.key('AB');
await squelch(0);                            // B's own
await d.key('AB');
check(await squelch(3) === 1, 'the other side at squelch 0 is not jumped to');
d.end();

console.log(bad ? `watch_emu: ${bad} failed` : 'watch_emu: all passed');
process.exit(bad ? 1 : 0);
