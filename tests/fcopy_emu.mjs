// FREQ COPY in the built image in the emulator: F then 4 opens the COPY screen on the VFO's band, SEEKING until the
// frequency counter reads something (boot_chain.py's COUNT line, read while REG_32 = 0x4245), then the tone (CSS), then
// listening; MENU saves to the VFO, EXIT leaves with the VFO as it was. The screens are written to build/ui/fcopy_*.hex.
//   node tests/fcopy_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, putSetting, readOptions } from '../web/lib/settings.js';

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
    writeFileSync(`build/ui/fcopy_${name}.hex`, this.last);
    return this.last;
  }
  line(l) { this.p.stdin.write(l + '\n'); }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
const px = (s, x, y) => parseInt(s.substr((y * 128 + x) * 4, 4), 16);
const count = (s, c, y0, y1) => { let n = 0; for (let y = y0; y < y1; y++) for (let x = 0; x < 128; x++) n += px(s, x, y) === c; return n; };
const RX = 0x06EA, WARN = 0xFE40, DIM = 0x94D4, FAINT = 0x2987, TEXT = 0xFFFF, ACCENT = 0x2C1F;   // the default theme
const STATE_Y = 107, TONE_Y = 90, STEP_Y = 15, FREQ_Y = 42;       // ui/screen_copy.c: STAT_Y, TP_Y + 11, STEP_Y, FREQ_Y

const r = new Emu();
const freq = async () => parseFloat(await r.get('FREQUENCY')).toFixed(3);   // the selected side's (the state line's is where the receiver is: dual watch looks at B)
await r.state();
await r.wait(3000);
for (let i = 0; i < 4 && await r.screen() !== 'MAIN'; i++) await r.key('EXIT');
for (const c of '145520') await r.key(c);
await r.wait(1700);                    // the typed frequency is taken after a pause
const rx0 = await r.get('RX TONE');
check(await freq() === '145.520', `the VFO on 145.520 (${await freq()})`);

// F then 4: SEEKING, nothing counted yet
await r.key('#'); await r.key('4');
await r.wait(1500);
let s = await r.shot('seek');
check(await r.screen() === 'TSCAN', 'F then 4: the COPY screen');
check(count(s, DIM, FREQ_Y, FREQ_Y + 24) > 100 && count(s, TEXT, FREQ_Y, FREQ_Y + 24) === 0, 'SEEKING, no frequency');
check(count(s, TEXT, STATE_Y, STATE_Y + 8) > 60, 'KEY A RADIO UP CLOSE');

// a radio keyed close on 146.52013 with 88.5 Hz: found, rounded to 146.52000, the tone, listening
r.line('RX 1');
r.line('CSS C 885');
r.line('COUNT 14652013');
await r.wait(3500);
s = await r.shot('found');
check(count(s, TEXT, FREQ_Y, FREQ_Y + 24) > 150, 'the frequency large');
check(count(s, WARN, TONE_Y, TONE_Y + 16) > 100, 'the tone in large yellow text');
check(count(s, RX, STEP_Y - 2, STEP_Y + 12) > 500 && count(s, RX, STATE_Y, STATE_Y + 8) > 40, 'FREQ and TONE done, COPIED');
check(await r.get('RX TONE') === rx0 && await freq() === '145.520', 'nothing saved yet');

// MENU: SAVE TO VFO A, MENU again saves; EXIT to the main screen there
await r.key('MENU');
s = await r.shot('pick');
check(count(s, ACCENT, TONE_Y, TONE_Y + 16) > 100, 'MENU: SAVE TO, the place in blue');
await r.key('MENU');
s = await r.shot('saved');
check(count(s, RX, STATE_Y, STATE_Y + 8) > 40, 'SAVED TO VFO A');
check(await freq() === '146.520', `saved: the VFO on 146.520 at once (${await freq()})`);
r.line('COUNT 0');
r.line('RX 0');
await r.key('EXIT');
check(await r.screen() === 'MAIN', 'EXIT: the main screen');
check(await freq() === '146.520' && await r.get('RX TONE') === '88.5' && await r.get('TX TONE') === '88.5',
      `the VFO: 146.520, 88.5 both ways (${await freq()}, ${await r.get('RX TONE')}, ${await r.get('TX TONE')})`);

// again on UHF with no tone, EXIT without saving: the VFO as it was
await r.key('#'); await r.key('4');
const tag = sh => { let t = ''; for (let y = 30; y < 39; y++) for (let x = 100; x < 128; x++) t += px(sh, x, y) + ','; return t; };
const b0 = tag(await r.shot('band_vhf'));
await r.key('#');
const b1 = tag(await r.shot('band_350'));
await r.key('#');                      // VHF -> 350 -> UHF
const b2 = tag(await r.shot('band_uhf'));
check(b0 !== b1 && b1 !== b2 && b0 !== b2 && await r.screen() === 'TSCAN', '# steps the band: three different tags, not F');
r.line('CSS 0');
r.line('RX 1');
r.line('COUNT 46256250');
await r.wait(5000);
s = await r.shot('none');
check(count(s, TEXT, FREQ_Y, FREQ_Y + 24) > 150 && count(s, DIM, TONE_Y, TONE_Y + 16) > 40, '462.56250 found, NONE');
r.line('COUNT 0');
r.line('RX 0');
await r.key('EXIT');
check(await r.screen() === 'MAIN' && await freq() === '146.520', `EXIT without saving: the VFO as it was (${await freq()})`);

// BUTTON MAP has the built-in FREQ COPY: A/B held opens it
{
  const row = await r.row('A/B HOLD');
  const got = await putSetting(r, row.id, (await readOptions(r, row)).indexOf('FREQ COPY'));
  check(got.value === 'FREQ COPY', 'BUTTON MAP: FREQ COPY is a choice (' + got.value + ')');
  await r.key('AB', 900);
  check(await r.screen() === 'TSCAN', 'A/B held: FREQ COPY');
  await r.key('EXIT');
  check(await r.screen() === 'MAIN', 'EXIT: back');
}

r.end();
console.log(bad ? `fcopy_emu: ${bad} FAILED` : 'fcopy_emu: all passed');
process.exit(bad ? 1 : 0);
