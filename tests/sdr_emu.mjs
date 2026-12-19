// The SDR app (UV-5R-Mini-Apps/sdr, personal build) in the emulator: built as the Apps page builds it, put on the shelf,
// opened from a key; a signal in the band shows on the sweep, LIST has it, MENU listens there, LEVEL reads it, EXIT puts
// the VFO back. Screens in build/ui/sdr_*.png.   node tests/sdr_emu.mjs   (needs build/site/toolchain)
import { spawn, execFileSync } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { buildExtra, extImage } from './userbuild.mjs';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
class Emu extends LineLink {
  constructor(ext) {
    super();
    this.lcd = '';
    this.fmrx = [];
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--calib', '--lcd', '--fmplay', '--ext', ext], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (/OUTSIDE/.test(l)) check(false, l);
      else if (l.startsWith('#fmrx ')) this.fmrx.push(l.slice(6));
      else if (l.startsWith('#lcd ')) { const x = l.split(' ')[2]; if (x !== 'same') this.lcd = x; }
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
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 200); }
  async home() { for (let i = 0; i < 5 && !(await this.state()).includes('screen MAIN'); i++) await this.key('EXIT'); }
  async set(n, what) {
    for (const s of (await readConf(this)).sections) {
      const r = (await readSection(this, s.id)).find(x => x.name === n);
      if (!r) continue;
      const o = await readOptions(this, r), i = o.indexOf(what);
      if (i < 0) throw new Error(`${n} is not one of ${o.join(', ')}`);
      return (await putSetting(this, r.id, i)).value;
    }
  }
  async shot(name) {
    this.p.stdin.write('LCD\n');
    await this.idle(3);
    const hex = this.lcd;
    mkdirSync('build/ui', { recursive: true });
    const px = Buffer.alloc(128 * 128 * 3);
    for (let i = 0; i < 128 * 128; i++) {
      const c = parseInt(hex.substr(i * 4, 4), 16);
      px[i * 3] = (c >> 11) * 255 / 31; px[i * 3 + 1] = (c >> 5 & 63) * 255 / 63; px[i * 3 + 2] = (c & 31) * 255 / 31;
    }
    writeFileSync(`build/ui/sdr_${name}.ppm`, Buffer.concat([Buffer.from('P6\n128 128\n255\n'), px]));
    execFileSync(PYTHON, ['-c', `import sys; sys.path.insert(0, 'tests'); from ui_preview import ppm_to_png; ppm_to_png('build/ui/sdr_${name}.ppm', 'build/ui/sdr_${name}.png')`]);
    return hex;
  }
  signal(f) { this.p.stdin.write(`RX ${f}\n`); }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
const px = (s, x, y) => parseInt(s.substr((y * 128 + x) * 4, 4), 16);

const sdr = await buildExtra('sdr');
check(sdr && sdr.name === 'SDR', `SDR builds: ${sdr.size} bytes`);
const r = new Emu(extImage([sdr], 'build/tmp/sdr_ext.bin', null, true));   // with its two sectors of saved settings, as the Apps page puts it
await r.cmd('ping');
await r.wait(3000);
await r.home();
for (const s of (await readConf(r)).sections) {       // one side: dual watch off
  const row = (await readSection(r, s.id)).find(x => x.name === 'WATCH MODE');
  if (row) await putSetting(r, row.id, 1);
}
for (const c of '145500') await r.key(c);
await r.wait(1700);
const vfo = await r.freq();
check(vfo === 145.5, 'the VFO on 145.500: ' + vfo);
check(await r.set('= PRESS', 'SDR') === 'SDR', '= PRESS opens SDR');
await r.key('EQ');
await r.wait(400);
check((await r.state()).includes('screen APP app SDR'), 'SDR opens: ' + await r.state());
r.signal(14560000);                                   // a station 100 kHz up
await r.wait(2500);
let s = await r.shot('pan');
check(px(s, 64, 5) !== px(s, 64, 60), 'drawn: ' + px(s, 64, 5).toString(16));
// the signal's column: 100 kHz up is 8 columns of 12.5 kHz right of the middle (column 32 + 8 = 40, x 80)
let tall = 0, quiet = 0;
for (let y = 41; y < 77; y++) { tall += px(s, 80, y) !== px(s, 80, 41) ? 1 : 0; quiet += px(s, 20, y) !== px(s, 20, 41) ? 1 : 0; }
check(tall > quiet + 6, `the signal stands up on the spectrum (${tall} rows lit against ${quiet} on a quiet column)`);
await r.key('AB');                                   // LIST
await r.wait(1200);
await r.shot('list');
s = await r.state();
await r.key('MENU');                                  // listen to the first in the list
await r.wait(800);
const heard = await r.freq();
check(Math.abs(heard - 145.6) < 0.0013, 'MENU in LIST listens to the signal, where it is: ' + heard);
await r.shot('listen');
await r.key('AB');
await r.key('AB');                                   // PAN -> LIST -> LEVEL
await r.wait(1500);
await r.shot('level');
check((await r.state()).includes('app SDR'), 'LEVEL: still in SDR');
await r.key('AB');                                    // LEVEL -> PAN (EXIT would leave)
await r.key('2');                                     // zoom in
await r.wait(1500);
s = await r.shot('zoom');
let before = 0;
for (let y = 81; y < 112; y++) before += px(s, 64, y) !== px(s, 20, y) ? 1 : 0;
await r.key('8');                                     // zoom out one: the picture is rescaled, not wiped
s = await r.shot('zoomout');
let kept = 0;
for (let y = 81; y < 112; y++) kept += px(s, 64, y) !== px(s, 20, y) ? 1 : 0;
check(before > 4 && kept >= before - 2, `zooming keeps the waterfall: the signal's ${before} rows, ${kept} just after zooming out`);
for (let i = 0; i < 5; i++) await r.key('8');       // on out to 6.4 MHz
await r.wait(2500);
await r.shot('wide');
await r.key('6');                                     // pan a quarter up: what was measured slides over
await r.wait(300);
await r.shot('pan6');
await r.key('EQ');                                    // type 145.50000: the band moves there
for (const c of '14550000') await r.key(c);
await r.wait(500);
check((await r.state()).includes('app SDR'), 'typed a frequency, still in SDR');
for (let i = 0; i < 6; i++) await r.key('2');       // zoom back in about it
r.p.stdin.write('NOISE 1\n');                        // static, as a radio has it: the picture for the card
await r.wait(4000);
const card = await r.shot('card');
let lit = 0;
for (let y = 81; y < 112; y++) lit += px(card, 80, y) !== px(card, 20, y) ? 1 : 0;
check(lit > 10, 'after typing and zooming, the signal is in the waterfall at 145.600: ' + lit);
r.p.stdin.write('NOISE 0\n');

// the additions: the tone, the channel ticks, skips, AUTO, bands, auto squelch, hold, all on the F (#) key
const rgb = c => [(c >> 11) * 255 / 31, (c >> 5 & 63) * 255 / 63, (c & 31) * 255 / 31];
const count = (h, x0, x1, y0, y1, is) => { let n = 0; for (let y = y0; y <= y1; y++) for (let x = x0; x <= x1; x++) n += is(rgb(px(h, x, y))) ? 1 : 0; return n; };
const yellow = ([R, G, B]) => R > 180 && G > 140 && B < 110, green = ([R, G, B]) => G > 150 && R < 140 && B < 140;
const red = ([R, G, B]) => R > 180 && G < 110 && B < 110, blue = ([R, G, B]) => B > 150 && R < 150;
await r.wait(1500);                                   // the static gone from the sweep
r.p.stdin.write('CSS C 1000\n');                     // the station sends 100.0 Hz
await r.key('9');                                     // the cursor to it
await r.key('MENU');                                  // and listen
await r.wait(1500);
s = await r.shot('tone');
check(count(s, 20, 70, 32, 38, yellow) > 20, 'the tone shows in a yellow pill while listening: ' + count(s, 20, 70, 32, 38, yellow));
await r.key('VM');                                    // saved, with its tone
await r.wait(300);
await r.shot('saved');
await r.key('MENU');                                  // back to the sweep
for (let i = 0; i < 4; i++) await r.key('DOWN');   // the cursor off it, so its tick shows
await r.wait(800);
s = await r.shot('tick');
check(blue(rgb(px(s, 84, 78))) && blue(rgb(px(s, 85, 79))), 'the saved channel is a blue tick under its column: ' + px(s, 84, 78).toString(16));
await r.key('#');
s = await r.shot('fkey');
check(count(s, 60, 100, 1, 9, yellow) > 10, 'F waits: a yellow F in the top bar');
await r.key('#');                                     // pressed again: not
for (let i = 0; i < 4; i++) await r.key('UP');     // the cursor back on the signal
await r.key('#');
await r.key('3');                                     // F 3: skip it
await r.wait(800);
s = await r.shot('skip');
check(red(rgb(px(s, 84, 78))), 'skipped: a red tick: ' + px(s, 84, 78).toString(16));
await r.key('3');                                     // AUTO on
await r.wait(2500);
s = await r.shot('auto_skip');
check(count(s, 90, 126, 1, 9, blue) > 20 && !count(s, 90, 126, 1, 9, green), 'AUTO passes the skipped signal by: still SWEEP');
await r.key('#');
await r.key('0');                                     // F 0: skips cleared
await r.wait(2500);
s = await r.shot('auto');
check(count(s, 100, 126, 1, 9, green) > 10 || (await r.freq()) === 145.6, 'skips cleared, AUTO takes the signal: ' + await r.freq());
await r.key('3');                                     // AUTO off
for (let i = 0; i < 3; i++) await r.key('AB');     // round the views to PAN: the listening ends
await r.wait(1500);
await r.key('*');                                     // auto squelch
await r.wait(300);
await r.shot('autosq');
await r.key('#');
await r.key('1');                                     // F 1: hold
await r.wait(300);
s = await r.shot('hold');
check(count(s, 90, 126, 1, 9, yellow) > 20, 'HOLD: the sweep stopped, a yellow pill');
await r.key('#');
await r.key('1');
await r.key('#');
await r.key('6');                                     // F 6: the next band, 70 cm
await r.key('#');
await r.key('6');                                     // and AIR
await r.wait(2500);
await r.shot('band');
check((await r.state()).includes('app SDR'), 'bands: still in SDR');
// WFM (1.6): the broadcast band, heard through the FM receiver; MENU again stops it
for (let i = 0; i < 4; i++) { await r.key('#'); await r.key('6'); }   // AIR -> MARINE, WEATHER, FRS, FM BCAST
await r.wait(1500);
await r.key('MENU');
await r.wait(1200);
s = await r.shot('wfm');
check(r.fmrx.includes('open 98000'), 'FM BCAST, MENU: the FM receiver plays 98.0 MHz: ' + r.fmrx.join(', '));
await r.key('UP');                                    // the cursor up a column while listening: the FM receiver tunes there
await r.wait(800);
check(r.fmrx.some(x => x.startsWith('tune ')), 'moved while listening: the FM receiver tunes: ' + r.fmrx.join(', '));
await r.key('MENU');
await r.wait(800);
check(r.fmrx.at(-1) === 'close', 'MENU again: the FM receiver closed, the sweep on: ' + r.fmrx.join(', '));
r.p.stdin.write('CSS 0\n');
await r.key('EXIT');
await r.wait(500);
check((await r.state()).includes('screen MAIN'), 'EXIT leaves: ' + await r.state());
check(await r.freq() === vfo, 'the VFO is put back: ' + await r.freq());
for (const c of '146520') await r.key(c);         // the radio somewhere else: SDR opens there
await r.wait(1700);
await r.key('EQ');
await r.wait(800);
await r.key('MENU');                                  // listen at the cursor
await r.wait(500);
check(await r.freq() === 146.52, 'SDR opens on the radio\'s frequency, the cursor on it: ' + await r.freq());
await r.key('MENU');                                  // the listening off
// The emulator's signal is on one frequency only, so a station off the columns' grid is never seen here, and the
// flat-topped signal of a radio close by cannot be made: tests/sdr_refine_host.py checks those. Here: AUTO's close
// look lands on the station, not beside it.
for (let i = 0; i < 6; i++) await r.key('2');       // the zoom was kept from the air band (312.5 kHz columns): in to 12.5 kHz
r.signal(14654500);                                   // 146.545, two columns up
await r.key('3');                                     // AUTO
await r.wait(3000);
const af = await r.freq();
check(Math.abs(af - 146.545) < 0.0013, 'AUTO tunes to the station: ' + af);
await r.key('3');                                     // AUTO off
await r.key('MENU');                                  // and the listening
r.signal(0);
await r.key('AB');                                    // LIST
await r.key('EXIT');                                  // one EXIT leaves, from any view
await r.wait(500);
check((await r.state()).includes('screen MAIN'), 'EXIT leaves from LIST at once: ' + await r.state());
await r.key('EQ');
await r.wait(1500);
s = await r.shot('reopen');                           // "SDR LIST": the view's name runs past x 44, "PAN" stops at 43
check(count(s, 44, 49, 2, 9, ([R, G, B]) => R > 90 && G > 90 && B > 90) > 3, 'SDR opens again in LIST, the view it was left in');
await r.key('EXIT');
await r.wait(500);
r.signal(0);
r.end();
console.log(bad ? bad + ' FAILED' : 'sdr_emu: all passed');
