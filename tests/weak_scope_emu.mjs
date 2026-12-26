// A weak station that reads no stronger than an empty channel, only quieter (one NRFB radio, 2026-12-25: "the factory radio opens, Bandit
// does not"), beside the spectrum of SCOPE VIEW and dual watch, which take the receiver away. Does the squelch open, and how soon?
// The chip is a model (emu/boot_chain.py CHIP): shut at each start of the receiver, its verdict after CHIP ms, which is not known.
//   node tests/weak_scope_emu.mjs     NRFB's image: DIR (build/nrfb-emu, made here from build/fw)      REPORT=1: say the numbers, fail nothing
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { existsSync, mkdirSync, rmSync, symlinkSync, writeFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { extImage } from './userbuild.mjs';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const report = !!process.env.REPORT, FW = process.env.FW ?? 'build/fw', DIR = `build/tmp/nrfb-emu-${process.pid}`;
const check = (ok, what) => { bad += !ok && !report; console.log((ok ? 'ok    ' : report ? '      ' : 'FAIL  ') + what); };
mkdirSync(DIR, { recursive: true });
for (const [to, from] of [['core', 'core'], ['firmware.bin', 'firmware-nrfb.bin'], ['firmware.elf', 'firmware-nrfb.elf']]) if (!existsSync(`${DIR}/${to}`)) symlinkSync(resolve(FW, from), `${DIR}/${to}`);

class Emu extends LineLink {
  constructor(slow) {
    super(); this.af = []; this.bursts = 0;
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--dir', DIR, '--isa', ISA, '--serve', '--calib', '--af', '--calls', 'RADIO_ProbeBegin', '--listen', 'out', '--slow', slow, '--every', 1, ...(process.env.NODRAWS ? [] : ['--draws']),
      '--ext', extImage([], `${DIR}/ext-${slow}.bin`)].map(String), { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      const m = /^#af (\d+) (\d+)/.exec(l);
      if (m) this.af.push({ ms: +m[1], on: +m[2] > 0 });
      else if (l.startsWith('#call RADIO_ProbeBegin')) this.bursts++;
      else if (l.startsWith('#sig ')) this.sig = +l.split(' ')[1];
      else if (l !== '.' && l[0] !== '#' && l[0] !== '%' && l[0] !== '~') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  say(l) { this.p.stdin.write(l + '\n'); }
  async up() { return Number(/up_ms (\d+)/.exec((await this.cmd('state'))[0])[1]); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) for (let i = 0; i < 6; i++) await this.cmd('ping'); }
  async put(n, v) { for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === n) return (await putSetting(this, x.id, typeof v === 'number' ? v : (await readOptions(this, x)).indexOf(v))).value; }
  end() { this.say('QUIT'); this.p.kill(); }
}
let seed = 7;
const rnd = (a, b) => { seed = (seed * 1103515245 + 12345) % 2147483648; return a + Math.floor(seed / 2147483648 * (b - a + 1)); };
const empty = () => [112 + rnd(-3, 3), 54 + rnd(-4, 4), 60 + rnd(-24, 40)];
const STATION = {
  'under the factory\'s limits': () => [112 + rnd(-3, 3), 36 + rnd(-3, 3), 11 + rnd(-4, 4)],
  'a little over them': () => [112 + rnd(-3, 3), 42 + rnd(-2, 2), 22 + rnd(-6, 6)],
};
const LONG = 6000;
function track(station) {
  const out = [];
  for (let t = 0; t < 3000; t += 10) out.push([t, ...empty(), 0, 0]);
  for (let t = 0; t < LONG; t += 10) out.push([3000 + t, ...station(), 0, 1]);
  for (let t = 0; t < 1500; t += 10) out.push([3000 + LONG + t, ...empty(), 0, 0]);
  return out;
}
for (const slow of (process.env.SLOW ?? '0,45').split(',').map(Number)) {
  const r = new Emu(slow);
  await r.cmd('ping'); await r.wait(2500);
  await r.put('BACKLIGHT', 'ALWAYS'); await r.put('BAT SAVE', 'OFF'); await r.put('SQUELCH', Number(process.env.SQ ?? 1));
  for (const dual of ['OFF', 'ON']) for (const view of ['SINGLE VFO', 'SCOPE VIEW']) {
    if (dual === 'ON' && view === 'SINGLE VFO' && process.env.QUICK) continue;
    await r.put('DUAL WATCH', dual); await r.put('VIEW', view); await r.wait(1500);
    for (const chip of (process.env.CHIP ?? '50,120,200').split(',').map(Number)) for (const [name, station] of Object.entries(STATION)) {
      writeFileSync(`${DIR}/track.json`, JSON.stringify(track(station)));
      r.af = []; r.sig = 0; r.bursts = 0;
      r.say(`CHIP ${chip}`); r.say(`TRACK ${DIR}/track.json`);
      await r.wait(3000 + LONG + 1000);
      r.say('TRACK 0'); await r.wait(300);
      const on = r.af.find(e => e.on && e.ms >= r.sig - LONG - 100 && e.ms < r.sig), first = r.af.filter(e => e.on).map(e => e.ms - (r.sig - LONG));
      const what = `${view}, dual watch ${dual}, passes of ${slow || 2} ms, the chip after ${chip} ms, ${name}: `;
      const off = r.af.filter(e => !e.on && e.ms >= r.sig).map(e => e.ms - r.sig), tail = r.af.filter(e => e.ms < r.sig).at(-1)?.on ? off[0] ?? 9999 : 0;
      check(on && first[0] >= 0 && first[0] < (dual === 'ON' ? 900 : 500) && tail <= 130, what + (first.length ? `opens ${first[0]} ms after it came${first.length > 1 ? `, ${first.length} times` : ''}` : 'NEVER OPENS') + `, ${tail} ms of hiss after it, ${r.bursts} bursts`);
    }
  }
  r.end();
}
rmSync(DIR, { recursive: true, force: true });
console.log(bad ? bad + ' failed' : report ? 'done' : 'weak_scope_emu: all passed');
process.exit(bad ? 1 : 0);
