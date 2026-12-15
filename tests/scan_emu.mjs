// UP/DOWN while scanning, in the built image in the emulator: the scan goes on that way, also from a signal it stopped
// on, and that signal is not put on the skip list. Squelch 0 (every frequency open, tried one by one: the fast scan's
// level probe does not see the emulator's signal) and a signal on all (RX 1): the scan stops wherever it is, so each
// UP or DOWN shows as one step that way; DOWN after UP comes back to the first stop (not skipped).
//   node tests/scan_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, putSetting } from '../web/lib/settings.js';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
class Emu extends LineLink {
  constructor() {
    super();
    this.p = spawn('python', ['emu/boot_chain.py', '--isa', '../pi32v2-isa', '--serve'], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => { if (l !== '.' && l[0] !== '#') this.gotText(l + '\n'); });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) for (let i = 0; i < 10; i++) await this.cmd('ping'); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 1200); }
  async freq() { return Math.round(Number(/freq (\S+)/.exec(await this.state())[1]) * 1e5); }   // 10 Hz
  async set(name, v) {
    for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === name) return (await putSetting(this, x.id, v)).value;
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

const r = new Emu();
await r.cmd('ping');
check(await r.set('WATCH MODE', 0) === 'SINGLE VFO', 'SINGLE VFO (the state is the side shown)');
check(await r.set('SQUELCH', 0) !== undefined, 'SQUELCH 0');
for (const c of '446000') await r.cmd(`key ${c} 70`), await r.wait(300);   // inside the scan range (400-470 here)
await r.wait(1700);
const start = await r.freq();
check(start === 44600000, `446.000 typed (${start / 1e5})`);
r.p.stdin.write('RX 1\n');
await r.key('#', 900);                   // held: SCAN
const f1 = await r.freq();
await r.wait(1500);
check(await r.freq() === f1, `the scan stops on a signal (${f1 / 1e5}) and stays`);
await r.key('UP');
const f2 = await r.freq();
check(f2 > f1, `UP: on up from the stop (${f2 / 1e5})`);
await r.key('DOWN');
const f3 = await r.freq();
check(f3 === f1, `DOWN: down again, and stops on the first stop (${f3 / 1e5}): it was not skipped`);
await r.key('DOWN');
const f4 = await r.freq();
check(f4 < f1 && Math.abs((f1 - f4) - (f2 - f1)) <= 100, `DOWN again: on down, one step (${f4 / 1e5}; the state shows 3 decimals)`);
await r.key('EXIT');
check(await r.freq() === start, 'EXIT: back where the scan started');
r.end();
console.log(bad ? `scan_emu: ${bad} failed` : 'scan_emu: all passed');
process.exit(bad ? 1 : 0);
