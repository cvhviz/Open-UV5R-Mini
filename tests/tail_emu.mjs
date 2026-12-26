// The squelch tail, both ways, in the emulator. Heard: from the end of the other station to the speaker muted, with the chip's
// squelch bit closing 0 to 250 ms late (SQHOLD), a strong and a weak one; and a short dip in a voice is not taken for the end.
// Sent: from PTT let go to the transmitter off, with TAIL ELIM off and on.
//   node tests/tail_emu.mjs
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
  constructor() {
    super();
    this.ev = [];
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--calib', '--af', '--ext', extImage([], 'build/tmp/tail_ext.bin')], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      const m = /^#(af|sig|tx|ptt) (\d+) (\d+)/.exec(l);
      if (m) this.ev.push({ what: m[1], ms: +m[2], n: +m[3] });
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async up() { return Number(/up_ms (\d+)/.exec((await this.cmd('state'))[0])[1]); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) for (let i = 0; i < 8; i++) await this.cmd('ping'); }
  say(l) { this.p.stdin.write(l + '\n'); }
  async set(n, what) {
    for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === n) {
      const o = await readOptions(this, x);
      return (await putSetting(this, x.id, o.indexOf(what))).value;
    }
  }
  last(what, n, from = 0) { return this.ev.slice(from).find(e => e.what === what && (n === undefined || e.n === n))?.ms; }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
mkdirSync('build/tmp', { recursive: true });
const r = new Emu();
await r.cmd('ping'); await r.wait(3000);
await r.set('DUAL WATCH', 'OFF');
// level: REG_67, half dB: 180 is -70 dBm, 130 is -95, nothing is 60
const heard = async (late, level) => {
  r.say(`SQHOLD ${late}`); r.say(`RX 1 ${level}`); await r.wait(900);
  const from = r.ev.length;
  r.say('RX 0'); await r.wait(600);
  return r.last('af', 0, from) - r.last('sig', 0, from);
};
const most = { strong: [45, 60, 60, 60], weak: [45, 60, 60, 60] };
for (const [name, level] of [['strong', 180], ['weak', 86]]) {
  const got = [];
  for (const late of [0, 30, 120, 250]) got.push(await heard(late, level));
  check(got.every((ms, i) => ms <= most[name][i]), `a ${name} station ends, the chip's squelch 0, 30, 120 and 250 ms late: muted after ${got.join(', ')} ms`);
}
{                                                     // 20 ms gone out of a voice, ten times
  r.say('SQHOLD 250'); r.say('RX 1 180'); await r.wait(900);
  const from = r.ev.length;
  for (let i = 0; i < 10; i++) { r.say('RX 1 120'); r.say('RX 1 180'); await r.wait(100); }
  check(r.last('af', 0, from) === undefined, 'a dip of a tick or two is not muted');
  r.say('RX 0'); await r.wait(600);
}
for (const [elim, least, limit] of [['OFF', 130, 200], ['ON', 230, 300]]) {
  await r.set('TAIL ELIM', elim);
  const from = r.ev.length;
  r.say('PTT a 700');
  await r.wait(1800);
  const ms = r.last('tx', 0, from) - r.last('ptt', 0, from);
  check(ms >= least && ms <= limit, `TAIL ELIM ${elim}: the transmitter is off ${ms} ms after PTT is let go`);
}
r.end();
console.log(bad ? `${bad} wrong` : 'all right');
process.exit(bad ? 1 : 0);
