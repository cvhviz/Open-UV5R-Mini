// PRIORITY CH and REPLY SIDE (app.c prio_tick, rx_end_tick) in the built image in the emulator. A channel on 145.000
// is the priority one, the VFO on 146.000: a signal on 145.000 alone takes the radio there, PTT-A sends on it, and two
// seconds after the signal ends the VFO is back. Then dual watch with B on 147.000 and REPLY SIDE 5S: after a signal on
// B, PTT-A sends on B; after a key, on A again. Last, REPLY SIDE, END BEEP and TONE SEEN are kept over power-off
// (MODE_REC bytes 29-31).
//   make ufw ...; node tests/prio_emu.mjs
import { spawn } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { createInterface } from 'node:readline';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); return ok; };
const events = [];
let seqs = 0;                               // sounds of several notes begun (FMRX_BeepSeq)
const beeps = [];                           // [ms, hz, length] from the emulator's FMRX_Beep
class Emu extends LineLink {
  constructor(ext) {
    super();
    this.p = spawn('python', ['emu/boot_chain.py', '--isa', '../pi32v2-isa', '--serve', '--calls', 'FMRX_BeepSeq', '--calib', '--tones', ...(ext ? ['--ext', ext] : [])],
                   { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (/OUTSIDE/.test(l)) check(false, l);
      else if (l.startsWith('#tone ')) events.push(l.split(' '));
      else if (l.startsWith('#call FMRX_BeepSeq')) seqs++;
      else if (l.startsWith('#beep ')) beeps.push(l.split(' ').map(Number).slice(1));
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  line(t) { this.p.stdin.write(t + '\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(10); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 150); }
  async home() { for (let i = 0; i < 5 && !(await this.state()).includes('screen MAIN'); i++) await this.key('EXIT'); }
  async row(n) { for (const s of (await readConf(this)).sections) { const r = (await readSection(this, s.id)).find(x => x.name === n); if (r) return r; } return null; }
  async set(name, what) {
    const r = await this.row(name);
    if (!check(r, `${name}: a setting`))
      return;
    const got = await putSetting(this, r.id, (await readOptions(this, r)).indexOf(what));
    check(got.value === what, `${name}: ${got.value}`);
  }
  async freq() { return /freq ([\d.]+)/.exec(await this.state())[1]; }
  async save(f) { await this.wait(8000); this.p.stdin.write(`EXT ${f}\n`); await this.idle(5); }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

const r = new Emu();
await r.state();
await r.wait(3000);
await r.home();
await r.set('VIEW', 'SCOPE VIEW'); await r.set('DUAL WATCH', 'OFF');
const tune = async f => { for (const c of f) await r.key(c); await r.wait(1700); };
const save = async () => {                  // MENU, CHANNEL, SAVE CH (14th, after CH ZONES), the first free one
  await r.key('MENU');
  await r.key('MENU');
  for (let i = 0; i < 13; i++) await r.key('DOWN');
  await r.key('MENU');
  await r.key('MENU');
  await r.home();
};
await tune('145000');
await save();
await tune('146000');
check(/ VFO /.test(await r.state()) && (await r.freq()).startsWith('146.0'), 'VFO on 146.000: ' + await r.state());

// MENU, RADIO (the second section since 2026-12-18), PRIORITY (5th): the first channel
await r.key('MENU');
await r.key('3');                                  // by its number: sections come and go
for (let i = 0; i < 5; i++) await r.key('DOWN');   // A/B, MEMORY, VIEW, DUAL WATCH, ZONE, PRIORITY
await r.key('MENU');
await r.key('UP');
await r.key('MENU');
await r.home();

// a signal on 145.000 only: the priority look finds it and holds there
const kHz = f => Math.round(f / 100);    // REG_38/39 are in 10 Hz
const TX = () => events.filter(e => e[2] === '30' && e[3] === 'C1FE');
r.line('RX 14500000');
await r.wait(2500);
check((await r.freq()).startsWith('145.0') && /carrier/.test(await r.state()), 'held on the priority channel: ' + await r.state());
events.length = 0;
r.line('PTT a 400');
await r.idle(400);
await r.wait(300);
const t1 = TX();
check(t1.length && Math.abs(kHz(Number(t1[0][4])) - 145000) <= 1, 'PTT-A sent on it: ' + (t1[0] || []).join(' '));
r.line('RX 0');
await r.wait(3500);
check((await r.freq()).startsWith('146.0'), 'two seconds after it ends: back on the VFO: ' + await r.freq());

// no signal anywhere: it only looks, each second, and stays on the VFO
let seen145 = 0;
for (let i = 0; i < 20; i++) { if ((await r.freq()).startsWith('145.0')) seen145++; await r.wait(100); }
check(seen145 < 20, `nothing heard: a look now and then, not held (${seen145} of 20 reads on 145.000)`);

// PRIORITY OFF again (the menu's first page opens on RADIO, the section left last), then REPLY SIDE with dual watch:
// B on 147.000
await r.key('MENU');
await r.key('3');
for (let i = 0; i < 5; i++) await r.key('DOWN');
await r.key('MENU');
await r.key('DOWN');
await r.key('MENU');
await r.home();
seen145 = 0;
for (let i = 0; i < 20; i++) { if ((await r.freq()).startsWith('145.0')) seen145++; await r.wait(100); }
check(seen145 === 0, `PRIORITY OFF: no more looks (${seen145} of 20 reads on 145.000)`);
await r.key('AB');
await tune('147000');
await r.key('AB');
check((await r.freq()).startsWith('146.0'), 'A on 146.000 again: ' + await r.freq());
await r.set('REPLY SIDE', '5S');
await r.set('VIEW', 'SPLIT VIEW'); await r.set('DUAL WATCH', 'ON');
r.line('RX 14700000');
await r.wait(1500);
r.line('RX 0');
await r.wait(2600);                         // the end of it, and dual watch's hang on B
events.length = 0;
r.line('PTT a 400');
await r.idle(400);
await r.wait(300);
const t2 = TX();
check(t2.length && Math.abs(kHz(Number(t2[0][4])) - 147000) <= 1, 'REPLY SIDE: PTT-A sent on B, where it was heard: ' + (t2[0] || []).join(' '));
await r.wait(1500);
await r.key('UP');                          // a key ends the reply time (and steps A)
await r.key('DOWN');
await r.wait(800);
events.length = 0;
r.line('PTT a 400');
await r.idle(400);
await r.wait(300);
const t3 = TX();
check(t3.length && Math.abs(kHz(Number(t3[0][4])) - 146000) <= 1, 'after a key: PTT-A sends on A: ' + (t3[0] || []).join(' '));
await r.set('END BEEP', 'TWO-TONE');
r.line('RX 14600000');                      // a signal on A, a second long, then gone: TWO-TONE, high then low
await r.wait(1200);
seqs = 0;
r.line('RX 0');
await r.wait(800);
check(seqs === 1, 'END BEEP TWO-TONE: its notes are played once when the signal ends: ' + seqs);   // the notes: tests/toneseq_host.py
await r.set('TONE SEEN', 'OFF');
const FILE = 'build/tmp/prio_ext.bin';
mkdirSync('build/tmp', { recursive: true });
await r.save(FILE);
r.end();
const k = new Emu(FILE);
await k.cmd('ping');
for (const [n, v] of [['REPLY SIDE', '5S'], ['END BEEP', 'TWO-TONE'], ['TONE SEEN', 'OFF']])
  check((await k.row(n))?.value === v, `kept over power-off: ${n} ${v}`);
k.end();
console.log(bad ? `prio_emu: ${bad} FAILED` : 'prio_emu: all passed');
process.exit(bad ? 1 : 0);
