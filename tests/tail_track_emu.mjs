// The end of a station, and what must not be taken for it, from a receiver's readings played one by one (emu/boot_chain.py TRACK):
// RSSI, noise, glitch and the chip's squelch bit each 10 ms. For each: how long the noise is heard after the station has gone, and
// how much of the station itself is muted.
// On the user's radio (sound logs of 2026-12-24, firmware 1.3 to 1.5) the hiss after a strong station lasted 240 to 320 ms, to the
// closing of the squelch: an empty channel reads more there (-102 dBm) than squelch 3 opens at (-112), so it passed for a carrier.
// The readings here are made up; that radio's own are in tests/squelch_levels_host.c.
//   node tests/tail_track_emu.mjs [name]      REPORT=1: say the numbers, fail nothing
//   TRACE=file node tests/tail_track_emu.mjs  one track of your own (JSON, as TRACK has it), such as a radio's (~LT, app/live.h)
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { extImage } from './userbuild.mjs';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const only = process.argv[2], report = !!process.env.REPORT;
const check = (ok, what) => { bad += !ok && !report; console.log((ok ? 'ok    ' : report ? '      ' : 'FAIL  ') + what); };
class Emu extends LineLink {
  constructor() {
    super();
    this.ev = [];
    this.lt = [];
    this.regs = {};
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--calib', '--af', '--ext', extImage([], `build/tmp/track_ext${process.env.SEED ?? ''}.bin`)], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      const m = /^#(af|sig) (\d+) (\d+)/.exec(l), b = /^#bk (\w+) (\w+)/.exec(l);
      if (m) this.ev.push({ what: m[1], ms: +m[2], n: +m[3] });
      else if (b) this.regs[b[1]] = parseInt(b[2], 16);
      else if (l.startsWith('~LT')) this.lt.push(l);
      else if (l !== '.' && l[0] !== '#' && l[0] !== '%') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async up() { return Number(/up_ms (\d+)/.exec((await this.cmd('state'))[0])[1]); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) for (let i = 0; i < 8; i++) await this.cmd('ping'); }
  say(l) { this.p.stdin.write(l + '\n'); }
  async reg(r) { this.say('BK ' + r); await this.cmd('ping'); await this.cmd('ping'); return this.regs[r]; }
  async set(n, what) {
    for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === n) {
      const o = await readOptions(this, x);
      return (await putSetting(this, x.id, o.indexOf(what))).value;
    }
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
mkdirSync('build/tmp', { recursive: true });
const r = new Emu();
await r.cmd('ping'); await r.wait(3000);
await r.set('DUAL WATCH', 'OFF');
const sq = await r.reg('78'), OPEN = sq >> 8, CLOSE = sq & 0xFF, LOUD = (await r.reg('4f')) >> 8 & 0x7F;
console.log(`squelch: opens at RSSI ${OPEN}, closes at ${CLOSE}; closes over noise ${LOUD}`);

// ---- the readings. at(ms since the station came): [rssi, noise, glitch, squelch bit]
let seed = Number(process.env.SEED ?? 7);
const rnd = (a, b) => { seed = (seed * 1103515245 + 12345) % 2147483648; return a + Math.floor(seed / 2147483648 * (b - a + 1)); };
const FLOOR = 60, HISS = LOUD + 24;                        // nothing there: the level, and the noise
const nothing = () => [FLOOR + rnd(-3, 3), HISS + rnd(-5, 5), 180 + rnd(-40, 40), 0];
const late = (ms, t) => t < ms ? 1 : 0;                    // the chip's verdict, so much after the end
// on: how long it sends; station(t), gone(t since the end); wait: the time after it
function track(on, station, gone, wait = 700) {
  const out = [];
  for (let t = 0; t < 1500; t += 10) out.push([t, ...nothing(), 0]);
  for (let t = 0; t < on; t += 10) out.push([1500 + t, ...station(t), 1]);
  for (let t = 0; t < wait; t += 10) out.push([1500 + on + t, ...gone(t), 0]);
  return out;
}
const voice = (rssi, noise, jitter = 2) => () => [rssi + rnd(-jitter, jitter), noise + rnd(-3, 3), 20 + rnd(-8, 8), 1];
const hiss = (rssi, ms) => t => [Math.round(rssi(t)), HISS + rnd(-5, 5), 180 + rnd(-40, 40), late(ms, t)];
const down = (from, ms) => t => t >= ms ? FLOOR : from - (from - FLOOR) * t / ms;
const barely = ms => t => [230, LOUD + 5 + rnd(-3, 3), 90 + rnd(-30, 30), late(ms, t)];   // a chip whose noise says less
const strong = voice(230, 12), weak = voice(OPEN + 8, LOUD - 8);
const every = (ms, len, a, b) => t => (t % ms < len && t > 400 ? b : a)(t);
const ENDS = {
  // the user's radio: the noise at once, the chip 100 ms on, and the level no help
  'strong, RSSI stays high': track(1500, strong, hiss(t => 230 - t / 25, 100)),
  'strong, an empty channel reads over the open level': track(1500, strong, hiss(() => OPEN + 20 + rnd(-2, 2), 100)),
  'strong, RSSI falls over 600 ms': track(1500, strong, hiss(down(230, 600), 100)),
  'strong, RSSI stays, the chip 170 ms late': track(1500, strong, hiss(() => 228, 170)),
  'strong, RSSI stays, the noise only a little over the threshold': track(1500, strong, barely(100)),
  'strong, RSSI falls at once': track(1500, strong, hiss(() => FLOOR, 100)),
  'weak, RSSI falls at once': track(1500, weak, hiss(() => FLOOR, 100)),
  'weak, RSSI stays': track(1500, weak, hiss(() => OPEN + 6, 100)),
};
const STAYS = {
  'weak, about the thresholds': track(6000, () => { const n = LOUD - 3 + rnd(-6, 7); return [OPEN + rnd(-4, 6), n, 60 + rnd(-30, 60), 1]; }, hiss(() => FLOOR, 60)),
  'weak, the chip closing now and then': track(6000, t => { const off = t % 700 > 620; return [OPEN + 2 + rnd(-4, 5), LOUD - 2 + (off ? rnd(2, 8) : rnd(-6, 4)), 60 + rnd(-30, 60), off ? 0 : 1]; }, hiss(() => FLOOR, 60)),
  'flutter, 9 a second': track(6000, every(110, 40, voice(170, 18), () => [140 + rnd(-6, 6), LOUD + rnd(2, 10), 110 + rnd(-30, 40), 1]), hiss(() => FLOOR, 60)),
  'deep flutter, 5 a second': track(6000, every(200, 60, voice(170, 18), () => [108 + rnd(-8, 8), HISS + rnd(-6, 2), 170 + rnd(-30, 40), 1]), hiss(() => FLOOR, 60)),
  'a voice with dips of 30 ms': track(6000, every(400, 30, voice(200, 14), nothing_open), hiss(() => FLOOR, 60)),
  'strong, loud syllables over the threshold': track(6000, every(500, 160, voice(230, 14), () => [230 + rnd(-2, 2), LOUD + rnd(0, 9), 90 + rnd(-30, 60), 1]), hiss(() => FLOOR, 60)),
  'the same, the chip closing in them': track(6000, every(500, 100, voice(230, 14), () => [230 + rnd(-2, 2), LOUD + rnd(1, 9), 90 + rnd(-30, 60), 0]), hiss(() => FLOOR, 60)),
  'fading away over 3 s': track(5000, t => { const f = Math.max(0, t - 1500) / 3000; return [Math.round(200 - (200 - OPEN) * Math.min(1, f)) + rnd(-3, 3), Math.round(14 + (LOUD - 4 - 14) * Math.min(1, f)) + rnd(-3, 3), 40 + rnd(-10, 20), 1]; }, hiss(() => FLOOR, 60)),
};
function nothing_open() { const n = nothing(); n[0] += 20; n[3] = 1; return n; }

// the hiss heard after the end, and what of the station is not: muted while it sends (from its opening on), and the longest piece
async function play(t) {
  writeFileSync(`build/tmp/track${process.env.SEED ?? ''}.json`, JSON.stringify(t));
  const from = r.ev.length;
  r.say(`TRACK build/tmp/track${process.env.SEED ?? ''}.json`);
  await r.wait(t.at(-1)[0] + 100);
  r.say('TRACK 0'); await r.wait(400);
  const ev = r.ev.slice(from), on = ev.find(e => e.what === 'sig' && e.n === 1)?.ms, off = ev.find(e => e.what === 'sig' && e.n === 0 && e.ms > on)?.ms;
  const af = ev.filter(e => e.what === 'af' && e.ms >= on), open = af.find(e => e.n)?.ms;
  let lost = 0, longest = 0, cuts = 0, heard = 0;
  for (let i = 0; i < af.length; i++) {
    const a = af[i].ms, b = af[i + 1]?.ms ?? off + 1000;
    if (!af[i].n && a < off && a > open) { const n = Math.min(b, off) - a; lost += n; cuts++; longest = Math.max(longest, n); }
    if (af[i].n) heard += Math.max(0, Math.min(b, off + 1000) - Math.max(a, off));
  }
  return { opened: open - on, lost, longest, cuts, heard };
}
if (process.env.TRACE) {
  const { readFileSync } = await import('node:fs');
  console.log(process.env.TRACE, await play(JSON.parse(readFileSync(process.env.TRACE))));
  r.end();
  process.exit(0);
}
// the most heard after the end, ms
const MOST = { 'weak, RSSI stays': 110, 'weak, RSSI falls at once': 110, 'strong, RSSI stays, the noise only a little over the threshold': 160 };
for (const [name, t] of Object.entries(ENDS)) {
  if (only && !name.startsWith(only)) continue;
  const g = await play(t);
  check(g.heard <= (MOST[name] ?? 60) && !g.cuts, `${name}: ${g.heard} ms of hiss after it` + (g.cuts ? `, and cut ${g.cuts} times before` : ''));
}
// the most of the station muted: in all, and in one piece
// what may be: the first of the deep dips, until it is known to fade; the others are pieces of a dip, where there is no voice, as before 1.7
const LEAST = { 'deep flutter, 5 a second': [40, 40], 'weak, the chip closing now and then': [60, 60], 'a voice with dips of 30 ms': [80, 20],
  // the first loud one of 160 ms, until it is known that they come and go
  'strong, loud syllables over the threshold': [30, 30], 'the same, the chip closing in them': [30, 30] };
for (const [name, t] of Object.entries(STAYS)) {
  if (only && !name.startsWith(only)) continue;
  const g = await play(t), [all, piece] = LEAST[name] ?? [0, 0];
  check(g.lost <= all && g.longest <= piece, `${name}: ${g.lost} ms of ${t.filter(x => x[5]).length * 10} muted, ${g.cuts} times, ${g.longest} ms at most; ${g.heard} ms of hiss after it`);
}
// ---- the same readings back from the radio (~LT, app/live.h), only with the sound on
if (!only || only === 'trace') {
  const lines = async (ms, on) => {
    r.lt = [];
    await r.cmd(`audio ${on ? 1 : 0}`); await r.cmd('live 1');
    for (let t = 0; t < ms; t += 2000) { await r.wait(2000); await r.cmd('live'); }
    return r.lt.map(l => l.slice(3).split('|'));
  };
  const t = track(1500, strong, x => x < 1000 ? hiss(() => 228, 100)(x) : nothing(), 7000);
  writeFileSync(`build/tmp/track${process.env.SEED ?? ''}.json`, JSON.stringify(t));
  r.say(`TRACK build/tmp/track${process.env.SEED ?? ''}.json`);
  const got = await lines(10000, true), kind = k => got.filter(l => l[0] === k);
  const C = kind('C'), O = kind('O'), Q = kind('Q');
  const SET = `${(await r.reg('78')).toString(16)},${(await r.reg('4f')).toString(16)}`.toUpperCase();
  console.log(r.lt.map(l => '      ' + l).join('\n'));
  check(r.lt.every(l => l.length <= 115), `no line longer than has room beside the sound (monitor.c SHORT_LINE), 115: ${Math.max(...r.lt.map(l => l.length))}`);
  check(C.length === 4 && C.every((l, i) => +l[2] === i && l[1] === C[0][1]), `a closing in 4 lines: ${C.map(l => l[2])}`);
  const read = h => h.match(/.{6}/g).map(x => [parseInt(x.slice(0, 2), 16), parseInt(x.slice(2, 4), 16), parseInt(x.slice(4, 6), 16)]);
  const c = C.slice(1).flatMap(l => read(l[3])), end = c.findIndex(x => (x[1] & 127) > LOUD), shut = c.findIndex(x => !(x[1] & 128)), muted = c.findIndex(x => x[2] & 128);
  check(c.length === 48 && +C[0][5] === 48, `with its last 48 readings: ${c.length}`);
  check(end > 0 && c.slice(0, end).every(x => Math.abs(x[0] - 115) < 3 && (x[1] & 127) < 20) && c.slice(end).every(x => x[0] === 114), 'the levels as they were');
  check(shut - end >= 9 && shut - end <= 11 && muted - end >= 2 && muted - end <= 4, `the chip shut ${shut - end} readings after the noise began, the audio was cut after ${muted - end}`);
  check(c.length - shut === 15, `and the state closed 15 readings after the chip: ${c.length - shut}`);
  check(O.length === 2 && O[0][1] === '0' && O[1][1] === '1' && read(O[1][2]).length === 10 && read(O[1][2]).every(x => x[1] & 128 && (x[1] & 127) < 20) && O[0][4] === '0', 'an opening: its first 10 readings');
  check(Q.length >= 1 && +Q[0][3] === 0 && +Q[0][5] >= FLOOR - 3 && +Q[0][5] <= FLOOR + 3 && +Q[0][8] >= HISS - 5 && +Q[0][8] <= HISS + 5
    && +Q[0][4] <= +Q[0][5] && +Q[0][5] <= +Q[0][6] && +Q[0][7] >= HISS - 5 && +Q[0][9] <= HISS + 5, `a quiet second: RSSI ${Q[0]?.slice(4, 7)}, noise ${Q[0]?.slice(7, 10)}, glitch ${Q[0]?.slice(10, 13)}`);
  const set = l => l[0] === 'O' ? l.slice(5, 8) : l[0] === 'C' ? l.slice(9, 12) : l.slice(13, 16);
  check([C[0], O[0], Q[0]].every(l => set(l)[1].startsWith(SET.slice(0, 4)) && set(l)[1].slice(4, 8) !== '0000' && set(l)[1].length === 16 && set(l)[2].length === 18), `each with how the squelch is set: ${set(C[0])}`);
  await r.set('SQUELCH', '0');
  const zero = (await lines(12000, true)).filter(l => l[0] === 'Q');
  check(zero.length >= 2 && zero.every(l => l[13] === '0'), `squelch 0: ${zero.length} quiet lines in 12 s, level ${zero[0]?.[13]}`);
  await r.set('SQUELCH', '3');
  check(!(await lines(8000, false)).length, 'the sound off: none');
  await r.cmd('live 0');
}
r.end();
console.log(bad ? `tail_track_emu: ${bad} FAILED` : 'tail_track_emu: all passed');
process.exit(bad ? 1 : 0);
