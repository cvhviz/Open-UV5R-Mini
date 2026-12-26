// DUAL WATCH is a switch of its own and works in every VIEW (2026-12-23; WATCH MODE had it in the view with both sides
// only). In each view, on: both sides are listened to, a signal on the other side is held and shown; off: the
// other side is not. SCOPE VIEW keeps its spectrum meanwhile. Both are kept over power-off, and a radio
// saved by an older system starts in the view and with the dual watch it had (--old DIR: that system's build folder).
//   node tests/dualview_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
const OLD = process.argv.includes('--old') ? process.argv[process.argv.indexOf('--old') + 1] : '';
mkdirSync('build/tmp', { recursive: true });
mkdirSync('build/ui', { recursive: true });

class Emu extends LineLink {
  constructor(ext, build) {
    super();
    this.bursts = 0;
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--lcd', '--calls', 'RADIO_ProbeBegin', ...(ext ? ['--ext', ext] : []),
      ...(build ? ['--dir', build] : [])], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l.startsWith('EXT WRITE OUTSIDE')) check(false, l);
      else if (l.startsWith('#lcd ')) { const x = l.split(' ')[2]; if (x !== 'same') this.lcd = x; }
      else if (l.startsWith('#call ')) this.bursts++;
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  say(l) { this.p.stdin.write(l + '\n'); }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) for (let i = 0; i < 5; i++) await this.cmd('ping'); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 300); }
  async freq() { return /freq (\S+)/.exec(await this.state())[1]; }
  async row(n) { for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === n) return x; }
  async set(n, what) { const r = await this.row(n); return (await putSetting(this, r.id, (await readOptions(this, r)).indexOf(what))).value; }
  async seen(ms) { const s = new Set(), t = await this.up(); while (await this.up() - t < ms) s.add(await this.freq()); return [...s].sort(); }
  async shot(name) {
    this.say('LCD');
    for (let i = 0; i < 3; i++) await this.cmd('ping');
    writeFileSync(`build/ui/dualview_${name}.hex`, this.lcd);
    return this.lcd;
  }
  async save(f) { await this.wait(8000); this.say(`EXT ${f}`); for (let i = 0; i < 5; i++) await this.cmd('ping'); }
  end() { this.say('QUIT'); this.p.kill(); }
}
const A = '145.520', B = '446.000';
const sides = async r => {
  await r.key('AB');
  for (const c of '446000') await r.key(c);
  await r.wait(1700);
  await r.key('AB');
};

const r = new Emu();
await r.cmd('ping');
await r.set('BACKLIGHT', 'ALWAYS');
await r.set('BAT SAVE', 'OFF');
check(await r.set('DUAL WATCH', 'OFF') === 'OFF' && await r.set('VIEW', 'SPLIT VIEW') === 'SPLIT VIEW', 'SPLIT VIEW with DUAL WATCH off');
await sides(r);
for (const view of ['SPLIT VIEW', 'SINGLE VFO', 'SCOPE VIEW']) {
  const n = view.split(' ')[0].toLowerCase();
  check(await r.set('VIEW', view) === view, view);
  await r.set('DUAL WATCH', 'OFF');
  await r.wait(1500);
  check((await r.seen(1500)).join() === A, `${view}, DUAL WATCH off: only A is listened to`);
  r.say('RX 44600000');
  await r.wait(2500);
  check(!/ open| carrier /.test(await r.state()), `${view}, off: a signal on B is not heard`);
  r.say('RX 0');
  await r.shot(n + '_off');
  await r.set('DUAL WATCH', 'ON');
  await r.wait(2500);
  check((await r.seen(1500)).join() === [A, B].join(), `${view}, DUAL WATCH on: both sides`);
  r.bursts = 0;
  const t = await r.up();
  await r.wait(4000);
  const rate = r.bursts * 1000 / (await r.up() - t);
  if (view === 'SCOPE VIEW') check(rate > 1.2, `${view}: the spectrum goes on, ${rate.toFixed(1)} bursts a second`);
  else check(!r.bursts, `${view}: no spectrum`);
  await r.shot(n + '_on');
  r.say('RX 44600000');
  await r.wait(2500);
  check((await r.seen(1000)).join() === B, `${view}: a signal on B is held`);
  await r.shot(n + '_b');
  r.say('RX 0');
  await r.wait(3500);
  check((await r.seen(1500)).join() === [A, B].join(), `${view}: after it both sides again`);
  r.say('RX 14552000');
  await r.wait(2500);
  check((await r.seen(1000)).join() === A, `${view}: a signal on A is held`);
  r.say('RX 0');
  await r.wait(3000);
}
await r.set('VIEW', 'SINGLE VFO');
await r.key('VM', 70); await r.key('VM', 70);
await r.save('build/tmp/dualview.bin');
r.end();
const q = new Emu('build/tmp/dualview.bin');
await q.cmd('ping');
check((await q.row('VIEW')).value === 'SINGLE VFO' && (await q.row('DUAL WATCH')).value === 'ON', 'kept over power-off: SINGLE VFO, DUAL WATCH on');
check((await q.seen(2500)).join() === [A, B].join(), 'and both sides are listened to');
q.end();

if (OLD)
  for (const [k, view, dw] of [[0, 'SCOPE VIEW', 'OFF'], [1, 'SINGLE VFO', 'OFF'], [2, 'SPLIT VIEW', 'ON']]) {
    const o = new Emu('', OLD), f = `build/tmp/dualview_old${k}.bin`;
    await o.cmd('ping');
    const was = (await putSetting(o, (await o.row('WATCH MODE')).id, k)).value;
    await sides(o);
    await o.save(f);
    o.end();
    const e = new Emu(f);
    await e.cmd('ping');
    const v = (await e.row('VIEW')).value, d = (await e.row('DUAL WATCH')).value;
    check(v === view && d === dw, `saved by an older system as ${was}: ${v}, DUAL WATCH ${d}`);
    e.end();
  }
console.log(bad ? `dualview_emu: ${bad} failed` : 'dualview_emu: all passed');
process.exit(bad ? 1 : 0);
