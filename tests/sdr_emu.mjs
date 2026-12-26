// SDR (src/app/sdr.c, built in since 2026-12-23) in the emulator, with an app area where it keeps its settings:
// opened from a key; a signal in the band shows on the sweep, LIST has it, MENU listens there, LEVEL reads it, EXIT puts
// the VFO back. Then what the audit of 1.6 found and 1.7 put right, a check each where the emulator can show it (the
// emulator's SKIRT, SIG, CLOSE, BK and FMFAIL are for these). Then what 1.8 added, a check each where the emulator can
// show it (DRAWS counts what is drawn; the top bar and LIST changed place in 1.8, so the older checks look where
// those are now, and BACKLIGHT is ALWAYS for them: 1.8 rests when the backlight's time is up). Last, what the review
// of 1.8 found (FLOOR moves the band's noise). Screens in build/ui/sdr_*.png.
//   node tests/sdr_emu.mjs
import { spawn, execFileSync } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { extImage } from './userbuild.mjs';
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
      else if (l.startsWith('#bk ')) this.bk = l.split(' ')[2];
      else if (l.startsWith('#close ')) this.close = Number(l.split(' ')[1]);
      else if (l.startsWith('#draws ')) this.nd = Number(l.split(' ')[1]);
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
  say(line) { this.p.stdin.write(line + '\n'); }
  async reg(n) {                                      // what was last written to a BK4819 register, hex
    this.bk = null;
    this.say('BK ' + n.toString(16));
    for (let i = 0; i < 20 && this.bk === null; i++) await this.idle(1);
    return this.bk;
  }
  async closeLooks() {                                // level reads 2.5 kHz off the signal since last asked: a close look's
    this.close = null;
    this.say('CLOSE');
    for (let i = 0; i < 20 && this.close === null; i++) await this.idle(1);
    return this.close;
  }
  async draws() {                                     // rectangles and windows drawn since last asked
    this.nd = null;
    this.say('DRAWS');
    for (let i = 0; i < 20 && this.nd === null; i++) await this.idle(1);
    return this.nd;
  }
  async opt(n) {                                      // a setting's value
    for (const s of (await readConf(this)).sections) {
      const r = (await readSection(this, s.id)).find(x => x.name === n);
      if (r) return r.value;
    }
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
const px = (s, x, y) => parseInt(s.substr((y * 128 + x) * 4, 4), 16);

const r = new Emu(extImage([], 'build/tmp/sdr_ext.bin'));   // no apps there; SDR's two sectors of saved settings are the last ones
await r.cmd('ping');
await r.wait(3000);
await r.home();
for (const s of (await readConf(r)).sections) {       // one side: dual watch off
  for (const row of await readSection(r, s.id))
    if (row.name === 'VIEW' || row.name === 'DUAL WATCH') await putSetting(r, row.id, row.name === 'VIEW' ? 1 : 0);
}
await r.set('BACKLIGHT', 'ALWAYS');                   // (1.8 rests once the backlight's time is up: its own check, below)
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
check(count(s, 1, 9, 1, 9, yellow) > 10, 'F waits: a yellow F in the top bar');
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
check(count(s, 40, 99, 1, 9, blue) > 20 && !count(s, 40, 99, 1, 9, green), 'AUTO passes the skipped signal by: still SWEEP');
await r.key('#');
await r.key('0');                                     // F 0: skips cleared
await r.wait(2500);
s = await r.shot('auto');
check(count(s, 40, 99, 1, 9, green) > 10 || (await r.freq()) === 145.6, 'skips cleared, AUTO takes the signal: ' + await r.freq());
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
check(count(s, 40, 99, 1, 9, yellow) > 20, 'HOLD: the sweep stopped, a yellow pill');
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
s = await r.shot('reopen');                           // "LIST" stops before x 36 ("SDR" has no room beside the badge), "SDR PAN" goes on to 51
check(count(s, 12, 34, 2, 9, ([R, G, B]) => R > 90 && G > 90 && B > 90) > 10 && count(s, 37, 51, 2, 9, ([R, G, B]) => R > 90 && G > 90 && B > 90) === 0, 'SDR opens again in LIST, the view it was left in');

// ---- 1.7: what the audit of 1.6 found. Each check fails on 1.6.
const BG = h => px(h, 0, 12);                         // the background: left of the frequency, clear of CALL
const accent = ([R, G, B]) => B > 200 && R < 100;     // SWEEP's pill; LISTEN's gray is a little blue too
const pill = h => count(h, 40, 99, 1, 9, accent) > 20 ? 'SWEEP' : count(h, 40, 99, 1, 9, green) > 10 ? 'RX' : count(h, 40, 90, 1, 9, yellow) > 20 ? 'HOLD' : 'LISTEN';   // LISTEN and IDLE are gray
const curCols = h => {                                // the columns drawn as the cursor's: their top row is not the others' color
  const row = [], n = {};
  for (let i = 0; i < 64; i++) { row.push(px(h, 2 * i, 41)); n[row[i]] = (n[row[i]] || 0) + 1; }
  const most = +Object.keys(n).sort((a, b) => n[b] - n[a])[0];
  return row.map((c, i) => c !== most ? i : -1).filter(i => i >= 0).join(',');
};
const tag = h => { let o = ''; for (let y = 31; y < 40; y++) for (let x = 2; x < 24; x++) o += px(h, x, y) === BG(h) ? '.' : '#'; return o; };   // the mode's pill
const ink = (h, y0, y1) => count(h, 4, 60, y0, y1, c => true) - (() => { let n = 0; for (let y = y0; y <= y1; y++) for (let x = 4; x <= 60; x++) n += px(h, x, y) === BG(h) ? 1 : 0; return n; })();
const near = (a, b) => Math.abs(a - b) < 0.0013;
const toSweep = async () => { if (pill(await r.shot('t')) !== 'SWEEP') { await r.key('MENU'); await r.wait(400); } };   // in PAN
const band = async (k, n = 1) => { for (let i = 0; i < n; i++) { await r.key('#'); await r.key(k); } };
const type = async t => { await r.key('EQ'); for (const c of t) await r.key(c); };

await r.key('AB');
await r.key('AB');                                    // LIST -> LEVEL -> PAN
await r.wait(1500);
r.signal(14654500);                                   // 146.545, two columns up
await r.wait(1500);
await r.key('MENU');                                  // listen at the cursor, column 32
await r.wait(500);
await r.key('UP');                                    // tune up: two channels on the VFO's 12.5 kHz raster (1.8) from
await r.key('UP');                                    // 146.520 are 146.5375, in the next column
await r.wait(600);
s = await r.shot('cursor_tune');
check(curCols(s) === '33' && near(await r.freq(), 146.5375), `UP while listening: the cursor's column goes with the frequency (column ${curCols(s)}, ${await r.freq()})`);
await r.key('MENU');
await r.wait(400);
await r.key('3');                                     // AUTO: it takes 146.545, column 34
await r.wait(3000);
s = await r.shot('cursor_auto');
check(curCols(s) === '34' && pill(s) !== 'SWEEP', `AUTO takes a signal: the cursor's column is on it (column ${curCols(s)})`);
await r.key('AB');                                    // LIST, the AUTO listen going on
await r.wait(600);
await r.key('MENU');                                  // its row chosen by hand
await r.wait(600);
r.signal(0);                                          // and it goes quiet
await r.wait(3500);
s = await r.shot('list_menu_quiet');
check(pill(s) !== 'SWEEP', 'MENU on a LIST row during an AUTO listen: the listening is the user\'s, kept when it goes quiet: ' + pill(s));
r.signal(14654500);
await r.wait(800);
if (pill(await r.shot('t')) === 'SWEEP') await r.wait(1500);   // 1.6: AUTO takes it again first
await r.key('MENU');                                  // stop: AUTO must not take it again at once
await r.wait(3000);
s = await r.shot('menu_passby');
check(pill(s) === 'SWEEP', 'MENU stops an AUTO listen, and AUTO passes that signal by for a while: ' + pill(s));
await r.key('3');                                     // AUTO off
await r.wait(300);
await toSweep();
await r.key('MENU');                                  // listen on it (the cursor is on its column)
await r.wait(900);
await r.key('VM');
await r.wait(400);
let s1 = await r.shot('save_once');
await r.key('VM');                                    // again: not a second channel
await r.wait(400);
s = await r.shot('save_twice');
check(count(s1, 0, 127, 117, 125, green) > 20 && count(s, 0, 127, 117, 125, yellow) > 20 && !count(s, 0, 127, 117, 125, green),
  'V/M twice on one frequency: saved once, then ALREADY A CHANNEL in yellow');
await r.key('MENU');
await r.wait(400);
await r.key('5');                                     // the cursor's frequency to the middle
await r.wait(400);
await band('1');                                      // HOLD
await r.wait(300);
await r.key('5');                                     // centered already: nothing to do
await r.wait(400);
s = await r.shot('hold_5');
check(pill(s) === 'HOLD', 'key 5 with the cursor centered already: HOLD stays: ' + pill(s));
if (pill(s) === 'HOLD') await band('1');
await r.wait(400);
s1 = await r.shot('f_before');
await r.key('#');
await r.key('DOWN', 1500);                            // F DOWN held: the squelch steps down all the while
await r.wait(300);
s = await r.shot('f_held');
check(curCols(s) === curCols(s1), `F then DOWN held: the squelch goes on down, the cursor stays (column ${curCols(s1)}, then ${curCols(s)})`);
await r.key('#');
await r.key('UP', 1500);                              // and up again
await r.wait(300);
await r.key('*');                                     // auto squelch: where it was
await r.wait(600);
for (let i = 0; i < 4; i++) await r.key('8');       // out to 100 kHz columns, two looks each: the low edge and 50 kHz up
await r.wait(500);
r.signal(14669500);                                   // 146.695: 50 kHz up in the column right of the cursor (146.645)
await r.wait(3500);
await r.key('9');                                     // the cursor to that column
await r.wait(300);
await r.key('MENU');
await r.wait(900);
let f = await r.freq();
check(near(f, 146.695), 'MENU on a wide column listens to the signal in it, not to the column\'s low edge: ' + f);
await r.key('MENU');
await r.wait(500);
await toSweep();
await r.key('AB');                                    // LIST: MENU there looked closely in 1.6 too
await r.wait(1500);
await r.key('MENU');
await r.wait(900);
await r.key('2');                                     // zoom in while listening
await r.wait(500);
await r.key('MENU');                                  // off
await r.wait(400);
await r.key('MENU');                                  // and on, at the cursor
await r.wait(900);
f = await r.freq();
check(near(f, 146.695), 'zooming while listening is about the frequency heard: MENU off and on is still on it: ' + f);
await r.key('AB');
await r.key('AB');                                    // LEVEL
await r.wait(800);
await type('14660000');
await r.wait(1200);
f = await r.freq();
s = await r.shot('level_typed');
check(near(f, 146.6) && pill(s) !== 'SWEEP', `LEVEL: a typed frequency is listened to (${f}, ${pill(s)})`);
await r.key('MENU');                                  // (1.6: listening again)
await r.wait(500);
await r.key('9');                                     // no signal that way
await r.wait(1200);
s = await r.shot('level_9');
check(pill(s) !== 'SWEEP', 'LEVEL: 9 with no signal that way keeps listening: ' + pill(s));
await r.key('AB');                                    // PAN
await r.wait(300);
await toSweep();
await band('4');
await band('6');                                      // FM BCAST again
await r.wait(1500);
r.fmrx.length = 0;
await r.key('MENU');
await r.wait(1500);
s = await r.shot('wfm_rx');
check(r.fmrx.includes('open 98000') && pill(s) === 'RX', 'WFM: the bar says RX by the FM receiver\'s level: ' + pill(s));
await r.key('0');                                     // the mode: out of WFM
await r.wait(700);
check(r.fmrx.at(-1) === 'close' && near(await r.freq(), 98), 'key 0 in the broadcast band leaves WFM, for AM on the BK4819: ' + r.fmrx.join(', '));
await r.key('0');                                     // USB
await r.key('0');                                     // and WFM again
await r.wait(700);
check(r.fmrx.at(-1).startsWith('open'), 'and comes round to WFM: ' + r.fmrx.join(', '));
await r.key('MENU');
await r.wait(500);
await toSweep();
await type('14652000');                               // out of the FM receiver's range
await r.wait(800);
await r.key('MENU');
await r.wait(800);
s = await r.shot('mode_fm');
check(px(s, 10, 31) !== BG(s) && px(s, 23, 31) === BG(s), 'outside the FM receiver\'s range the tag is FM, two letters, not WFM');
await r.key('MENU');
await r.wait(400);
await band('4');
await band('6');                                      // FM BCAST
await r.wait(1200);
r.say('FMFAIL 1');                                    // an FM receiver that does not start
await r.idle(3);
await r.key('MENU');
await r.wait(1000);
f = await r.freq();
s = await r.shot('fm_fallback');
check(near(f, 98) && pill(s) !== 'SWEEP', `the FM receiver does not start: wide FM on the BK4819 instead (${f}, ${pill(s)})`);
await toSweep();
r.say('FMFAIL 0');
await band('4', 4);                                   // AIR: AM
await r.wait(1200);
const tagAM = tag(await r.shot('air'));
await r.key('0');                                     // USB
await r.key('MENU');
await r.wait(600);
await r.key('MENU');
await r.wait(400);
const r43 = await r.reg(0x43);
check(r43 === '3028', 'after a USB listen the sweep\'s filter is the wide one again: REG_43 ' + r43);
await toSweep();
await type('01800000');                               // 18 MHz, the radio's low end: the band cannot be centered there
await r.wait(800);
await r.key('MENU');
await r.wait(800);
f = await r.freq();
check(near(f, 18), 'a typed frequency at the radio\'s low end: the cursor is on it: ' + f);
await r.key('MENU');
await r.wait(300);
await r.key('EXIT');
await r.wait(500);
for (const c of '118300') await r.key(c);         // an airband VFO, its modulation automatic
await r.wait(1700);
await r.key('EQ');
await r.wait(1200);
s = await r.shot('air_auto');
check(near(await r.freq(), 118.3) && tag(s) === tagAM, 'an airband VFO on automatic modulation opens in AM');
await r.key('EXIT');
await r.wait(500);
r.signal(0);                                          // (on 146.695 still: the wide columns' moved looks would find and list it)
for (const c of '146520') await r.key(c);
await r.wait(1700);
await r.key('EQ');
await r.wait(1000);
for (let i = 0; i < 6; i++) await r.key('2');       // in to 12.5 kHz columns
r.signal(14654500);
r.say('SKIRT 3000 140');                              // a strong signal's skirts: 30 kHz either side reads -90 dBm
await r.wait(2500);
await r.key('UP');
await r.key('UP');                                    // the cursor on it
await r.key('MENU');
await r.wait(900);
await band('3');                                      // F 3: skipped
await r.wait(500);
await r.key('3');                                     // AUTO
await r.wait(3000);
s = await r.shot('skirt_skip');
check(pill(s) === 'SWEEP', 'AUTO passes a skipped signal by, though its skirts stand in the columns beside it: ' + pill(s));
await r.closeLooks();
await r.wait(4000);                                   // some 15 sweeps
const looked = await r.closeLooks();
check(looked <= 24, `and does not look closely at those skirts again every sweep (${looked} looks beside the signal in 4 s)`);
await r.key('3');
await band('0');                                      // skips cleared
await r.wait(300);
await toSweep();
r.say('SKIRT 3000 180 3');                            // a flat top, five columns wide, with 1.5 dB of jitter
await r.wait(3000);
await r.key('AB');                                    // LIST
await r.wait(800);
s = await r.shot('one_row');
check(ink(s, 42, 57) > 20 && ink(s, 60, 75) === 0, `a flat-topped signal takes one LIST row (ink in row 1: ${ink(s, 42, 57)}, row 2: ${ink(s, 60, 75)})`);
await r.key('AB');
await r.key('AB');                                    // PAN
await r.wait(500);
await toSweep();
r.say('SKIRT 0');
await r.key('8');                                     // 25 kHz columns: wider than one look hears
await r.wait(300);
await r.key('EXIT');
await r.wait(500);
r.signal(14658250);                                   // 146.5825: half way up a column
await r.key('EQ');
await r.wait(2500);
await r.key('AB');                                    // LIST
await r.wait(600);
s = await r.shot('rotate');
check(ink(s, 42, 57) > 20, 'a signal between the looks of 25 kHz columns is seen within a few sweeps, and listed: ' + ink(s, 42, 57));
await r.key('AB');
await r.key('AB');                                    // left in PAN
await r.wait(300);
await toSweep();
r.signal(14652000);                                   // a strong station on the middle column,
r.say('SIG 14657000 150 600');                        // and a weaker one two columns up (146.570, -85 dBm, heard 6 kHz either side)
await r.wait(2500);
await type('14657000');                               // the cursor on the weaker one's column
await r.wait(800);
await r.key('MENU');
await r.wait(900);
f = await r.freq();
check(near(f, 146.57), 'wide columns: MENU listens to the signal under the cursor, not to a stronger one 50 kHz off: ' + f);
await r.key('MENU');
await r.wait(400);
await toSweep();
r.signal(0);
r.say('SIG 0');                                       // both gone: LIST keeps them, with the frequency the close look found
await r.wait(2500);
const rows = [];
for (const down of [0, 1]) {
  await r.key('AB');                                  // LIST
  await r.wait(600);
  if (down) await r.key('DOWN');
  else await r.shot('list_wide');
  await r.key('MENU');                                // listens to the row, in PAN
  await r.wait(800);
  rows.push((await r.freq()).toFixed(5));
  await r.key('MENU');
  await r.wait(400);
  await toSweep();
}
check(rows.sort().join(' ') === '146.52000 146.57000', 'wide columns: LIST\'s rows are on the signals, not on the look that saw them last: ' + rows.join(' '));
r.signal(14652000);
r.say('SIG 14657000 150 600');
await r.wait(2500);
await type('14652000');
await r.wait(800);
await r.key('MENU');                                  // the strong one heard,
await r.wait(800);
await band('3');                                      // skipped,
await r.wait(500);
await r.key('3');                                     // and AUTO on: the weaker one is taken
await r.wait(5000);
f = await r.freq();
s = await r.shot('auto_weak');
check(near(f, 146.57) && pill(s) !== 'SWEEP', `wide columns: AUTO takes the weaker signal while the strong one beside it is skipped (${f}, ${pill(s)})`);
r.say('SIG 0');                                       // it ends: 1.5 s of quiet and the sweep goes on,
let ended = 0, swept = 0;
for (; ended < 15 && pill(await r.shot('t')) !== 'SWEEP'; ended++) await r.wait(300);
for (let i = 0; i < 8; i++) {                       // and stays on: the column's held reading is not taken for a signal
  await r.wait(300);
  swept += pill(await r.shot('t')) === 'SWEEP' ? 1 : 0;
}
check(ended < 15 && swept === 8, `wide columns: after an AUTO listen ends the sweep goes on, the dead column is not listened to (${swept} of 8 looks at the bar say SWEEP)`);
await r.key('3');                                     // AUTO off
await band('0');                                      // skips cleared
await r.wait(300);
await toSweep();
await r.key('EXIT');
await r.wait(500);
check((await r.state()).includes('screen MAIN') && near(await r.freq(), 146.52), 'EXIT leaves, the VFO put back: ' + await r.state());
r.signal(0);

// ---- 1.8: what was added. On 1.7 (run with its sdr.c) 23 of these 27 fail; "CALL goes", the two counts of what is
// drawn and "# arms F" pass there too (1.7 leaves the app at the PTT check, so what comes after it looks at the main
// screen).
const inkAt = (h, x0, x1, y0, y1) => { let n = 0; for (let y = y0; y <= y1; y++) for (let x = x0; x <= x1; x++) n += px(h, x, y) !== BG(h) ? 1 : 0; return n; };
const diff = (a, b, x0, x1, y0, y1) => { let n = 0; for (let y = y0; y <= y1; y++) for (let x = x0; x <= x1; x++) n += px(a, x, y) !== px(b, x, y) ? 1 : 0; return n; };
const tallAt = (h, x) => { let n = 0; for (let y = 41; y < 77; y++) n += px(h, x, y) !== px(h, x, 41) ? 1 : 0; return n; };
const bright = ([R, G, B]) => R > 90 && G > 90 && B > 90;
let nd;
// BUTTON MAP's shortcuts, and the rest when the backlight's time is up
await r.set('BACKLIGHT', '5S');
let cut = '';
try { cut = await r.set('= PRESS', 'SDR LIST'); } catch (e) { cut = e.message; }   // (not offered: a check that fails, and the run goes on)
check(cut === 'SDR LIST', 'BUTTON MAP offers SDR LIST: ' + cut);
await r.key('EQ');
await r.wait(1200);
s = await r.shot('cut_list');
check(count(s, 12, 34, 2, 9, bright) > 10 && count(s, 37, 51, 2, 9, bright) === 0 && (await r.state()).includes('app SDR'), 'a key set to SDR LIST opens SDR in LIST');
await r.key('AB');
await r.key('AB');                                    // PAN
await r.key('2');                                     // 12.5 kHz columns again
await r.wait(1500);
s = await r.shot('bar');
// the battery's outline as UI_TitleBar draws it: a box x 109-123, y 1-9, its tip x 124-126, y 3-7, the bar's color around
const notBar = (h, x, y) => px(h, x, y) !== px(h, 102, 5);
let batt = 0, around = 0;
for (let x = 109; x <= 123; x++) batt += (notBar(s, x, 1) ? 1 : 0) + (notBar(s, x, 9) ? 1 : 0);
for (let y = 2; y <= 8; y++) batt += (notBar(s, 109, y) ? 1 : 0) + (notBar(s, 123, y) ? 1 : 0);
for (let y = 3; y <= 7; y++) batt += notBar(s, 125, y) ? 1 : 0;
for (let x = 104; x <= 127; x++) around += (notBar(s, x, 0) ? 1 : 0) + (notBar(s, x, 10) ? 1 : 0);
for (let y = 0; y <= 10; y++) around += (notBar(s, 107, y) ? 1 : 0) + (notBar(s, 127, y) ? 1 : 0);
check(batt === 49 && around === 0 && count(s, 12, 53, 2, 9, bright) > 40,
  `the top bar is the system's: the battery's outline at the right (${batt} of its 49 pixels, ${around} around it), the view's name at the left`);
await r.draws();
await r.wait(6500);                                   // 7 s and more without a key
s1 = await r.shot('idle');
await r.draws();
r.signal(14662000);                                   // 100 kHz up, for 3 s: nobody sees it
await r.wait(3000);
r.signal(0);
await r.wait(1500);
s = await r.shot('idle_signal');
nd = await r.draws();
check(pill(s1) === 'LISTEN' && diff(s, s1, 0, 127, 0, 127) === 0 && nd === 0,
  `idle (BACKLIGHT 5S, no key for 7 s): IDLE in the bar, nothing drawn (${diff(s, s1, 0, 127, 0, 127)} pixels changed by a signal that came and went, ${nd} rectangles)`);
await r.key('AB');                                    // wakes it, and goes to LIST
await r.wait(900);
s = await r.shot('idle_woke');
check(pill(s) === 'SWEEP' && inkAt(s, 4, 60, 42, 57) > 300,
  `a key wakes it, and the sweep went on meanwhile: LIST has the signal that came and went (${pill(s)}, ${inkAt(s, 4, 60, 42, 57)} pixels of its row)`);
await r.key('AB');
await r.key('AB');                                    // PAN
await r.key('3');                                     // AUTO
await r.wait(7500);
s = await r.shot('idle_auto');
r.signal(14662000);
await r.wait(4000);
s1 = await r.shot('idle_auto_rx');
f = await r.freq();
check(pill(s) === 'LISTEN' && pill(s1) === 'RX' && near(f, 146.62), `idle with AUTO on: the sweep goes on slowly, and a signal wakes the picture (${pill(s)}, then ${pill(s1)} on ${f})`);
await r.key('3');                                     // AUTO off
await r.key('MENU');
r.signal(0);
await r.key('*', 1300);                               // the keys locked: no key comes to the app, the screen lights all the same
await r.wait(7500);
s1 = await r.shot('idle_locked');
await r.key('UP');
await r.wait(600);
s = await r.shot('idle_locked_key');
check(pill(s1) === 'LISTEN' && pill(s) === 'SWEEP' && count(s, 91, 100, 1, 9, yellow) > 8,
  `idle with the keys locked: a key the lock keeps from the app wakes the picture all the same (${pill(s1)}, then ${pill(s)})`);
await r.wait(7500);
s1 = await r.shot('idle_locked2');
await r.key('*', 1300);                               // unlocked
await r.wait(600);
s = await r.shot('idle_unlocked');
check(pill(s1) === 'LISTEN' && pill(s) === 'SWEEP' && count(s, 91, 100, 1, 9, yellow) === 0, `and so does unlocking (${pill(s1)}, then ${pill(s)})`);
await r.key('EXIT');
await r.wait(500);
await r.set('= PRESS', 'SDR');
// from SLEEP's time on the sweep is held too (AUTO off)
const sleepWas = await r.opt('SLEEP');
await r.set('SLEEP', '1 MIN');
await r.key('EQ');
await r.wait(8000);
s1 = await r.shot('idle_sweeping');
await r.wait(55000);
s = await r.shot('idle_held');
r.signal(14662000);
await r.wait(3000);
r.signal(0);
await r.wait(1500);
await r.key('UP');                                    // (after SLEEP the first key only lights the screen)
await r.key('AB');
await r.wait(900);
nd = diff(s, s1, 0, 127, 116, 126);
s = await r.shot('idle_held_list');
check(nd > 50 && pill(s) === 'SWEEP' && inkAt(s, 4, 60, 42, 57) === 0,
  `idle past SLEEP's time (1 MIN): the bottom line says the sweep is held (${nd} pixels of it changed), and a signal that came and went then is not in LIST (${inkAt(s, 4, 60, 42, 57)} pixels of a row)`);
await r.key('AB');
await r.key('AB');                                    // PAN: the view it opens in next
await r.key('EXIT');
await r.wait(500);
await r.set('SLEEP', sleepWas);
await r.set('BACKLIGHT', 'ALWAYS');
// the channel raster, the sweep between the listens of a quiet frequency, PTT
await r.key('EQ');
await r.wait(1500);
await r.key('MENU');                                  // the radio's own frequency: heard as it is
await r.wait(600);
const steps = [await r.freq()];
for (const k of ['UP', 'UP', '6', 'DOWN']) { await r.key(k); await r.wait(500); steps.push(await r.freq()); }   // state's freq is to 1 kHz
check(steps.join(' ') === '146.52 146.525 146.538 146.539 146.538',
  'listening, UP and DOWN go by the VFO\'s step (12.5 kHz) on its raster, 6 by 1 kHz: ' + steps.join(' '));
r.signal(14662000);                                   // a signal comes up 100 kHz off while the listen is quiet
await r.wait(3500);
s = await r.shot('burst');
check(pill(s) === 'LISTEN' && tallAt(s, 80) > 10 && near(await r.freq(), 146.5375), `a quiet listen: the sweep goes on in bursts and shows a new signal (${pill(s)}, ${tallAt(s, 80)} rows)`);
r.say('PTT a 300');
await r.wait(700);
s = await r.shot('ptt');
check((await r.state()).includes('app SDR') && !(await r.state()).includes(' TX') && count(s, 0, 127, 117, 125, red) > 60,
  'PTT neither sends nor closes the app: RECEIVE ONLY in red: ' + await r.state());
await r.key('MENU');
r.signal(0);
await r.wait(2200);
// a call on the radio's own frequency
await r.key('6');                                     // the band a quarter up: the cursor is on 146.720, the VFO's frequency in column 16
r.signal(14652000);
await r.wait(2500);
s = await r.shot('call');
check(count(s, 98, 125, 12, 20, green) > 60 && green(rgb(px(s, 32, 78))), `a signal on the VFO's frequency: CALL by the frequency, a green tick under its column (${count(s, 98, 125, 12, 20, green)})`);
await band('5');
await r.wait(900);
f = await r.freq();
s = await r.shot('call_f5');
check(near(f, 146.52) && pill(s) === 'RX', `F 5 goes there and listens (${f}, ${pill(s)})`);
await r.key('MENU');
r.signal(0);
await r.wait(1500);
s = await r.shot('call_off');
check(count(s, 98, 125, 12, 20, green) === 0, 'the signal gone: CALL goes');
// leaving with the VFO on the frequency
await type('14570000');
await r.wait(500);
await r.key('0');                                     // AM
await band('MENU');
await r.wait(800);
check((await r.state()).includes('screen MAIN') && near(await r.freq(), 145.7) && await r.opt('MODULATION') === 'AM',
  `F MENU leaves with the VFO on the cursor's frequency, in the mode heard (${await r.freq()}, ${await r.opt('MODULATION')})`);
// 8.33 kHz channels in the airband
await r.set('MODULATION', 'AUTO');
await r.set('STEP', '2.5K');
for (const c of '118300') await r.key(c);
await r.wait(1700);
await r.key('EQ');
await r.wait(1200);
await r.key('MENU');
await r.wait(600);
const air = [await r.freq()];
for (let i = 0; i < 3; i++) { await r.key('UP'); await r.wait(500); air.push(await r.freq()); }
check(air.join(' ') === '118.3 118.308 118.317 118.325', 'airband, the VFO\'s step 2.5 kHz: UP goes by the 8.33 kHz channels: ' + air.join(' '));
await r.key('MENU');
await r.key('EXIT');
await r.wait(500);
await r.set('STEP', '12.5K');
for (const c of '146520') await r.key(c);
await r.wait(1700);
// WFM on the broadcast raster, the volume
await r.key('EQ');
await r.wait(1000);
await band('6', 4);                                   // from AIR on to FM BCAST: WFM, 312.5 kHz columns about 98.000
await r.wait(1500);
await r.key('UP');                                    // the cursor a column up: 98.3125
r.fmrx.length = 0;
await r.key('MENU');
await r.wait(900);
await r.key('UP');
await r.wait(500);
await r.key('6');
await r.wait(500);
await band('2');                                      // F 2: louder
await r.wait(300);
await r.key('8');                                     // F is still on: 8 is quieter again
await r.wait(300);
s = await r.shot('volume');
const vols = r.fmrx.filter(x => x.startsWith('vol ')).map(x => +x.slice(4));
check(r.fmrx.includes('open 98300') && r.fmrx.includes('tune 98400') && r.fmrx.includes('tune 98450'),
  'WFM: the listen starts on the 100 kHz raster, UP is the next 100 kHz, 6 is 50 kHz: ' + r.fmrx.filter(x => !x.startsWith('vol')).join(', '));
check(vols.length === 3 && vols[1] === vols[0] + 1 && vols[2] === vols[0] && count(s, 0, 127, 117, 125, c => c[2] > 200 && c[0] < 180) > 60,
  'F 2 is louder and, F still on, 8 quieter again, with a note: the FM receiver\'s volume ' + vols.join(', '));
await r.wait(3200);                                   // F lets go
await r.key('MENU');
await r.wait(500);
// LIST: large rows, the age counting on, each row's mode
await band('6');                                      // 2M
await type('14652000');
for (let i = 0; i < 3; i++) await r.key('2');       // 12.5 kHz columns
await r.wait(500);
r.signal(14657000);                                   // four columns up
await r.wait(2500);
await r.key('AB');
await r.wait(800);
s = await r.shot('list_large');
check(inkAt(s, 4, 60, 42, 57) > 300 && inkAt(s, 4, 60, 60, 75) === 0 && inkAt(s, 96, 126, 42, 57) > 100,
  `LIST: a row twice the size, the level large at its right (${inkAt(s, 4, 60, 42, 57)} and ${inkAt(s, 96, 126, 42, 57)} pixels of ink)`);
r.signal(0);
await r.key('AB');
await r.key('AB');                                    // PAN
await r.wait(1500);
await r.key('0');                                     // the mode: AM
await r.wait(300);
const tagAm = tag(await r.shot('am'));
await r.key('MENU');                                  // a listen on the cursor's frequency: nothing there
await r.wait(500);
await r.key('AB');                                    // LIST, the listen going on
await r.wait(1200);
s1 = await r.shot('list_age_a');
await r.wait(2300);
s = await r.shot('list_age_b');
check(pill(s) === 'LISTEN' && diff(s, s1, 66, 83, 42, 49) > 3, `LIST while listening: the age goes on counting (${diff(s, s1, 66, 83, 42, 49)} pixels of it changed in 2.3 s)`);
await r.key('MENU');                                  // the row: heard in the mode it was found in
await r.wait(900);
s = await r.shot('list_mode');
f = await r.freq();
check(near(f, 146.57) && tag(s) !== tagAm, `MENU on a LIST row hears it in the mode it was found in, not the one chosen since (${f})`);
// only what changes is drawn
await r.key('AB');
await r.key('AB');                                    // LEVEL
await r.wait(1500);
await r.draws();
await r.wait(2000);
nd = await r.draws();
check(nd < 100, `LEVEL on a steady reading: ${nd} rectangles drawn in 2 s`);
await r.key('AB');                                    // PAN
await r.wait(300);
await toSweep();
await r.wait(1500);
await r.draws();
await r.wait(2000);
nd = await r.draws();
check(nd < 300, `PAN on a quiet band: ${nd} rectangles and windows drawn in 2 s`);
// the key lock: the padlock, and F is not armed
await r.key('*', 1300);
await r.wait(500);
s = await r.shot('lock');
await r.key('#');
s1 = await r.shot('lock_f');
check(count(s, 91, 100, 1, 9, yellow) > 8 && count(s1, 1, 9, 1, 9, yellow) === 0 && pill(s1) === 'SWEEP',
  `the keys locked: a padlock in the bar, and # does not arm F (${count(s, 91, 100, 1, 9, yellow)} yellow pixels of padlock, ${count(s1, 1, 9, 1, 9, yellow)} of F)`);
await r.key('*', 1300);
await r.wait(500);
await r.key('#');
s = await r.shot('unlock_f');
check(count(s, 1, 9, 1, 9, yellow) > 30, 'unlocked: # arms F, at the left of the bar: ' + count(s, 1, 9, 1, 9, yellow));
await r.key('#');
// the tags crowded: the level keeps its place
r.say('CSS C 1000');
r.signal(14657000);
await r.key('1');
await r.key('1');                                     // PEAK
await r.key('3');                                     // AUTO
await r.wait(4000);
s = await r.shot('tags');
check(pill(s) === 'RX' && count(s, 30, 100, 32, 38, yellow) > 20 && inkAt(s, 103, 126, 32, 38) > 15,
  `a trace, AUTO and a tone in the tags: the level is still at the right (${inkAt(s, 103, 126, 32, 38)} pixels of it)`);
await r.key('3');
await r.key('1');                                     // LIVE
await r.key('MENU');
r.say('CSS 0');
r.signal(0);

// ---- 1.8, what its review found. Each of these fails on 1.8 as it was first committed (apps 5c8841f); of the checks
// further up, so do "LIST has the signal that came and went" and the one of SLEEP's time. The two with the keys locked
// pass there too: every contact's edges come to the app, so a locked key woke it already.
await r.wait(300);
await toSweep();
await type('14652000');
await r.wait(500);
// LIST: a level of three digits keeps its minus
await r.key('*');                                     // the squelch 10 dB over the noise: -120
await r.wait(300);
r.say('RX 14657000 106');                             // -107 dBm
await r.wait(2500);
await r.key('AB');
await r.wait(1200);
s = await r.shot('list_minus');
check(count(s, 85, 90, 49, 51, green) >= 8 && count(s, 92, 127, 42, 58, green) > 100 && count(s, 83, 84, 42, 58, green) === 0,
  `LIST: -107 dBm has its minus before the three digits (${count(s, 85, 90, 49, 51, green)} pixels of it)`);
r.signal(0);
await r.key('AB');
await r.key('AB');                                    // PAN
// the squelch line when the noise floor moves: in one row across, as a screen drawn afresh has it
await r.wait(3000);
r.say('FLOOR 75');
await r.wait(5000);
s = await r.shot('floor_moved');
await r.key('AB');
await r.key('AB');
await r.key('AB');                                    // round the views: PAN drawn afresh
await r.wait(2500);
s1 = await r.shot('floor_fresh');
check(diff(s, s1, 0, 127, 41, 76) === 0, `the noise floor moved up 7.5 dB: the squelch line moved with it in every column (${diff(s, s1, 0, 127, 41, 76)} pixels differ from a screen drawn afresh)`);
r.say('FLOOR 60');
await r.wait(4000);
// F 1 while listening: no sweep between the listens, and again
await r.key('MENU');
await r.wait(500);
await band('1');
r.signal(14662000);
await r.wait(3500);
s = await r.shot('listen_only');
await band('1');
await r.wait(3500);
s1 = await r.shot('listen_bursts');
check(pill(s) === 'LISTEN' && tallAt(s, 80) < 5 && tallAt(s1, 80) > 10,
  `F 1 while listening stops the sweep between the listens, and F 1 again lets it go on (a new signal: ${tallAt(s, 80)} rows, then ${tallAt(s1, 80)})`);
r.signal(0);
await r.key('MENU');
await r.wait(2500);
// MENU on a column with no channel in it: heard at the column, not a channel 4 columns off
await type('14652000');
for (let i = 0; i < 6; i++) await r.key('2');       // 1 kHz columns
await r.wait(2500);
for (let i = 0; i < 3; i++) await r.key('DOWN');    // the cursor on 146.517
await r.key('MENU');
await r.wait(600);
f = await r.freq();
check(near(f, 146.517), 'columns of 1 kHz, the VFO\'s step 12.5 kHz: MENU on 146.517 listens there, not on the nearest channel: ' + f);
await r.key('MENU');
// F 5 on wide columns: the VFO's frequency itself, and MENU there again too
await band('4');
await band('6');                                      // 2M: 62.5 kHz columns, 146.520 in the one from 146.500
await r.wait(2500);
await r.key('DOWN');
await band('5');
await r.wait(700);
f = await r.freq();
await r.key('MENU');
await r.wait(400);
await r.key('MENU');
await r.wait(600);
check(near(f, 146.52) && near(await r.freq(), 146.52), `columns of 62.5 kHz: F 5 listens on the VFO's frequency, and MENU on its column again does too (${f}, ${await r.freq()})`);
await r.key('MENU');
await r.wait(400);
// a key tapped while a close look is under way: the look's job is done first, not dropped
r.signal(14652000);
r.say('SIG 14731250 180 4000');                       // wide: its close look takes a quarter of a second
await r.wait(2500);
await r.key('9');                                     // the cursor on the second signal
await r.cmd('key VM 30');
await r.cmd('key 1 30');                              // V/M and, at once, another key (the trace)
await r.wait(2500);
await r.key('1');
await r.key('1');                                     // LIVE again
await r.wait(2200);
await r.key('VM');
await r.wait(900);
s = await r.shot('save_kept');
check(count(s, 0, 127, 117, 125, yellow) > 60 && count(s, 0, 127, 117, 125, green) === 0,
  'V/M and another key right after it: the channel was saved all the same (V/M again says ALREADY A CHANNEL)');
await r.wait(2500);
await band('5');                                      // listening on 146.520
await r.wait(500);
await r.key('AB');
await r.key('AB');                                    // LEVEL
await r.wait(1500);
await r.cmd('key 9 30');
await r.cmd('key 9 30');                              // 9 and 9 again before the first has its listen
await r.wait(1800);
s = await r.shot('level_99');
f = await r.freq();
check(near(f, 147.3125) && pill(s) === 'RX', `LEVEL, 9 tapped twice quickly: it listens on the next signal, not on nothing (${f}, ${pill(s)})`);
// LEVEL's bottom line: the step UP and DOWN go by, whatever the columns' width
await r.wait(2500);
s = await r.shot('level_step');
await r.key('2');                                     // zoom in: 50 kHz columns
await r.wait(2600);
s1 = await r.shot('level_step2');
check(diff(s, s1, 2, 70, 116, 126) === 0 && inkAt(s, 2, 70, 116, 126) > 60, `LEVEL: STEP is the VFO's channel step, not the column's width (${diff(s, s1, 2, 70, 116, 126)} pixels of it changed by a zoom)`);
await r.key('AB');                                    // PAN
await r.wait(300);
await toSweep();
r.say('SIG 0');
r.signal(0);
// F MENU in the radio's gap
await type('65990000');
await r.wait(2500);
await r.key('6');                                     // a quarter of the span up: the cursor over 660 MHz, where the radio does not tune
await r.wait(500);
await band('MENU');
await r.wait(600);
s = await r.shot('gap');
check((await r.state()).includes('app SDR') && count(s, 0, 127, 117, 125, red) > 60, 'F MENU on a frequency in the radio\'s gap (660-840 MHz): NOT IN RANGE, and the app stays: ' + await r.state());
await r.key('EXIT');
await r.wait(500);
check((await r.state()).includes('screen MAIN') && near(await r.freq(), 146.52), 'EXIT leaves, the VFO put back: ' + await r.state());
r.end();
console.log(bad ? bad + ' FAILED' : 'sdr_emu: all passed');
