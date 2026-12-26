// A station being heard is not cut by a key that changes nothing the receiver is set up with: VIEW through its
// three views (F then 8, and the menu row), from side B too, the tuning step (F 1) and the power (F 6). Cut means
// RADIO_Apply or BK4819_RxOn called, REG_30 written 0, the audio set again (BK4819_SetAF: the amp's vote and the
// green LED go with it) or the green LED's pin (PB9) low. A typed frequency must show all of it, or the test sees nothing.
//   node tests/viewkeep_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
let log = [];

class Emu extends LineLink {
  constructor() {
    super();
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--tones', '--pins', '--calls', 'RADIO_Apply,BK4819_RxOn,BK4819_SetAF'],
      { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l[0] === '#') log.push(l);
      else if (l !== '.') this.gotText(l + '\n');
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
  async row(name) {
    for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === name) return x;
  }
  async set(name, k) { return (await putSetting(this, (await this.row(name)).id, k)).value; }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

// what the receiver was made to do since the last look
const cuts = () => {
  const c = [];
  for (const l of log) {
    const w = l.split(' ');
    if (w[0] === '#call') c.push(w[1]);
    else if (w[0] === '#tone' && w[2] === '30' && w[3] === '0000') c.push('REG_30=0');
    else if (w[0] === '#pb' && !(parseInt(w[1], 16) & 0x200)) c.push('green LED off');
  }
  log = [];
  return c;
};
const heard = async r => / carrier /.test(await r.state());
// one step: done with the station on, then 1.5 s for what a later tick would do (dual watch, the spectrum)
const quiet = async (r, what, f) => {
  cuts();
  const v = await f();
  await r.wait(1500);
  const c = cuts();
  check(!c.length && await heard(r), `${what}: the station is heard through it` + (c.length ? ` (${[...new Set(c)].join(', ')})` : ''));
  return v;
};

const r = new Emu();
await r.cmd('ping');
await r.wait(1500);
{ const row = await r.row('BEEP'); await putSetting(r, row.id, (await readOptions(r, row)).indexOf('OFF')); }
// B on another frequency, A selected, SCOPE VIEW
await r.key('AB');
for (const c of '446000') await r.key(c);
await r.wait(1700);
await r.key('AB');
check(await r.set('VIEW', 0) === 'SCOPE VIEW' && await r.set('DUAL WATCH', 0) === 'OFF' && await r.freq() === '145.520', 'SCOPE VIEW, A on 145.520, B on 446.000');
r.p.stdin.write('RX 14552000\n');
await r.wait(1500);
cuts();
check(await heard(r), 'a station on 145.520 is heard');

const view = async () => (await r.row('VIEW')).value;
const f8 = async () => { await r.key('#'); await r.key('8'); return view(); };
check(await quiet(r, 'F 8 to SINGLE VFO', f8) === 'SINGLE VFO', 'SINGLE VFO');
check(await quiet(r, 'F 8 to SPLIT VIEW', f8) === 'SPLIT VIEW', 'SPLIT VIEW');
check(await quiet(r, 'F 8 to SCOPE VIEW', f8) === 'SCOPE VIEW', 'SCOPE VIEW');
for (const [k, name] of [[2, 'SPLIT VIEW'], [1, 'SINGLE VFO'], [0, 'SCOPE VIEW']])
  check(await quiet(r, `the VIEW row to ${name}`, () => r.set('VIEW', k)) === name, name);
await quiet(r, 'SCOPE SHOWS BARS', () => r.set('SCOPE SHOWS', 1));
await quiet(r, 'SCOPE SHOWS WAVE', () => r.set('SCOPE SHOWS', 0));
await quiet(r, 'F 1 (the tuning step)', async () => { await r.key('#'); await r.key('1'); });
await quiet(r, 'F 6 (the power)', async () => { await r.key('#'); await r.key('6'); });
await quiet(r, 'F on and off', async () => { await r.key('#'); await r.key('#'); });
await quiet(r, 'LAMP three times', async () => { for (let i = 0; i < 3; i++) await r.key('LAMP'); });
await quiet(r, 'MENU and EXIT', async () => { await r.key('MENU'); await r.key('EXIT'); });

// from side B: DUAL WATCH with B selected and the station on B; one side shown moves B's channel to A, which is
// what the receiver is tuned to already
r.p.stdin.write('RX 0\n');
await r.wait(1500);
await r.set('VIEW', 2); await r.set('DUAL WATCH', 1);
await r.key('AB');
check(await r.freq() === '446.000' || (await r.wait(400), await r.freq() === '446.000'), 'DUAL WATCH, B selected (446.000)');
r.p.stdin.write('RX 44600000\n');
await r.wait(2500);
check(await heard(r) && await r.freq() === '446.000', 'a station on 446.000 is heard on B');
check(await quiet(r, 'F 8 from B to SCOPE VIEW', f8) === 'SCOPE VIEW' && await r.freq() === '446.000', "SCOPE VIEW, B's channel on A");

// the other way round: a key that tunes is seen as a cut
cuts();
for (const c of '14552000') await r.key(c);              // all 8 digits: it tunes at the last
await r.wait(500);
const c = cuts();
check(await r.freq() === '145.520' && c.includes('RADIO_Apply') && c.includes('BK4819_RxOn') && c.includes('REG_30=0') && c.includes('green LED off'),
  'a typed frequency restarts the receiver, and the test sees it');
r.end();

console.log(bad ? `viewkeep_emu: ${bad} failed` : 'viewkeep_emu: all passed');
process.exit(bad ? 1 : 0);
