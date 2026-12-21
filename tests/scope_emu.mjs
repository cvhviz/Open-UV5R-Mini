// WATCH MODE SCOPE VIEW in the built image in the emulator: one side with a panel under its tags. Nothing heard: the
// spectrum, where a signal 4 steps above the frequency stands up in its column (the middle one is the frequency's
// own), and a signal on the frequency itself still opens the squelch at once (the sweep stops for it). Heard: what
// SCOPE SHOWS picks (WAVE here), then the spectrum again. And the sweep does not keep a signal out (2026-12-20, a
// repeater a radio never opened for in SCOPE VIEW): with the emulator's squelch bit made slow to open after each
// receiver start (SQDELAY), a carrier still opens it, through the unbroken listen between bursts and through the
// wait while the frequency's own level is up; a carrier that never opens holds the sweep only once.
//   make ufw ...; node tests/scope_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, putSetting } from '../web/lib/settings.js';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
const RX = 0x06EA, WARN = 0xFE40, TEXT = 0xFFFF, ACCENT = 0x2C1F;   // the default theme's receive, yellow, text and accent colors (RGB565)
class Emu extends LineLink {
  constructor() {
    super();
    this.starts = [];                              // receiver starts (REG_30 on): [clock ms, frequency in 10 Hz]
    this.p = spawn('python', ['emu/boot_chain.py', '--isa', '../pi32v2-isa', '--serve', '--lcd', '--tones'], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (/OUTSIDE/.test(l)) check(false, l);
      else if (l.startsWith('#lcd ')) { const x = l.split(' ')[2]; if (x !== 'same') this.lcd = x; }
      else if (l.startsWith('#tone ')) { const w = l.split(' '); if (w[2] === '30' && w[3] !== '0000') this.starts.push([Number(w[1]), Number(w[4])]); }
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async freq() { return Number(/freq ([\d.]+)/.exec(await this.state())[1]); }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(10); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 150); }
  async set(name, k) {
    for (const s of (await readConf(this)).sections) {
      const row = (await readSection(this, s.id)).find(x => x.name === name);
      if (row) return (await putSetting(this, row.id, k)).value;
    }
  }
  async shot(name) {
    this.p.stdin.write('LCD\n');
    await this.idle(3);
    if (this.lcd) this.last = this.lcd;
    writeFileSync(`build/ui/scope_${name}.hex`, this.last);
    return this.last;
  }
  signal(f, level = '') { this.p.stdin.write(`RX ${f} ${level}\n`); }
  sqdelay(ms) { this.p.stdin.write(`SQDELAY ${ms}\n`); }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
const px = (s, x, y) => parseInt(s.substr((y * 128 + x) * 4, 4), 16);
const count = (s, c, y0, y1) => { let n = 0; for (let y = y0; y < y1; y++) for (let x = 0; x < 128; x++) n += px(s, x, y) === c; return n; };
// how many columns have something on row y of the panel
const lit = (s, y) => { let n = 0; for (let i = 0; i < 42; i++) n += px(s, 2 + 3 * i, y) !== 0; return n; };
// a spectrum column's height: lit rows from the panel's bottom (y 108) up
const column = (s, i) => { let h = 0; while (h < 11 && px(s, 2 + 3 * i, 108 - h) !== 0) h++; return h; };
const MID = 103, FLOOR = 108;                      // the wave's middle row, the spectrum's bottom row

const r = new Emu();
await r.state();
await r.wait(3000);
for (let i = 0; i < 4 && !(await r.state()).includes('screen MAIN'); i++) await r.key('EXIT');
for (const c of '146520') await r.key(c);
await r.wait(1700);
check(await r.freq() === 146.52, 'A on 146.520: ' + await r.freq());
check(await r.set('WATCH MODE', 0) === 'SCOPE VIEW', 'WATCH MODE: SCOPE VIEW');
check(await r.set('SCOPE SHOWS', 0) === 'WAVE', 'SCOPE SHOWS: WAVE (the spectrum while nothing is heard)');
await r.key('EXIT'); await r.key('EXIT');

r.signal(14657000);                                // 146.570: 4 steps of 12.5 kHz above
await r.wait(4000);                                // a sweep is three bursts about 410 ms apart, about 1.2 s here
let s = await r.shot('spec');
const hs = Array.from({ length: 42 }, (_, i) => column(s, i));
const others = hs.filter((_, i) => Math.abs(i - 25) > 1 && i !== 21);   // 21: the frequency's own, a line to the top
check(hs[25] >= 8 && Math.max(...others) <= 3, 'the signal stands up in column 25: ' + hs.join(','));
check(px(s, 2 + 3 * 25, 109 - hs[25]) === TEXT, 'and is marked with a white cap (personal build: columns in their level\'s color)');
check(px(s, 65, FLOOR) === ACCENT && px(s, 66, FLOOR) === ACCENT && px(s, 64, FLOOR) === 0 && px(s, 65, 110) === TEXT && px(s, 64, 111) === TEXT
      && px(s, 65, 109) === 0, 'the frequency\'s own: blue, 2 px wide as the others, a white arrow under it at y 110-111, y 109 clear');
check(count(s, WARN, 89, 97) > 40, 'its frequency in yellow in the STEP row\'s place (PK 146.57000)');
check(await r.freq() === 146.52, 'the frequency is still 146.520 after the sweeps: ' + await r.freq());
r.signal(14662000);                                // 146.620: 8 steps up, after battery save would have begun (10 s idle)
await r.wait(2000);
s = await r.shot('spec_peak');
const DIM = 0x94D4;
let dot = -1;
for (let y = 98; y < 108; y++) if (px(s, 2 + 3 * 25, y) === DIM) dot = y;
check(dot >= 98 && column(s, 25) < 108 - dot, 'the peak hold: a gray dot over column 25 after the signal left it (row ' + dot + ', column ' + column(s, 25) + ')');
await r.wait(10500);
s = await r.shot('spec_late');
check(column(s, 29) >= 8, 'past 10 s idle the sweep goes on (battery save waits): column 29 = ' + column(s, 29));

r.signal(14652000);                                // on the frequency itself
await r.wait(500);
s = await r.shot('open');
check(count(s, RX, 24, 56) > 100, 'a signal on 146.520 opens it within 0.5 s (the frequency in green)');
r.signal(0);
await r.wait(1500);

r.signal(14652000);
await r.wait(800);
s = await r.shot('auto_rx');
check(lit(s, MID) > 30 && lit(s, FLOOR) === 0, 'heard: the wave (its middle line, nothing on the bottom row)');
r.signal(0);
await r.wait(1000);
s = await r.shot('auto_idle');
check(lit(s, FLOOR) > 30 && lit(s, MID) < 5 && count(s, TEXT, 24, 56) > 100, '1 s after: the spectrum again (its bottom row)');

check(count(s, TEXT, 80, 88) > 40, 'the RX row over the panel');

// the sweep's own timing, nothing on the air: bursts of 14 other frequencies, the frequency left alone 400 ms between
const F = 14652000;
const bursts = (from, to) => {                     // the receiver starts between two clock times, grouped: [first ms, away from F, on F]
  const out = [];
  let last = -1000;
  for (const [t, f] of r.starts) {
    if (t < from || t >= to) continue;
    if (t - last >= 100) out.push([t, 0, 0]);      // a burst takes no time on the emulator's clock
    out[out.length - 1][f === F ? 2 : 1]++;
    last = t;
  }
  return out;
};
r.signal(0);
await r.wait(2000);
let t0 = await r.up();
await r.wait(4000);
let b = bursts(t0, t0 + 4000);
const gaps = x => x.slice(1).map((y, i) => y[0] - x[i][0]);
// a burst: 14 starts, one of them on F in the burst that has the middle column, and one more on F to come back
check(b.length >= 8 && b.length <= 10 && b.slice(1, -1).every(x => x[1] + x[2] === 15 && x[2] >= 1 && x[2] <= 2) && Math.min(...gaps(b)) >= 405,
      'quiet: a burst of 14 columns, then 400 ms on the frequency untouched, the tick after the burst not counted (' + b.length + ' bursts in 4 s, gaps '
      + gaps(b).join(',') + '; before: 8 columns every 100 ms)');
const own = b.reduce((n, x) => n + x[2], 0);
check(own <= 14, 'and the receiver started on the frequency itself ' + own + ' times in 4 s (before: about 45)');

// a squelch slow to open after each start. Level 62 is 1 dB over the emulator's noise: under SPEC_OVER, so only the
// 400 ms listen can let it open. Before, the receiver was started again every 100 ms and this never opened.
r.sqdelay(250);
r.signal(F, 62);
await r.wait(1000);
s = await r.shot('slow_dwell');
check(count(s, RX, 24, 56) > 100, 'a squelch 250 ms slow, the signal 1 dB over the noise: open within 1 s (the listen between bursts)');
r.signal(0);
await r.wait(2500);
// slower than the listen: only the wait on the frequency's own level can let it open
r.sqdelay(700);
r.signal(F);
await r.wait(1500);
s = await r.shot('slow_gate');
check(count(s, RX, 24, 56) > 100, 'a squelch 700 ms slow, a strong signal: open within 1.5 s (no burst while its level is up)');
r.signal(0);
await r.wait(2500);
// a carrier the squelch never opens for: the sweep waits once, then goes on with that level as the floor
r.sqdelay(1000000);
r.signal(F);
t0 = await r.up();
await r.wait(5000);
b = bursts(t0, t0 + 5000);
s = await r.shot('never');
const held = b.length ? Math.max(b[0][0] - t0, ...gaps(b)) : 0, later = b.length > 3 ? Math.max(...gaps(b.slice(2))) : 9999;
check(count(s, RX, 24, 56) === 0 && b.length >= 7 && held >= 1000 && held < 1900 && later < 500,
      'a carrier that never opens: the sweep waits once (' + held + ' ms), then runs as before (' + b.length + ' bursts in 5 s, gaps '
      + gaps(b).join(',') + ')');
r.sqdelay(0);
r.signal(0);
await r.wait(1500);
r.signal(0);
await r.key('#', 900);                             // scan
await r.wait(3000);
s = await r.shot('scan');
const mark = Array.from({ length: 42 }, (_, i) => px(s, 2 + 3 * i, FLOOR) === ACCENT).indexOf(true);
check(mark === 41 && px(s, 124, FLOOR) === 0 && px(s, 125, 110) === TEXT && px(s, 125, 109) === 0,
      'scanning: the scan map, where the scan is in blue at the right edge, 2 px wide, a white arrow under it: ' + mark);
check(await r.freq() !== 146.52, 'and it is scanning: ' + await r.freq());
await r.key('EXIT');
await r.wait(600);
check(await r.set('WATCH MODE', 1) === 'SINGLE VFO', 'SINGLE VFO');
await r.key('EXIT'); await r.key('EXIT');
await r.wait(600);
s = await r.shot('single');
check(lit(s, FLOOR) === 0 && px(s, 2, 84) !== 0, 'SINGLE VFO: the RX/TX/STEP rows again');

r.end();
console.log(bad ? `scope_emu: ${bad} failed` : 'scope_emu: all passed');
process.exit(bad ? 1 : 0);
