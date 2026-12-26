// FM RADIO's title in the built image: the song scrolls to its end and round while the station sends it again and again
// (the radio text cleared and filled four characters at a time, a wrong character now and then), a new song starts at
// its beginning, and one that a station with no radio text passes by in its name is put together and scrolls too.
//   node tests/fmtitle_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
mkdirSync('build/tmp', { recursive: true });
mkdirSync('build/ui', { recursive: true });

class Emu extends LineLink {
  constructor(rds) {
    super();
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--lcd', '--fmplay', '--rds', rds], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l.startsWith('#lcd ')) { const x = l.split(' ')[2]; if (x !== 'same') this.lcd = x; }
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  say(l) { this.p.stdin.write(l + '\n'); }
  async write(b) { this.say(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.cmd('ping'); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 250); }
  async set(n, w) { for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === n) return putSetting(this, x.id, (await readOptions(this, x)).indexOf(w)); }
  async shot(name) {
    this.say('LCD');
    await this.cmd('ping'); await this.cmd('ping');
    if (name) writeFileSync(`build/ui/fmtitle_${name}.hex`, this.lcd);
    return this.lcd;
  }
  end() { this.say('QUIT'); this.p.kill(); }
}
// the title's 16 rows (y 41-56) as columns of black and white, and how far picture b is picture a moved to the left
const cols = h => [...Array(124).keys()].map(x => [...Array(16).keys()].map(y => parseInt(h.slice(((41 + y) * 128 + x + 2) * 4, ((41 + y) * 128 + x + 2) * 4 + 4), 16) >> 5 & 63).map(g => g > 30 ? 1 : 0).join(''));
const moved = (a, b) => {
  const A = cols(a), B = cols(b);
  for (let d = 0; d <= 60; d++) if (A.slice(d).every((c, i) => c === B[i]) && (d || A.join() === B.join())) return d;
  return -1;                             // another text, or back at the start
};
// follows the title for ms: how many pixels it went on, and how often it did not simply go on
const follow = async (r, ms) => {
  let last = await r.shot(), px = 0, breaks = 0;
  const t = await r.up();
  while (await r.up() - t < ms) {
    await r.wait(150);
    const now = await r.shot(), d = moved(last, now);
    if (d < 0) breaks++; else px += d;
    last = now;
  }
  return { px, breaks };
};
const SONG = 'FLEETWOOD MAC - DREAMS ON 98.7 THE RIVER', NEXT = 'TOM PETTY - RUNNIN DOWN A DREAM ON THE RIVER';
const names = (from, to, list, every) => { const o = []; for (let t = from, i = 0; t < to; t += every, i++) o.push([t, 'PS', list[i % list.length]]); return o; };
const filled = (from, s, gap) => { const o = [[from, 'RT', '']]; for (let i = 4; i < s.length + 4; i += 4) o.push([from + i / 4 * gap, 'RT', s.slice(0, i)]); return o; };
const run = async (name, lines, f) => {
  lines.sort((a, b) => a[0] - b[0]);
  const file = `build/tmp/fmtitle_${name}.txt`;
  writeFileSync(file, lines.map(l => l.join(' ')).join('\n') + '\n');
  const r = new Emu(file);
  await r.cmd('ping');
  await r.set('BACKLIGHT', 'ALWAYS'); await r.set('V/M HOLD', 'FM RADIO');
  await r.key('VM', 900);
  await f(r);
  r.end();
};

// a name that passes words by, and the same radio text cleared and sent again every 5 s with a wrong character between
const rt = [];
for (let t = 500; t < 45000; t += 5000) {
  rt.push(...filled(t, SONG, 90));
  rt.push([t + 2600, 'RT', SONG.replace('DREAMS', 'DR#AMS')], [t + 3100, 'RT', SONG]);
}
rt.push(...filled(46000, NEXT, 90));
await run('again', [...names(300, 70000, ['NOW', 'PLAYING', '98.7', 'RIVER'], 2000), ...rt], async r => {
  await r.wait(11000);
  const a = await follow(r, 16000);
  await r.shot('again');
  check(a.px > 300 && a.breaks <= 1, `the same text sent again and again: ${a.px} pixels on in 16 s, broken ${a.breaks} times`);
  await r.wait(24000);
  await r.shot('next');
  const b = await follow(r, 6000);
  check(b.px > 90, `the next song scrolls: ${b.px} pixels on in 6 s`);
});
// no radio text: the song a word at a time in the name, and a letter at a time
await run('words', names(300, 60000, ['QUEEN', 'BOHEMIAN', 'RHAPSODY', 'ON', 'WXRT', '93.1'], 1500), async r => {
  await r.wait(22000);
  await r.shot('words');
  const a = await follow(r, 8000);
  check(a.px > 130, `no radio text, the name a word at a time: ${a.px} pixels on in 8 s`);
});
const LONG = 'THE POLICE - ROXANNE ON WXRT   ';
await run('letters', names(300, 60000, [...LONG].map((_, i) => (LONG + LONG).slice(i, i + 8)), 500), async r => {
  await r.wait(36000);
  await r.shot('letters');
  const a = await follow(r, 8000);
  check(a.px > 130, `the name a letter at a time: ${a.px} pixels on in 8 s`);
});
console.log(bad ? `fmtitle_emu: ${bad} failed` : 'fmtitle_emu: all passed');
process.exit(bad ? 1 : 0);
