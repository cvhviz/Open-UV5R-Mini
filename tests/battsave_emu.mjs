// Battery save in the built image in the emulator (Bandit 1.10): the pace of the main loop, the panel and the beeps' DAC under a dark
// screen, and that a key, PTT and a signal find the radio as before. That the CPU itself stops is tests/rest_host.py's, and a radio's.
//   node tests/battsave_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

const p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--pins', '--af', '--calib'], { stdio: ['pipe', 'pipe', 'inherit'] });
let bad = 0, ticks = null, tx = [];
const panel = [], dac = [], light = [], af = [];
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
class Emu extends LineLink {
  constructor() {
    super();
    createInterface({ input: p.stdout }).on('line', l => {
      const w = l.split(' ');
      if (w[0] === '#panel') panel.push({ t: +w[1], what: w[2], on: +w[3] });
      else if (w[0] === '#dac') dac.push({ t: +w[1], what: w[2] });
      else if (w[0] === '#pb') light.push(parseInt(w[1], 16) >> 7 & 1);
      else if (w[0] === '#ticks') ticks = { n: +w[1], t: +w[2], round: +w[3], stop: +w[4], rest: +w[5] };
      else if (w[0] === '#af') af.push({ t: +w[1], on: +w[2] });
      else if (w[0] === '#tx') tx.push({ t: +w[1], on: +w[2] });
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
}
const link = new Emu(), cmd0 = link.cmd.bind(link);
link.cmd = c => cmd0(c, 600000);
const state = async () => (await link.cmd('state'))[0];
const quiet = n => { p.stdin.write('\n'.repeat(n)); };    // passes of the main loop with nothing on the cable
const now = async () => { ticks = null; p.stdin.write('TICKS\n'); while (!ticks) await new Promise(r => setTimeout(r, 5)); return ticks; };
const wait = async ms => { const a = await now(); let b = a; while (b.t - a.t < ms) { quiet(50); b = await now(); } const all = b.round + b.stop + b.rest - a.round - a.stop - a.rest; return { ms: b.t - a.t, round: (b.round - a.round) / all, stop: (b.stop - a.stop) / all, rest: (b.rest - a.rest) / all }; };
const pc = x => Math.round(100 * x) + ' %';
const set = {};
for (const s of (await readConf(link)).sections)
  for (const r of await readSection(link, s.id)) {
    set[r.name] = async want => { const i = (await readOptions(link, r)).indexOf(want); check(i >= 0 && (await putSetting(link, r.id, i)).value === want, r.name + ' ' + want); };
    set[r.name].row = r;
  }
const list = await readOptions(link, set['BAT SAVE'].row);
check(list.join() === 'OFF,1:1,1:2,1:4,1:8', 'BAT SAVE has ' + list.join(' '));
const bk30 = async () => { const r = await link.cmd('bk 30'); return /(?:=|\s)\s*(?:0x)?0000\b/i.test(r.join(' ')) ? 0 : 1; };
const home = async () => { for (let i = 0; i < 4 && !(await state()).includes('screen MAIN'); i++) { await link.cmd('key EXIT 70'); await wait(300); } };

await set.SLEEP('OFF');
await set.BACKLIGHT('5S');
if (set['DUAL WATCH']) await set['DUAL WATCH']('OFF');
for (const [save, slow] of [['1:4', 1], ['1:8', 1], ['OFF', 0]]) {
  await set['BAT SAVE'](save);
  await home();
  panel.length = dac.length = 0;
  await wait(5500);                                  // the cable's 5 s
  p.stdin.write('KEY 5 80\n');                       // lit again, the radio's own key
  await wait(300);
  let r = await wait(3000);
  check(slow ? r.stop > 0.99 : r.round > 0.99, `BAT SAVE ${save}, lit: stopped after ${pc(r.stop)} of the passes, the sleep's pace after ${pc(r.rest)}`);
  await wait(16000);                                 // dark after 5 s, battery save after 10 s
  r = await wait(10000);
  check(slow ? r.rest > (save === '1:8' ? 0.8 : 0.7) && r.round < 0.01 : r.round > 0.99, `  dark: the sleep's pace after ${pc(r.rest)}, stopped after ${pc(r.stop)}, going round after ${pc(r.round)}`);
  check(!panel.length && !dac.some(d => d.what === 'off'), '  the panel and the DAC are left alone for a minute');
  await wait(40000);
  check(slow ? panel.length === 1 && panel[0].what === 'sleep' && panel[0].on === 1 && dac.filter(d => d.what === 'off').length === 1 : !panel.length && !dac.length,
    slow ? '  after a minute both sleep, once' : '  OFF: nothing of it');
  if (!slow) continue;
  await wait(20000);
  check(panel.length === 1, '  and stay so');
  // PTT from the deepest of it: transmits as fast as awake, and the panel comes meanwhile
  panel.length = tx.length = 0;
  const t = (await now()).t;
  p.stdin.write('PTT a 600\n');                      // the key's own 40 ms are in it
  await wait(1200);
  const on = tx.find(x => x.on), w = panel.filter(x => x.what === 'wake');
  check(on && on.t - t < 130, `  PTT: on the air after ${on ? on.t - t : '-'} ms`);
  check(w.length === 2 && !w[0].on && w[1].on && w[1].t - w[0].t >= 120 && w[1].t - w[0].t < 170, `  the panel awake ${w.length > 1 ? w[1].t - w[0].t : '-'} ms after it was asked`);
  check(light.at(-1) === 1, '  and lit');
  // a key wakes it from there as well, and a signal, heard at once and not after the panel
  await wait(75000);
  panel.length = 0;
  light.length = 0;
  p.stdin.write('KEY 5 80\n');
  await wait(600);
  check(panel.filter(x => x.what === 'wake').length === 2 && light.at(-1) === 1, '  a key: the panel awake and lit');
  await wait(75000);
  panel.length = af.length = 0;
  const s = (await now()).t;
  p.stdin.write('RX 1\n');
  await wait(3000);
  const open = af.find(x => x.on), up = panel.find(x => x.what === 'wake' && x.on);
  check(open && up && open.t - s < (save === '1:8' ? 1100 : 700), `  a signal: heard after ${open ? open.t - s : '-'} ms, the picture ${open && up ? up.t - open.t : '-'} ms later`);
  p.stdin.write('RX 0\n');
  await wait(2000);
}
p.stdin.write('QUIT\n');
p.kill();
console.log(bad ? bad + ' FAILED' : 'battsave_emu: all passed');
process.exit(bad ? 1 : 0);
