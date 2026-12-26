// Dual watch while one side scans, in the built image in the emulator: the scan on A goes on, a signal on B is
// heard (the radio stays on B while it lasts and 0.5 s after), then A's scan goes on from where it was.
//   make ufw ...; node tests/scanwatch_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
class Emu extends LineLink {
  constructor() {
    super();
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve'], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (/OUTSIDE/.test(l)) check(false, l);
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async freq() { return Number(/freq ([\d.]+)/.exec(await this.state())[1]); }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) for (let i = 0; i < 20; i++) await this.cmd('ping'); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 150); }
  async scans() {                                      // = scans at once
    for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id))
      if (x.name === '= PRESS' || x.name === '= DOUBLE') await putSetting(this, x.id, x.name === '= PRESS' ? 2 : 0);
  }
  async watch(k) {
    for (const s of (await readConf(this)).sections) {
      const rows = await readSection(this, s.id), row = rows.find(x => x.name === 'VIEW');
      if (!row) continue;
      await putSetting(this, rows.find(x => x.name === 'DUAL WATCH').id, k === 2 ? 1 : 0);
      return (await putSetting(this, row.id, k)).value;
    }
  }
  signal(f) { this.p.stdin.write(`RX ${f}\n`); }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

const r = new Emu();
await r.state();
await r.wait(3000);
for (let i = 0; i < 4 && !(await r.state()).includes('screen MAIN'); i++) await r.key('EXIT');
const tune = async f => { for (const c of f) await r.key(c); await r.wait(1700); };

await r.scans();
check(await r.watch(0) === 'SCOPE VIEW', 'SCOPE VIEW while the sides are set (A/B exchanges them)');
await r.key('AB');
await tune('446000');
check(await r.freq() === 446, 'B on 446.000: ' + await r.freq());
await r.key('AB');
await tune('133350');
check(await r.freq() === 133.35, 'A on 133.350: ' + await r.freq());
check(await r.watch(2) === 'SPLIT VIEW', 'SPLIT VIEW with DUAL WATCH');

await r.key('EQ');                             // scan A
await r.wait(1500);
const seen = new Set();
for (let i = 0; i < 12; i++) { seen.add(await r.freq()); await r.wait(100); }
const moving = [...seen].filter(f => f !== 446 && f !== 133.35);
check(moving.length >= 3, 'A scans with dual watch on: ' + [...seen].join(' '));

r.signal(44600000);                                // a signal on B only
await r.wait(2500);
const onB = [];
for (let i = 0; i < 8; i++) { onB.push(await r.freq()); await r.wait(150); }
check(onB.every(f => f === 446), 'the signal on B is heard, the radio stays there: ' + onB.join(' '));
const before = Math.max(...moving);

r.signal(0);
await r.wait(1000);                                // 0.5 s of hang while scanning (DW_SCAN_HANG_MS), then back to A
const after = new Set();
for (let i = 0; i < 12; i++) { after.add(await r.freq()); await r.wait(100); }
const backA = [...after].filter(f => f !== 446);
check(backA.length >= 3, 'B gone: A scans again: ' + [...after].join(' '));
check(Math.min(...backA) >= before - 1, 'from where it was (about ' + before + '): ' + backA.join(' '));

await r.key('EXIT');
await r.wait(1500);
const exitAt = await r.freq();
check(exitAt !== 133.35 && exitAt !== 446, 'EXIT: stays where the scan was on A (personal build): ' + exitAt);

// the same with static: on a radio noise gives the scan a level hit to check every few hops, and each check came
// straight after the last; dual watch must still get its look (DW_Due holds the next hop for it)
r.p.stdin.write(`NOISE ${process.env.SW_NOISE || 1}\n`);
await r.key('EQ');
await r.wait(1500);
const noisy = new Set();
for (let i = 0; i < 12; i++) { noisy.add(await r.freq()); await r.wait(100); }
check([...noisy].filter(f => f !== 446).length >= 2, 'with static, A still scans: ' + [...noisy].join(' '));
r.signal(44600000);
await r.wait(2500);
const onB2 = [];
for (let i = 0; i < 8; i++) { onB2.push(await r.freq()); await r.wait(150); }
check(onB2.every(f => f === 446), 'with static, the signal on B is heard: ' + onB2.join(' '));
r.signal(0);
r.p.stdin.write('NOISE 0\n');
await r.key('EXIT');
r.end();
console.log(bad ? bad + ' FAILED' : 'scanwatch_emu: all passed');
process.exit(bad ? 1 : 0);
