// Listen ("!audio", src/app/audiolink.c) in the emulator, on a radio with the receive-audio wire and on one without: there the
// sound is read from the DAC's right output, let go of meanwhile (FMRX_OutFree). The sound comes only while the squelch is open on
// the main screen, at its pitch and level; a key beep takes the output and gives it back; an app and the end of Listen put it back.
// Last, the live screen and the main screen's data beside the sound on a cable of 115200 baud, on a radio busy with a screen that
// moves: the sound is whole, and the other two go on. Until 2026-12-24 a fifth and more of it was lost there (monitor.c sound_by_cable).
// (emu/boot_chain.py --listen: the sound, a 600 Hz tone, and the output as measured with tests/soundpin_app.c.)
//   node tests/listen_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { decodeLine } from '../web/lib/audio.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { extImage } from './userbuild.mjs';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
const DRIVEN = '266E739C', FREE = '244E739C';
class Emu extends LineLink {
  constructor(how, more = []) {
    super();
    this.got = []; this.pins = []; this.pic = 0; this.data = 0; this.seq = -1; this.missed = 0; this.heardLine = 0;
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--calib', '--lcd', '--fmplay', '--listen', how, ...more, '--ext', extImage([], 'build/tmp/listen_ext.bin')], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l[0] === '%' || l[0] === '&') {
        this.rate = l[0] === '&' ? 8000 : 6000;
        const x = decodeLine(l.slice(1)), n = parseInt(l[1], 16);
        if (x) this.got.push(...x.samples); else check(false, 'a sound line decodes');
        if (this.seq >= 0 && this.data) this.missed += (n - this.seq + 15) % 16;
        this.seq = n;
      }
      else if (l[0] === '~') { if (l[1] === 'L') this.data++; else this.pic++; if (l[2] === 'H') this.heardLine = l.length + 2; }
      else if (l.startsWith('#pin ')) { const [, , con1, , mux, , timer, , ch] = l.split(' '); this.pins.push({ con1, mux, timer, ch }); }
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) for (let i = 0; i < 10; i++) await this.cmd('ping'); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 200); }
  signal(f) { this.p.stdin.write(`RX ${f}\n`); }
  get pin() { return this.pins[this.pins.length - 1]; }
  async set(n, what) {
    for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === n) {
      const o = await readOptions(this, x);
      return (await putSetting(this, x.id, o.indexOf(what))).value;
    }
  }
  async heard(ms) {                                   // the samples of so long, without the first 200 ms
    await this.wait(300);
    this.got = [];
    await this.wait(ms);
    const g = this.got.slice(1200);
    let peak = 0, sum = 0, ups = 0;
    g.forEach((v, i) => { peak = Math.max(peak, Math.abs(v)); sum += v; ups += i && g[i - 1] < 0 && v >= 0; });
    return { n: this.got.length, peak, rest: g.length ? sum / g.length : 0, hz: g.length ? ups / g.length * this.rate : 0 };
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
const tone = (h, peak) => h.n > 3000 && Math.abs(h.hz - 600) < 12 && Math.abs(h.peak - peak) < peak * 0.2 && Math.abs(h.rest) < 0.02;

mkdirSync('build/tmp', { recursive: true });
let r = new Emu('out');
await r.cmd('ping'); await r.wait(3000);
r.signal(1);
check((await r.heard(400)).n === 0 && r.pin.con1 === DRIVEN, 'before Listen nothing comes and the output is the DAC\'s');
check(/^audio 1 out \d at 6$/.test((await r.cmd('audio 1'))[0]), '"@audio 1 out": no wire in this radio, 6 kHz');
check(tone(await r.heard(900), 0.29), 'the sound comes, 600 Hz, at its level');
check(r.pin.con1 === FREE && r.pin.mux === '71' && r.pin.ch === '15' && r.pin.timer === '1', 'the output is let go of, only its two enables off, and read');
r.signal(0); await r.wait(600);
check((await r.heard(400)).n === 0 && r.pin.timer === '0' && r.pin.mux === '73', 'the squelch closed: nothing is read, its switch off');
let from = r.pins.length;
await r.key('UP'); await r.wait(900);
check(r.pins.slice(from).some(x => x.con1 === DRIVEN) && r.pin.con1 === FREE, 'a key beep takes the output and gives it back');
r.signal(1); await r.wait(500);
check(tone(await r.heard(700), 0.29), 'the sound again when the squelch opens');
await r.cmd('go x 41'); await r.wait(2500);
check(/screen APP/.test(await r.state()) && r.pin.con1 === DRIVEN && r.pin.timer === '0' && (await r.heard(400)).n === 0, 'another app opens (BANKS): the output is the DAC\'s again');
await r.cmd('go x -1'); await r.wait(800);
check(tone(await r.heard(700), 0.29) && r.pin.con1 === FREE, 'and the sound comes again after it');
// The system's own receivers are heard too (since Bandit 1.15): WEATHER and SDR from the output, FM RADIO from the FM receiver (the
// emulator's station is 1000 Hz)
const go = async (c, ms) => { await r.cmd('go ' + c); await r.wait(ms); };
await r.cmd('live 1'); r.signal(0);
await go('x 1', 2500);
check(/screen APP/.test(await r.state()) && tone(await r.heard(900), 0.29) && r.pin.con1 === FREE, 'WEATHER is heard');
await go('x -1', 800);
check((await r.heard(400)).n === 0, 'left: the main screen is quiet');
await go('x 43', 3000);
check((await r.heard(500)).n === 0, 'SDR, sweeping: nothing');
r.signal(14560000); await go('f 14560000', 1200);
check(tone(await r.heard(900), 0.29) && r.pin.con1 === FREE, 'SDR, listening on a signal: heard');
r.signal(0); await go('l 0', 600); await go('x -1', 800);
await go('x 0', 5000);
const st = await r.heard(900);
check(st.n > 5000 && Math.abs(st.hz - 1000) < 15 && Math.abs(st.peak - 0.49) < 0.05 && r.pin.timer === '0' && r.pin.con1 === DRIVEN, `FM RADIO: the station itself, the converter and the output left alone (${st.n}, ${Math.round(st.hz)} Hz, ${st.peak.toFixed(2)})`);
await go('x -1', 1200); r.signal(1); await r.wait(500);
check(tone(await r.heard(700), 0.29), 'and a channel again after it');
await r.cmd('live 0');
await r.cmd('audio 0');
check((await r.heard(400)).n === 0 && r.pin.con1 === DRIVEN && r.pin.mux === '73', 'Listen off: the output as it was');
r.end();

r = new Emu('wire');
await r.cmd('ping'); await r.wait(3000);
r.signal(1);
check((await r.cmd('audio 1'))[0] === 'audio 1 at 6', '"@audio 1": a radio with the wire');
check(tone(await r.heard(900), 0.146), 'its sound comes from the wire, as before');
check(r.pin.con1 === DRIVEN && r.pin.ch === '11', 'and the output is left alone');
await r.cmd('audio 0');
r.end();

r = new Emu('out', ['--lively', '--baud', '115200', '--slow', '40']);
await r.cmd('ping'); await r.wait(3000);
r.signal(1);
for (const c of ['audio 1', 'live 1']) await r.cmd(c);
await r.wait(2500);
r.got = []; r.pic = r.data = 0;
const t = await r.up();
for (let i = 0; i < 6; i++) { await r.cmd('live'); await r.wait(800); }
const share = r.got.length / ((await r.up() - t) * 6);
check(share > 0.97, `beside the live screen all of the sound comes (${Math.round(share * 100)}%)`);
check(!r.pic && r.data > 10, `and the main screen's data goes on (${r.data} lines)`);
r.end();

// 8 kHz, for a program that asks by cable (since Bandit 1.14): whole beside the same busy screen, though it takes half of the cable
r = new Emu('out', ['--lively', '--baud', '115200', '--slow', '40']);
await r.cmd('ping'); await r.wait(3000);
r.signal(1);
check(/^audio 1 out \d at 8$/.test((await r.cmd('audio 1 8'))[0]), '"audio 1 8": 8 kHz');
await r.cmd('live 1');
check(tone(await r.heard(900), 0.29) && r.rate === 8000, 'the same tone at its pitch and level');
r.got = []; r.pic = r.data = r.missed = 0;
const t8 = await r.up();
for (let i = 0; i < 6; i++) { await r.cmd('live'); await r.wait(800); }
const share8 = r.got.length / ((await r.up() - t8) * 8);
check(share8 > 0.97 && !r.missed, `beside the live screen all of it comes (${Math.round(share8 * 100)}%, ${r.missed} lines missed)`);
check(r.data > 10, `and the main screen's data goes on (${r.data} lines)`);
check(/at 6$/.test((await r.cmd('audio 1'))[0]) && tone(await r.heard(900), 0.29) && r.rate === 6000, 'asked for at 6 kHz while it is on: 6 kHz from there on');
await r.cmd('audio 0');
r.end();

// a radio that has run for hours and heard five stations: their line (~LH, over 120 bytes) goes out while a sixth is heard. Until
// 1.7 it found no room behind the sound and held up all the data for as long as that station sent (monitor.c sound_by_cable)
r = new Emu('out', ['--lively', '--baud', '115200', '--slow', '40']);
await r.cmd('ping'); await r.wait(2500);
r.p.stdin.write('UPTIME 20000000\n');
for (let i = 0; i < 6; i++) {
  await r.cmd('go f ' + (44610625 + 1250 * i));
  r.signal(1); await r.wait(1300);
  if (i < 5) { r.signal(0); await r.wait(600); }
}
await r.cmd('audio 1'); await r.wait(1000);
r.got = []; r.data = 0; r.heardLine = 0;
const t1 = await r.up(); await r.cmd('live 1');
for (let i = 0; i < 5; i++) { await r.wait(800); await r.cmd('live'); }
const all = r.got.length / ((await r.up() - t1) * 6);
check(r.heardLine > 120 && r.data > 10, `the last receptions' line of ${r.heardLine} bytes goes out beside the sound, and the data with it (${r.data} lines)`);
check(all > 0.97 && !r.missed, `and none of the sound is lost for it (${Math.round(all * 100)}%, ${r.missed} missed)`);
r.end();
console.log(bad ? `${bad} wrong` : 'all right');
process.exit(bad ? 1 : 0);
