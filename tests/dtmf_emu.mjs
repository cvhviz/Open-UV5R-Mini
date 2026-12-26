// DTMF heard, in the built image in the emulator: one digit alone is not shown (voice or noise the decoder took for a
// tone pair), a code of three or more is, at the right of the bottom line in a second color, with the RX time kept at
// the left; when the signal ends the code stays alone for the hang time. The screens are written to build/ui/dtmf_*.hex.
//   node tests/dtmf_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, putSetting } from '../web/lib/settings.js';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
mkdirSync('build/ui', { recursive: true });

class Emu extends LineLink {
  constructor() {
    super();
    this.p = spawn('python', ['emu/boot_chain.py', '--isa', '../pi32v2-isa', '--serve', '--lcd'], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l.startsWith('EXT WRITE OUTSIDE')) check(false, l);
      else if (l.startsWith('#lcd ')) { const x = l.split(' ')[2]; if (x !== 'same') this.lcd = x; }
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(10); }
  async row(n = 'VIEW') {
    for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === n) return x;
  }
  async mode(k) { await putSetting(this, (await this.row('DUAL WATCH')).id, k === 2 ? 1 : 0); return (await putSetting(this, (await this.row()).id, k)).value; }
  async shot(name) {
    this.lcd = undefined;
    this.p.stdin.write('LCD\n');
    await this.idle(3);
    if (this.lcd) this.last = this.lcd;
    writeFileSync(`build/ui/dtmf_${name}.hex`, this.last);
    return this.last;
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

// the bottom line's text (rows 118-125): each color but the background, with the first and last x it is at
const px = (hex, x, y) => hex.slice((y * 128 + x) * 4, (y * 128 + x) * 4 + 4);
const colors = hex => {
  const bg = px(hex, 127, 127), m = new Map();
  for (let y = 118; y < 126; y++) for (let x = 0; x < 128; x++) {
    const c = px(hex, x, y);
    if (c === bg) continue;
    const e = m.get(c) || [x, x];
    m.set(c, [Math.min(e[0], x), Math.max(e[1], x)]);
  }
  return m;
};

const r = new Emu();
await r.cmd('ping');
check(await r.mode(1) === 'SINGLE VFO', 'SINGLE VFO');
r.p.stdin.write('RX 1\n');
await r.wait(3000);
await r.shot('rx');                    // the squelch opens later in the emulator than the signal starts
await r.wait(2000);
r.p.stdin.write('DTMF 5\n');
await r.wait(600);
const one = colors(await r.shot('one'));
await r.wait(2500);
r.p.stdin.write('DTMF 7\n');
await r.wait(600);
const more = colors(await r.shot('one_more'));
await r.wait(2500);
r.p.stdin.write('DTMF 123*#\n');
await r.wait(800);
const code = colors(await r.shot('code'));

// the code: two colors, the time ending before x 50, the code from x 54 to the right edge
const [time, dig] = [...code.keys()].sort((a, b) => code.get(a)[0] - code.get(b)[0]);
check(code.size === 2 && code.get(time)[0] < 6 && code.get(time)[1] < 50, 'a code: the RX time is kept at the left');
check(code.size === 2 && code.get(dig)[0] >= 54 && code.get(dig)[1] >= 110, 'and the code at the right in another color');
// a digit alone: the time, and nothing in the code's color
const alone = m => m.has(time) && m.get(time)[1] < 50 && !m.has(dig);   // the signal may be at the right, in its color
check(alone(one), 'one digit alone: not shown');
check(alone(more), 'another digit 3 s later: not shown either');

r.p.stdin.write('RX 0\n');
await r.wait(1000);
const after = colors(await r.shot('after'));
check(after.size === 1 && after.has(dig) && after.get(dig)[0] < 6, 'the signal gone: the code alone for the hang time');
r.end();
console.log(bad ? `dtmf_emu: ${bad} failed` : 'dtmf_emu: all passed');
process.exit(bad ? 1 : 0);
