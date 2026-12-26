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
    this.got = []; this.pins = []; this.pic = 0; this.data = 0;
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--calib', '--lcd', '--fmplay', '--listen', how, ...more, '--ext', extImage([], 'build/tmp/listen_ext.bin')], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      // the emulator's "." where it asks for input stands in the middle of a line sent in part: the two halves belong together
      if (this.half) { l = this.half + (l === '.' ? '' : l); this.half = ''; }
      if ((l[0] === '%' || l[0] === '~') && l.endsWith('.')) { this.half = l.slice(0, -1); return; }
      if (l[0] === '%') { const x = decodeLine(l.slice(1)); if (x) this.got.push(...x.samples); else check(false, 'a sound line decodes'); }
      else if (l[0] === '~') { if (l[1] === 'L') this.data++; else this.pic++; }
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
    return { n: this.got.length, peak, rest: g.length ? sum / g.length : 0, hz: g.length ? ups / g.length * 6000 : 0 };
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
const tone = (h, peak) => h.n > 3000 && Math.abs(h.hz - 600) < 12 && Math.abs(h.peak - peak) < peak * 0.2 && Math.abs(h.rest) < 0.02;

mkdirSync('build/tmp', { recursive: true });
// what comes of the sound over Bluetooth: [name, options, commands]
const RUNS = [
  ['no load', ['--lively'], ['live 1']],
  ['every 3rd pass 60 ms longer', ['--lively', '--slow', '60'], ['live 1']],
  ['every 3rd pass 80 ms longer', ['--lively', '--slow', '80'], ['live 1']],
  ['every 3rd pass 100 ms longer', ['--lively', '--slow', '100'], ['live 1']],
];
for (const air of (process.argv[2] || '15,6').split(' ')) for (const [name, more, cmds] of RUNS) {
  const r = new Emu('out', ['--ble-link', '--air', air, ...more]);
  await r.cmd('ping'); await r.wait(3000);
  r.signal(1);
  for (const c of ['audio 1', ...cmds]) await r.cmd(c);
  await r.wait(1500);
  r.got = []; r.pic = r.data = 0;
  const t = await r.up();
  for (let i = 0; i < 4; i++) { if (cmds.includes('live 1')) await r.cmd('live'); if (cmds[1]) await r.cmd('pic s x3'); await r.wait(700); }
  const ms = await r.up() - t;
  console.log(`${air}  ${String(Math.round(r.got.length / (ms * 6) * 100)).padStart(3)} %  ${name} (${Math.round(r.data * 1000 / ms)} data, ${Math.round(r.pic * 1000 / ms)} picture lines a second)`);
  r.end();
}
process.exit(0);
