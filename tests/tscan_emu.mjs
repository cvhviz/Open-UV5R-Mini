// The tone on the VFO (was TONE SCAN; FREQ COPY then 0 since 2026-12-18) in the built image in the emulator: the COPY screen, waiting until there is a signal, the tone found shown
// and kept only on MENU (by TSCAN SAVE), UP looking again, EXIT leaving with the tones as they were. The chip's scan
// result comes from boot_chain.py's CSS line, read only while REG_51 = 0x0300 and the signal is there. The screens
// are written to build/ui/tscan_*.hex.
//   node tests/tscan_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, putSetting } from '../web/lib/settings.js';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
mkdirSync('build/ui', { recursive: true });

class Emu extends LineLink {
  constructor() {
    super();
    this.p = spawn('python', ['emu/boot_chain.py', '--isa', '../pi32v2-isa', '--serve', '--lcd'], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (/OUTSIDE/.test(l)) check(false, l);
      else if (l.startsWith('#lcd ')) { const x = l.split(' ')[2]; if (x !== 'same') this.lcd = x; }
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async screen() { return /screen (\w+)/.exec(await this.state())[1]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(10); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 150); }
  async row(name) {
    for (const s of (await readConf(this)).sections) {
      const x = (await readSection(this, s.id)).find(y => y.name === name);
      if (x) return x;
    }
  }
  async set(name, k) { return (await putSetting(this, (await this.row(name)).id, k)).value; }
  async get(name) { return (await this.row(name)).value; }
  async shot(name) {
    this.p.stdin.write('LCD\n');
    await this.idle(3);
    if (this.lcd) this.last = this.lcd;
    writeFileSync(`build/ui/tscan_${name}.hex`, this.last);
    return this.last;
  }
  line(l) { this.p.stdin.write(l + '\n'); }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
const px = (s, x, y) => parseInt(s.substr((y * 128 + x) * 4, 4), 16);
const count = (s, c, y0, y1) => { let n = 0; for (let y = y0; y < y1; y++) for (let x = 0; x < 128; x++) n += px(s, x, y) === c; return n; };
const RX = 0x06EA, WARN = 0xFE40, DIM = 0x94D4, FAINT = 0x2987;   // the default theme
const STATE_Y = 108, TONE_Y = 89, STEP_Y = 15;                     // ui/screen_copy.c: STAT_Y, TP_Y + 11, STEP_Y

const r = new Emu();
await r.state();
await r.wait(3000);
for (let i = 0; i < 4 && await r.screen() !== 'MAIN'; i++) await r.key('EXIT');
for (const c of '146520') await r.key(c);
await r.wait(1700);                    // the typed frequency is taken after a pause
const rx0 = await r.set('RX TONE', 5), tx0 = await r.set('TX TONE', 7);
check(rx0 !== 'OFF' && tx0 !== 'OFF', `tones before: RX ${rx0}, TX ${tx0}`);
check(await r.set('TSCAN SAVE', 0) === 'RX+TX', 'TSCAN SAVE: RX+TX');

// F then * does nothing now
await r.key('#'); await r.key('*');
check(await r.screen() === 'MAIN', 'F then *: nothing (TONE SCAN is FREQ COPY\'s 0 now)');

// F then 4, then 0: the tone on the VFO, waiting while there is no signal (a tone set at the emulated chip is not
// read without one)
const open = async () => { await r.key('#'); await r.key('4'); await r.wait(300); await r.key('0'); };
r.line('CSS C 1000');
await open();
await r.wait(1500);
let s = await r.shot('wait');
check(await r.screen() === 'TSCAN', 'F then 4, then 0: the tone on the VFO');
const green0 = count(s, RX, STEP_Y, STEP_Y + 9);
check(count(s, DIM, STATE_Y, STATE_Y + 8) > 60 && green0 > 100 && green0 < 450, `no signal: WAITING FOR A SIGNAL, dim, only FREQ done (${green0})`);
check(count(s, FAINT, TONE_Y, TONE_Y + 16) > 20 && count(s, WARN, TONE_Y, TONE_Y + 16) === 0, 'and no tone (--)');

// a signal with 100.0 Hz: found, shown, nothing saved yet
r.line('RX 1');
await r.wait(2000);
s = await r.shot('found');
check(count(s, RX, STEP_Y, STEP_Y + 9) > 2 * green0 - 20, 'a signal: the tone found, FREQ and TONE tags green');
check(count(s, WARN, TONE_Y, TONE_Y + 16) > 100, 'the tone found in large yellow text');
check(await r.get('RX TONE') === 'OFF', 'while it runs the receive tone is off (any signal opens the squelch)');
r.line('RX 0');
await r.wait(1000);
s = await r.shot('found_after');
check(count(s, WARN, TONE_Y, TONE_Y + 16) > 100 && await r.screen() === 'TSCAN', 'the signal gone: the tone stays shown');

// EXIT: the tones as they were
await r.key('EXIT');
check(await r.screen() === 'MAIN', 'EXIT: back to the main screen');
check(await r.get('RX TONE') === rx0 && await r.get('TX TONE') === tx0, `EXIT: tones as they were (RX ${await r.get('RX TONE')}, TX ${await r.get('TX TONE')})`);

// again, MENU saves to both (RX+TX)
await open();
r.line('RX 1');
await r.wait(2000);
await r.key('MENU');
check(await r.screen() === 'MAIN', 'MENU: saved, the main screen');
check(await r.get('RX TONE') === '100.0' && await r.get('TX TONE') === '100.0', `MENU: 100.0 in RX and TX (RX ${await r.get('RX TONE')}, TX ${await r.get('TX TONE')})`);
r.line('RX 0');
await r.wait(1000);

// UP looks again: the tone found goes, waiting while the signal is away; RX only by TSCAN SAVE; DCS
check(await r.set('TSCAN SAVE', 1) === 'RX', 'TSCAN SAVE: RX');
r.line('CSS D 763813');
await open();
r.line('RX 1');
await r.wait(2000);
r.line('RX 0');
await r.wait(500);
await r.key('UP');
s = await r.shot('again');
check(count(s, DIM, STATE_Y, STATE_Y + 8) > 60 && count(s, WARN, TONE_Y, TONE_Y + 16) === 0, 'UP: waiting again, the tone found cleared');
r.line('RX 1');
await r.wait(2000);
s = await r.shot('dcs');
await r.key('MENU');
check(await r.get('RX TONE') === 'D023N' && await r.get('TX TONE') === '100.0', `DCS D023N found and saved to RX only (RX ${await r.get('RX TONE')}, TX ${await r.get('TX TONE')})`);
r.line('RX 0');
r.line('CSS 0');
await r.wait(500);

// MENU with nothing found does nothing; 0 goes back to FREQ COPY's seeking (1 FREQ not done: no green); PTT is not
// tried here
await open();
await r.key('MENU');
check(await r.screen() === 'TSCAN', 'MENU with nothing found: still the tone on the VFO');
await r.key('0');
await r.wait(500);
s = await r.shot('back_seek');
check(await r.screen() === 'TSCAN' && count(s, RX, STEP_Y, STEP_Y + 9) < 50, '0: back to a radio up close (SEEKING)');
await r.key('EXIT');
check(await r.get('RX TONE') === 'D023N', 'EXIT after nothing found: the receive tone as it was');

r.end();
console.log(bad ? `tscan_emu: ${bad} FAILED` : 'tscan_emu: all passed');
process.exit(bad ? 1 : 0);
