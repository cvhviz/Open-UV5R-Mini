// The spectrum for a program alone, "!scope 1" (src/app/live.h), in the built image in the emulator: ~LS has it in every VIEW while the
// radio's own screen stays the same to the pixel; it sweeps as often as SCOPE VIEW does, with dual watch too, waits while a station is
// heard, goes on in the dark, and ends with the data: !live 0, !live 1, 5 s without an !live.
//   node tests/scope_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { extImage } from './userbuild.mjs';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
class Emu extends LineLink {
  constructor(more = []) {
    super(); this.ls = []; this.bursts = 0; this.sound = 0;
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--calib', '--lcd', '--calls', 'RADIO_ProbeBegin', ...more, '--ext', extImage([], 'build/tmp/scope_ext.bin')], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (this.half) { l = this.half + (l === '.' ? '' : l); this.half = ''; }
      if ((l[0] === '%' || l[0] === '~') && l.endsWith('.')) { this.half = l.slice(0, -1); return; }
      if (l.startsWith('#lcd ')) { const x = l.split(' ')[2]; if (x !== 'same') this.last = x; }
      else if (l.startsWith('#call RADIO_ProbeBegin')) this.bursts++;
      else if (l.startsWith('~LS')) this.ls.push(l.slice(3).split('|'));
      else if (l[0] === '%') this.sound++;
      else if (l !== '.' && l[0] !== '#' && l[0] !== '~') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  say(l) { this.p.stdin.write(l + '\n'); }
  async up() { return Number(/up_ms (\d+)/.exec((await this.cmd('state'))[0])[1]); }
  async wait(ms, live = true) { const t = await this.up(); let n = 0; while (await this.up() - t < ms) { if (live && !(n++ % 20)) await this.cmd('live'); for (let i = 0; i < 6; i++) await this.cmd('ping'); } }
  async put(n, v) { for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === n) return (await putSetting(this, x.id, (await readOptions(this, x)).indexOf(v))).value; }
  async lcd() { this.say('LCD'); await this.cmd('ping'); await this.cmd('ping'); await this.cmd('ping'); return this.last; }
  async rate(ms, live = true) { const t = await this.up(); this.bursts = 0; await this.wait(ms, live); return this.bursts * 1000 / (await this.up() - t); }
  end() { this.say('QUIT'); this.p.kill(); }
}
mkdirSync('build/tmp', { recursive: true });
const err = async (r, c) => { try { await r.cmd(c); return 'ok'; } catch (e) { return e.message; } };
let r = new Emu(['--listen', 'out']);
await r.cmd('ping'); await r.wait(2500, false);
check(/ scope( |$)/.test((await r.cmd('caps'))[0]), '!caps: scope');
check(/live 1 first/.test(await err(r, 'scope 1')) && /0 or 1/.test(await err(r, 'scope 2')), 'refused without the data, and for anything but 0 and 1');
await r.put('BACKLIGHT', 'ALWAYS');
r.say('SIG 14554500 200 5');                             // a signal beside the frequency: 145.520 and two steps of 12.5 kHz
const rates = {};
for (const dual of ['OFF', 'ON']) {
  await r.put('DUAL WATCH', dual);
  for (const view of ['SCOPE VIEW', 'SINGLE VFO', 'SPLIT VIEW']) {
    const name = `${view}, dual watch ${dual}`;
    await r.put('VIEW', view); await r.cmd('live 1'); await r.wait(5000);
    const pic = await r.lcd(), off = await r.rate(4000);
    r.ls = [];
    check(await err(r, 'scope 1') === 'ok', `${name}: scope 1`);
    const on = await r.rate(6000), pic1 = await r.lcd(), s = r.ls.at(-1) ?? [];
    rates[name] = on;
    if (view === 'SCOPE VIEW') check(Math.abs(on - off) < 0.35, `${name}: as before, ${off.toFixed(2)} and ${on.toFixed(2)} bursts a second`);
    else {
      check(off === 0 && Math.abs(on - rates[`SCOPE VIEW, dual watch ${dual}`]) < 0.35, `${name}: ${off} bursts a second without, ${on.toFixed(2)} with it`);
      const diff = [];
      for (let i = 0; i < 65536; i += 4) if (pic.slice(i, i + 4) !== pic1.slice(i, i + 4)) diff.push(i / 4);
      check(!diff.length && pic.length === 65536, `${name}: the radio's screen is the same to the pixel` + (diff.length ? `: not ${diff.length}, rows ${Math.min(...diff) >> 7} to ${Math.max(...diff) >> 7}` : ''));
      check(s[0] === '2' && s[6]?.length === 42 && s[1] === '23' && s[6][23] > s[6][20], `${name}: ~LS has the spectrum: ${s.slice(0, 7).join('|')}`);
      check((await r.cmd('state'))[0].includes('screen MAIN') && await r.cmd('live') !== null, `${name}: nothing else`);
    }
    await r.cmd('scope 0');
    if (view !== 'SCOPE VIEW') { await r.wait(300); check(await r.rate(3000) === 0 && r.ls.at(-1)[0] === '0', `${name}: scope 0 ends it`); }
  }
}
await r.put('DUAL WATCH', 'OFF');
// a station heard: the wave, and no sweep
await r.cmd('live 1'); await r.cmd('scope 1'); await r.wait(3000);
r.ls = []; r.say('RX 1'); await r.wait(1200);
const heard = await r.rate(2500);
check(heard === 0 && r.ls.at(-1)?.[0] === '1', `a station: ${heard} bursts, ~LS ${r.ls.at(-1)?.[0]}`);
r.say('RX 0'); await r.wait(4000);
check(r.ls.at(-1)[0] === '2' && await r.rate(3000) > 1, 'gone: the spectrum again');
// Listen beside it
const lines = [];
for (const c of ['scope 0', 'scope 1']) {
  await r.cmd('audio 1'); await r.cmd(c); await r.wait(1500);
  const quiet = await r.rate(3000);
  r.say('RX 1'); await r.wait(1000); r.sound = 0; await r.wait(3000); lines.push(r.sound);
  r.say('RX 0'); await r.wait(3500);
  check(c === 'scope 0' ? quiet === 0 : quiet > 2, `the sound by cable on, ${c}: ${quiet.toFixed(2)} bursts a second with nothing heard`);
}
check(lines[0] > 30 && Math.abs(lines[1] - lines[0]) < 4, `and with a station as many lines of sound with it as without: ${lines}`);
await r.cmd('audio 0');
// the end by itself
await r.cmd('live 1');
check(await r.rate(2500) === 0, '!live 1 ends it, until it is said again');
await r.cmd('scope 1'); await r.wait(2000);
check(await r.rate(3000, false) > 1, 'on again');
await r.wait(3000, false);
check(await r.rate(3000, false) === 0, '5 s without !live: over');
await r.cmd('live 1'); await r.cmd('scope 1'); await r.wait(2000); await r.cmd('live 0');
check(await r.rate(2500, false) === 0, '!live 0: over');
// in the dark
await r.put('BACKLIGHT', '5S'); await r.cmd('live 1'); await r.cmd('scope 1'); await r.wait(9000);
check(await r.rate(3000) > 1, 'with the backlight off it goes on');
r.end();
console.log(bad ? `scope_emu: ${bad} FAILED` : 'scope_emu: all passed');
process.exit(bad ? 1 : 0);
