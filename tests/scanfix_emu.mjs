// The scan audit's fixes (2026-12-21) in the built image in the emulator. A VFO scan: the first hop down from between
// two steps, SEARCH started again on a signal that stays, squelch 0, a strong signal whose squelch bit comes late, and
// a scan started while the transmitter is still on. A channel scan: every channel skipped for now, and a mapped
// SQUELCH + pressed while it moves.
//   make ...; node tests/scanfix_emu.mjs          (SCANFIX_DIR=<build folder> runs another build)
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
class Emu extends LineLink {
  constructor(ext, lcd) {
    super();
    this.texts = [];
    this.starts = [];                                  // the frequencies the receiver was started on (10 Hz)
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--calib', '--texts', '--tones', ...(lcd ? ['--lcd'] : []),
      ...(process.env.SCANFIX_DIR ? ['--dir', process.env.SCANFIX_DIR] : []), ...(ext ? ['--ext', ext] : [])], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (/OUTSIDE/.test(l)) check(false, l);
      else if (l.startsWith('#text ')) this.texts.push(l.slice(6).split(' ').slice(2).join(' '));
      else if (l.startsWith('#tone ')) { const w = l.split(' '); if (w[2] === '30' && w[3] !== '0000') this.starts.push(Number(w[4])); }
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async freq() { return Number(/freq ([\d.]+)/.exec(await this.state())[1]); }
  async ch() { return Number(/ MR (-?\d+)/.exec(await this.state())?.[1] ?? -1); }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(10); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 150); }
  async row(name) {
    for (const s of (await readConf(this)).sections) {
      const row = (await readSection(this, s.id)).find(x => x.name === name);
      if (row) return row;
    }
    throw new Error('no setting ' + name);
  }
  async set(name, v) {                                 // by its index, or by its text
    const row = await this.row(name);
    const i = typeof v === 'number' ? v : (await readOptions(this, row)).indexOf(v);
    if (i < 0) throw new Error(`${name}: no ${v}`);
    return (await putSetting(this, row.id, i)).value;
  }
  async tune(f) { for (const c of f) await this.key(c); await this.wait(1700); }
  async line(l) { this.p.stdin.write(l + '\n'); await this.idle(3); }
  signal(f, level = '') { return this.line(`RX ${f} ${level}`); }
  async boot() {
    await this.state();
    await this.wait(3000);
    for (let i = 0; i < 4 && !(await this.state()).includes('screen MAIN'); i++) await this.key('EXIT');
    await this.set('VIEW', 1); await this.set('DUAL WATCH', 0); await this.set('= PRESS', 'SCAN'); await this.set('= DOUBLE', 'NONE');                    // one side: the state is the side that scans
  }
  // the frequencies or channels it is on at n moments, unevenly apart (a short lap comes round in a few ticks)
  async seen(what, n = 8) { const s = new Set(); for (let i = 0; i < n; i++) { s.add(await this[what]()); await this.idle(2 + i); } return [...s]; }
  // the frequencies the receiver is started on in a while: a scan that moves looks at many
  async tuned(ms = 600) { this.starts.length = 0; await this.wait(ms); return [...new Set(this.starts)]; }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

// ---------------------------------------------------------------------------------------------- a VFO scan
let r = new Emu();
await r.boot();
await r.set('SCAN MODE', 1);                           // CARRIER

// from between two steps, down: the step under it first (it was the one after that)
await r.set('STEP', 4);                                // 12.5 kHz
await r.tune('145523');
check(await r.freq() === 145.523, 'tuned to 145.523, between two 12.5 kHz steps: ' + await r.freq());
await r.signal(14552300);
await r.wait(500);
await r.key('EQ');
await r.wait(500);
check(await r.freq() === 145.523, 'the scan stops there on its signal: ' + await r.freq());
await r.signal(14551250);                              // now the signal is one step under it
await r.key('DOWN');
await r.wait(900);
check(await r.freq() === 145.513, 'DOWN from 145.523: 145.5125 (shown as 145.513) is looked at and its signal found (145.500 was the first hop): ' + await r.freq());
await r.key('EXIT');
await r.signal(0);
await r.set('SCAN FROM', 144);                         // the rest between 144 and 146 MHz
await r.set('SCAN TO', 146);

// SEARCH, started again on a signal that stays: one hop first
await r.set('STEP', 6);                                // 25 kHz
await r.set('SCAN MODE', 2);
await r.tune('145000');
await r.signal(1);
await r.wait(600);
await r.key('EQ');
await r.wait(700);
check(await r.freq() === 145.025, 'SEARCH started on an open squelch goes one step on and ends there: ' + await r.freq());
await r.key('EQ');
await r.wait(700);
check(await r.freq() === 145.05, 'and again: ' + await r.freq());
await r.signal(0);
await r.wait(400);
await r.key('EQ');                                 // nothing heard: it runs
await r.wait(400);
let seen = await r.seen('freq');
check(seen.length > 2, 'with nothing heard SEARCH scans: ' + seen.length + ' frequencies seen');
await r.signal(14575000);
await r.wait(2500);
check(await r.freq() === 145.75 && (await r.seen('freq', 3)).length === 1, 'and ends on the first signal: ' + await r.freq());
await r.signal(0);
await r.key('EXIT');

// squelch 0: the scan goes (it stayed for good where it was started), a carrier stops it, and it goes on after it
await r.set('SCAN MODE', 1);
await r.set('SQUELCH', 0);
await r.tune('145000');
await r.key('EQ');
await r.wait(600);
seen = await r.seen('freq');
check(seen.length > 2 && seen.every(f => f >= 144 && f <= 146), 'squelch 0: the scan moves: ' + seen.length + ' frequencies seen');
await r.signal(14550000);
await r.wait(2500);
check(await r.freq() === 145.5 && (await r.seen('freq', 3)).length === 1, 'squelch 0: it stops on a carrier: ' + await r.freq());
await r.signal(0);
await r.wait(3000);
seen = await r.seen('freq');
check(seen.length > 2, 'squelch 0: and goes on 2 s after it: ' + seen.length + ' frequencies seen');
await r.key('EXIT');
await r.set('SQUELCH', 3);

// a strong signal whose squelch bit shows only after 200 ms: the level look's hit gets the whole check
await r.line('SQDELAY 200');
await r.tune('145000');
await r.signal(14550000, 180);
await r.key('EQ');
await r.wait(4000);
check(await r.freq() === 145.5 && (await r.seen('freq', 3)).length === 1, 'a strong signal with a squelch 200 ms late is stopped on: ' + await r.freq());
await r.key('EXIT');
await r.signal(0);
await r.line('SQDELAY 0');

// = (SCAN) tapped and PTT pressed right after: the press's action comes while the transmitter is still on. The scan
// went round without the receiver and never stopped on anything
await r.tune('144500');
for (const off of [0, 60]) {
  await r.wait(1500);
  const t = await r.up();
  await r.cmd('key EQ 60');
  while (await r.up() - t < off) await r.cmd('ping');
  await r.line('PTT a 250');
  await r.wait(3000);
  await r.signal(1);
  await r.wait(1500);
  seen = await r.seen('freq', 6);
  check(seen.length === 1, `= tapped, PTT ${off} ms later: no deaf scan, with a signal everywhere it is on one frequency: ` + seen.join(' '));
  await r.signal(0);
  await r.key('EXIT');
  await r.wait(500);
}
await r.key('EQ');                                 // and a scan starts as ever after it
await r.wait(400);
seen = await r.seen('freq');
check(seen.length > 2, 'a scan after the transmission runs: ' + seen.length + ' frequencies seen');
await r.key('EXIT');
r.end();

// ---------------------------------------------------------------------------------------------- a channel scan
// six channels, 145.000 to 145.125, all with SCAN ADD
const N = 6;
const image = Buffer.alloc(0x200000, 0xFF);
for (let n = 0; n < N; n++) {
  const rec = Buffer.alloc(32), f = 14500000 + n * 2500;
  for (let i = 0, v = f; i < 4; i++, v = Math.floor(v / 100)) rec[i] = rec[4 + i] = (Math.floor(v % 100 / 10) << 4) | v % 10;
  rec[15] = 4;                                         // SCAN ADD
  rec.write('C' + (n + 1), 20);
  rec.copy(image, n * 32);
}
mkdirSync('build/tmp', { recursive: true });
writeFileSync('build/tmp/scanfix_ext.bin', image);
r = new Emu('build/tmp/scanfix_ext.bin', true);      // drawn, for the notes on the bottom line
await r.boot();
await r.set('SCAN MODE', 1);
if (await r.ch() < 0) await r.key('VM');
check(await r.ch() >= 0, 'channel mode: ' + await r.state());

// every channel skipped for now: the skips are dropped with a note and the scan goes on (it ended with a beep)
await r.signal(1);
await r.key('EQ');
await r.wait(600);
const skipped = [];
r.texts.length = 0;
for (let i = 0; i < N; i++) {
  skipped.push(await r.ch());
  await r.key('0');
  await r.wait(500);
}
check(new Set(skipped).size === N, 'key 0 on each stop: all six channels skipped in turn: ' + skipped.map(n => n + 1).join(' '));
check(r.texts.some(x => /^SKIPPED \(1 UNDOES\)$/i.test(x)), 'each skip says so');
check(r.texts.some(x => /^ALL SKIPPED: UNDONE$/i.test(x)), 'the last one says the skips are undone: ' + [...new Set(r.texts.filter(x => /SKIP/.test(x)))].join(' | '));
await r.signal(0);
await r.wait(3000);
seen = await r.tuned();
check(seen.length === N, 'and the scan goes on over all six channels: ' + seen.length + ' looked at');
await r.key('EXIT');

// LAMP PRESS mapped to SQUELCH +, pressed while the scan moves: the scan ends and no squelch is changed
await r.set('LAMP PRESS', 'SQUELCH +');
const sq = (await r.row('SQUELCH')).value;
await r.key('EQ');
await r.wait(500);
seen = await r.tuned();
check(seen.length === N, 'the scan moves: ' + seen.length + ' channels looked at');
r.texts.length = 0;
await r.key('LAMP');
await r.wait(500);
seen = await r.tuned();
check(seen.length <= 1, 'SQUELCH + on a mapped button ends the scan: ' + seen.length + ' channels looked at after it');
check((await r.row('SQUELCH')).value === sq && !r.texts.some(x => /^SQUELCH \d/.test(x)), 'and the squelch is as it was: ' + (await r.row('SQUELCH')).value);
await r.key('LAMP');
await r.wait(300);
check(Number((await r.row('SQUELCH')).value) === Number(sq) + 1, 'with no scan the button does its work: ' + (await r.row('SQUELCH')).value);
r.end();
console.log(bad ? bad + ' FAILED' : 'scanfix_emu: all passed');
process.exit(bad ? 1 : 0);
