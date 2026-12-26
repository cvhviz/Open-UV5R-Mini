// A channel's squelch turned quickly, as a knob on the computer does it (a tester, 2026-12-25): the flash is written once after the last
// step, not at each (4 KB erased each time), and nothing that reads or changes the channel meanwhile misses it.
//   node tests/keep_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const FILE = 'build/tmp/keep_ext.bin';
mkdirSync('build/tmp', { recursive: true });
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); return ok; };
class Emu extends LineLink {
  constructor(ext) {
    super(); this.erased = 0;
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--calib', '--calls', 'STORE_Put', ...(ext ? ['--ext', ext] : [])], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (/OUTSIDE/.test(l)) check(false, l);
      else if (l.startsWith('#call STORE_Put')) this.erased++;
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) for (let i = 0; i < 20; i++) await this.cmd('ping'); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 150); }
  async row(n) { for (const s of (await readConf(this)).sections) { const r = (await readSection(this, s.id)).find(x => x.name === n); if (r) return r; } return null; }
  async sql() { return (await this.row('SQUELCH')).value; }
  async setSql(v) { await putSetting(this, (await this.row('SQUELCH')).id, v); }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

const r = new Emu();
await r.state();
await r.wait(3000);
for (let i = 0; i < 4 && !(await r.state()).includes('screen MAIN'); i++) await r.key('EXIT');
await putSetting(r, (await r.row('VIEW')).id, 1); await putSetting(r, (await r.row('DUAL WATCH')).id, 0);   // else the state shows the side being listened to
const save = async () => {                  // MENU, CHANNEL, SAVE CH (14th, after CH ZONES), the first free one, saved
  await r.key('MENU');
  await r.key('MENU');
  for (let i = 0; i < 13; i++) await r.key('DOWN');
  await r.key('MENU');
  await r.key('MENU');
  for (let i = 0; i < 4 && !(await r.state()).includes('screen MAIN'); i++) await r.key('EXIT');
};
const tune = async f => { for (const c of f) await r.key(c); await r.wait(1700); };
await tune('146000');
await r.setSql(2);
await save();
await tune('147000');
await save();
await r.setSql(3);                          // the VFO's own
await r.key('VM');
let s = await r.state();
check(/ MR \d/.test(s), 'channel mode: ' + s);
const first = /freq ([\d.]+)/.exec(s)[1];
const id = (await r.row('SQUELCH')).id, turn = async (...to) => { for (const v of to) await putSetting(r, id, v); };
await r.wait(2500);
r.erased = 0;
await turn(3, 4, 5, 6, 7, 8, 9, 8, 7);
const during = r.erased;
await r.wait(2500);
check(during + r.erased <= 3, `nine steps of the squelch: ${r.erased} writes, ${during} of them while it was turned`);
check((await r.sql()) === '7', 'and it is what it was turned to: ' + await r.sql());
// at once to the other channel and back: it kept it
await turn(4, 5);
await r.key('UP');
check((await r.sql()) === '2', 'the other channel has its own: ' + await r.sql());
await r.key('DOWN');
check(/freq ([\d.]+)/.exec(await r.state())[1] === first && (await r.sql()) === '5', 'back at once: ' + await r.sql());
// at once something else of the same channel, that is written right away
await turn(6);
await putSetting(r, (await r.row('BANDWIDTH')).id, 1);
await turn(8);
await r.key('UP'); await r.key('DOWN'); await r.wait(2500);
check((await r.sql()) === '8' && /NARROW/.test((await r.row('BANDWIDTH')).value), `squelch, width, squelch: ${await r.sql()}, ${(await r.row('BANDWIDTH')).value}`);
// both channels changed one after the other
await turn(1);
await r.key('UP');
await turn(9);
await r.key('DOWN');
const one = await r.sql();
await r.key('UP');
check(one === '1' && (await r.sql()) === '9', `one, then the other: ${one} and ${await r.sql()}`);
r.end();
console.log(bad ? bad + ' failed' : 'keep_emu: all passed');
process.exit(bad ? 1 : 0);
