// SQUELCH as it reaches the radio chip (REG_78, open << 8 | close) in the built image: every level from the menu's
// setting and from F UP / DOWN, each side its own also while dual watch looks at the other one, kept over power-off,
// and a level a PC program wrote (CHIRP, the CPS) counts for both sides. tests/squelch_host.c has the levels themselves.
//   node tests/squelch_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { crc16 } from '../web/lib/cps.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
const FILE = 'build/tmp/squelch_ext.bin';
mkdirSync('build/tmp', { recursive: true });

class Emu extends LineLink {
  constructor(ext) {
    super();
    this.at = {};                        // tuned frequency (MHz, 0.01) -> the last REG_78 written there
    let r78 = null;
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--tones', '--pins', ...(ext ? ['--ext', ext] : [])], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l.startsWith('EXT WRITE OUTSIDE')) check(false, l);
      else if (l.startsWith('#tone ')) {
        const w = l.split(' '), f = (Number(w[4]) / 1e5).toFixed(1);
        if (w[2] === '78') { r78 = parseInt(w[3], 16); this.at[f] = r78; }
      } else if (l.startsWith('#pb ')) this.led = !!(parseInt(l.slice(4), 16) & 0x200);   // the green LED: the sound is on
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) for (let i = 0; i < 10; i++) await this.cmd('ping'); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 250); }
  async row(n) { for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === n) return x; }
  async set(n, what) { const r = await this.row(n); return (await putSetting(this, r.id, typeof what === 'number' ? what : (await readOptions(this, r)).indexOf(what))).value; }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
const dbm = v => v === undefined ? 'nothing' : `${(v >> 8) / 2 - 160} / ${(v & 255) / 2 - 160} dBm`;
const want = l => { const o = (-127 + 5 * (l || 1) + 160) * 2; return o << 8 | o - 6; };   // no calibration in the emulator

const r = new Emu();
await r.cmd('ping');
await r.set('BACKLIGHT', 'ALWAYS'); await r.set('BAT SAVE', 'OFF');
await r.set('VIEW', 'SINGLE VFO'); await r.set('DUAL WATCH', 'OFF');
for (let l = 0; l <= 9; l++) {
  await r.set('SQUELCH', l);
  await r.wait(60);
  check(r.at['145.5'] === want(l), `SQUELCH ${l} in the menu: opens / closes at ${dbm(r.at['145.5'])}`);
}
r.p.stdin.write('RX 0\n');
await r.set('SQUELCH', 0); await r.wait(300);
check(r.led, 'SQUELCH 0: the sound is on with no signal');
await r.set('SQUELCH', 3); await r.wait(400);
check(!r.led, 'SQUELCH 3: it is off with no signal');
r.p.stdin.write('RX 1\n'); await r.wait(500);
check(r.led, 'and on with one');
r.p.stdin.write('RX 0\n'); await r.wait(600);
await r.key('#'); await r.key('UP');
check(r.at['145.5'] === want(4) && (await r.row('SQUELCH')).value === '4', `F UP: 4, ${dbm(r.at['145.5'])}`);
await r.key('#'); await r.key('DOWN'); await r.key('#'); await r.key('DOWN');
check(r.at['145.5'] === want(2) && (await r.row('SQUELCH')).value === '2', `F DOWN twice: 2, ${dbm(r.at['145.5'])}`);

// each side its own
await r.key('AB');
for (const c of '446000') await r.key(c);
await r.wait(1700);
await r.set('SQUELCH', 7); await r.wait(60);
check(r.at['446.0'] === want(7), `the other side on 7: ${dbm(r.at['446.0'])}`);
await r.key('AB');
r.at = {};
await r.set('DUAL WATCH', 'ON');
await r.wait(3000);
check(r.at['145.5'] === want(2) && r.at['446.0'] === want(7), `dual watch: 145.520 at ${dbm(r.at['145.5'])}, 446.000 at ${dbm(r.at['446.0'])}`);
await r.set('DUAL WATCH', 'OFF');
await r.wait(8000);
r.p.stdin.write(`EXT ${FILE}\n`);
for (let i = 0; i < 5; i++) await r.cmd('ping');
r.end();

const levels = async (f, a, b, why) => {
  const q = new Emu(f);
  await q.cmd('ping');
  await q.set('DUAL WATCH', 'ON');
  q.at = {};
  await q.wait(3000);
  check(q.at['145.5'] === want(a) && q.at['446.0'] === want(b), `${why}: 145.520 at ${dbm(q.at['145.5'])}, 446.000 at ${dbm(q.at['446.0'])}`);
  q.end();
};
await levels(FILE, 2, 7, 'after a restart');

// SQUELCH 5 from a PC program: the settings' first byte in the log's current slot (store/settings.h), the VFOs as they were
const d = readFileSync(FILE);
let slot = 0;
while (!(d[0x9000 + (slot >> 3)] >> (slot & 7) & 1)) slot++;
const at = 0x9010 + slot * 0x60;
check(d[at] === 2, 'the settings say 2: ' + d[at]);
d[at] = 5;
const c = crc16(d.subarray(at, at + 0x5E));
d[at + 0x5E] = c & 255; d[at + 0x5F] = c >> 8;
writeFileSync(FILE + '2', d);
await levels(FILE + '2', 5, 5, 'SQUELCH 5 written by a PC');

console.log(bad ? `squelch_emu: ${bad} failed` : 'squelch_emu: all passed');
process.exit(bad ? 1 : 0);
