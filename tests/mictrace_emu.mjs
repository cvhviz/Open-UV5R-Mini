// What the microphone reads while the radio sends (src/app/mictrace.h, ~LTM of app/live.h), in the built image in the emulator, by
// cable and by Bluetooth: nothing goes out while it sends, then a line for each second and one for the whole, also after a long
// transmission in which nobody could keep the data going; and it follows MIC GAIN, which it does not change.
//   node tests/mictrace_emu.mjs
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
  constructor(more) {
    super();
    this.mic = []; this.crash = []; this.tx = []; this.during = 0; this.regs = {};
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--calib', '--af', ...more, '--ext', extImage([], 'build/tmp/mic_ext.bin')], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (this.half) { l = this.half + (l === '.' ? '' : l); this.half = ''; }   // a line sent in part, as in btstall.mjs
      if ((l[0] === '%' || l[0] === '~') && l.endsWith('.')) { this.half = l.slice(0, -1); return; }
      const t = /^#tx (\d+) (\d)/.exec(l), b = /^#bk (\w+) (\w+)/.exec(l);
      if (t) this.tx.push(+t[2]);
      else if (b) this.regs[b[1]] = parseInt(b[2], 16);
      else if (l.startsWith('~LTR')) this.crash.push(l);
      else if (l.startsWith('~LTM')) { this.mic.push(l); this.during += this.tx.at(-1) === 1; }
      else if (l !== '.' && l[0] !== '#' && l[0] !== '~' && l[0] !== '%') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async up() { return Number(/up_ms (\d+)/.exec((await this.cmd('state'))[0])[1]); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) for (let i = 0; i < 8; i++) await this.cmd('ping'); }
  say(l) { this.p.stdin.write(l + '\n'); }
  async reg(n) { this.say('BK ' + n); await this.cmd('ping'); await this.cmd('ping'); return this.regs[n]; }
  async set(n, k) { for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === n) return (await putSetting(this, x.id, typeof k === 'number' ? k : (await readOptions(this, x)).indexOf(k))).value; }
  // sends for so long; the lines after it, as fields
  async send(ms) {
    this.mic = []; this.during = 0;
    this.say(`PTT a ${ms}`);
    await this.wait(ms + 2500);
    return this.mic.map(l => l.slice(5).split('|'));
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
mkdirSync('build/tmp', { recursive: true });
const LEVELS = [200, 3000, 9000, 20000, 40000, 60000];     // each for 10 ms
for (const [way, more] of [['cable', []], ['Bluetooth', ['--ble-link', '--air', '15,6,20']]]) {
  const r = new Emu(more);
  await r.cmd('ping'); await r.wait(3000);
  await r.set('DUAL WATCH', 'OFF');
  r.say('MIC ' + LEVELS.join(' '));
  check(!(await r.send(1500)).length && r.tx.includes(1), `${way}: it sends; with neither the sound nor the data on, no line`);
  await r.cmd('audio 1'); await r.cmd('live 1'); await r.wait(500);
  const said = (await r.cmd('crash'))[0], f = r.crash[0]?.slice(5).split('|') ?? [];
  console.log('      ' + r.crash.join(' ') + '\n      ' + said);
  check(r.crash.length === 1 && f[0] === '0' && +f[14] > 3000 && +f[14] < 6416 && r.crash[0].length <= 115, `${way}: how the last run ended, once as the sound begins; ${f[14]} bytes of stack never used`);
  check(/crash R\|0\|/.test(said), `${way}: and !crash`);
  let m = await r.send(7400);
  console.log(r.mic.map(l => '      ' + l).join('\n'));
  const whole = m.at(-1), secs = m.slice(0, -1);
  check(!r.during, `${way}: nothing goes out while it sends (${r.during})`);
  check(secs.length >= 7 && secs.length <= 8 && secs.every((x, i) => +x[1] === i + 1) && whole?.[1] === '0', `${way}: after 7.4 s of sending ${secs.length} seconds and the whole`);
  check(m.every(x => +x[4] === 200 && +x[6] === 60000 && LEVELS.includes(+x[5]) && +x[5] >= 9000 && +x[5] <= 20000), `${way}: least, middle, most ${whole?.slice(4, 7)}`);
  check(m.every(x => Math.abs(x[7] - 50) < 9 && Math.abs(x[8] - 33) < 9 && Math.abs(x[9] - 33) < 9), `${way}: over 16384, 28672, 32767: ${whole?.slice(7, 10)} %`);
  check(+whole?.[3] >= secs.reduce((n, x) => n + +x[3], 0), `${way}: ${whole?.[3]} readings`);
  check(r.mic.every(l => l.length <= 115), `${way}: no line longer than has room beside the sound: ${Math.max(...r.mic.map(l => l.length))}`);
  const gain = parseInt(whole?.[10], 16);
  check(whole?.[12] === '0' && /^[0-9A-F]{4}$/.test(whole?.[10]) && /^[0-9A-F]{2}$/.test(whole?.[11]), `${way}: REG_7D ${whole?.[10]}, calibration ${whole?.[11]}, MIC GAIN ${whole?.[12]}`);
  if (way === 'cable') {
    const was = await r.set('MIC GAIN', 18);
    m = await r.send(1300);
    check(m.at(-1)?.[12] === '3' && parseInt(m.at(-1)[10], 16) === gain + 3, `MIC GAIN ${was}: REG_7D ${m.at(-1)?.[10]}, ${m.at(-1)?.[12]}`);
    check(+m[0][0] === +whole[0] + 1, 'the next transmission by its number');
  }
  r.end();
}
console.log(bad ? `mictrace_emu: ${bad} FAILED` : 'mictrace_emu: all passed');
process.exit(bad ? 1 : 0);
