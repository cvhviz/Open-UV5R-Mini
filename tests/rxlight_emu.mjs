// RX LIGHT (personal build; app.c rx_light, sleep_tick) in the built image in the emulator (emu/boot_chain.py --serve
// --pins). The --pins events are the driver's own writes: port B bit 7 is the backlight, bit 9 the green LED.
//   ON (the default): a signal lights a screen whose backlight timed out, and wakes a sleeping radio.
//   STAY DARK: a signal on a dark screen is heard (carrier, green LED, the receiver on) and the backlight stays off,
//   asleep too; a key lights it; a screen that is lit when the signal starts stays lit through it. Kept over power-off.
//   node tests/rxlight_emu.mjs          (some minutes: it waits for the sleep three times)
import { spawn } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { createInterface } from 'node:readline';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); return ok; };
const BACK = 1 << 7, GREEN = 1 << 9;
class Emu extends LineLink {
  constructor(ext) {
    super();
    this.pb = 0;
    this.lit = 0;                             // how often the backlight went on since it was last set to 0 here
    this.onEvent = e => {
      if (e.startsWith('pb ')) {
        const v = parseInt(e.slice(3), 16);
        if (v & BACK && !(this.pb & BACK)) this.lit++;
        this.pb = v;
      }
    };
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--pins', ...(ext ? ['--ext', ext] : [])],
                   { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l === '.') return;
      if (l.startsWith('EXT WRITE OUTSIDE')) check(false, l);
      else this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  line(t) { this.p.stdin.write(t + '\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(10); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 200); }
  async home() { for (let i = 0; i < 5 && !(await this.state()).includes('screen MAIN'); i++) await this.key('EXIT'); }
  async row(n) { for (const s of (await readConf(this)).sections) { const r = (await readSection(this, s.id)).find(x => x.name === n); if (r) return [r, s.name]; } return [null]; }
  async set(name, what) {
    const [r] = await this.row(name);
    if (!check(r, `${name}: a setting`))
      return;
    const got = await putSetting(this, r.id, (await readOptions(this, r)).indexOf(what));
    check(got.value === what, `${name}: ${got.value}`);
  }
  async rx(on) { this.line('RX ' + on); await this.idle(5); }
  // the receiver's share of the time on (REG_30 not 0): all of it awake, a small part in the sleep's duty cycle
  async share(n = 60) {
    let s = 0;
    for (let i = 0; i < n; i++) {
      s += /(?:=|\s)\s*(?:0x)?0000\b/i.test((await this.cmd('bk 30')).join(' ')) ? 0 : 1;
      await this.idle(20);
    }
    return s / n;
  }
  async save(f) { await this.wait(8000); this.line(`EXT ${f}`); await this.idle(5); }
  end() { this.line('QUIT'); this.p.kill(); }
}

const r = new Emu();
const back = () => (r.pb & BACK) !== 0, green = () => (r.pb & GREEN) !== 0;
await r.state();
await r.wait(3000);
await r.home();
{
  const [row, sec] = await r.row('RX LIGHT');
  check(row && sec === 'DISPLAY/SOUND', 'RX LIGHT is in DISPLAY/SOUND: ' + sec);
  check(row?.value === 'ON', 'RX LIGHT is ON on a radio that never set it: ' + row?.value);
  const opts = row ? await readOptions(r, row) : [];
  check(opts.join('|') === 'ON|STAY DARK', 'its two choices: ' + opts.join('|'));
}
await r.set('BACKLIGHT', '5S');
await r.set('BAT SAVE', 'OFF');
await r.set('SLEEP', 'OFF');

// the backlight's time-out
await r.key('EXIT');
check(back(), 'a key: the backlight is on');
await r.wait(7000);
check(!back(), 'BACKLIGHT 5S: off after 7 s');
await r.rx(1);
await r.wait(1000);
check(back() && green() && /carrier/.test(await r.state()), 'ON: a signal lights the dark screen, green LED on');
await r.rx(0);
await r.wait(7000);
check(!back() && !green(), 'the signal over: dark again after 7 s');

await r.set('RX LIGHT', 'STAY DARK');
await r.wait(7000);
check(!back(), 'STAY DARK set, the screen dark');
r.lit = 0;
await r.rx(1);
await r.wait(3000);
check(!back() && !r.lit, 'STAY DARK: a signal leaves the dark screen dark');
check(green() && /carrier/.test(await r.state()), 'the signal is received: carrier, green LED on');
await r.key('EXIT');
check(back(), 'a key during it lights the screen');
await r.wait(8000);
check(back(), 'and it stays lit while the signal lasts (8 s, BACKLIGHT 5S)');
await r.rx(0);
await r.wait(7000);
check(!back(), 'the signal over: dark after 7 s');
await r.key('EXIT');
await r.rx(1);
await r.wait(8000);
check(back(), 'STAY DARK: a screen lit when the signal starts stays lit through it');
await r.rx(0);
await r.wait(7000);
check(!back(), 'and goes dark 5 s after it');

// asleep
await r.set('BACKLIGHT', 'ALWAYS');
await r.set('SLEEP', '1 MIN');
await r.key('EXIT');
check(back() && await r.share(20) > 0.9, 'awake: lit, the receiver on');
await r.wait(68000);
check(!back() && await r.share() < 0.35, 'a minute: asleep, dark, the receiver in its duty cycle');
r.lit = 0;
await r.rx(1);
await r.wait(3000);
check(green() && /carrier/.test(await r.state()), 'STAY DARK asleep: the signal is received (carrier, green LED on)');
check(!back() && !r.lit, 'and the backlight stays off');
check(await r.share(20) > 0.9, 'the receiver is on all the time during it');
await r.rx(0);
await r.wait(3000);
check(!green() && !back() && !r.lit, 'the signal over: green LED off, still dark');
check(await r.share(20) > 0.9, 'the receiver stays on for the answer');
await r.wait(22000);
check(await r.share() < 0.35 && !back() && !r.lit, 'asleep again 15 s after it, never lit');
r.lit = 0;
await r.rx(1);                               // a second signal, from the duty cycle this time
await r.wait(3000);
check(green() && !back() && !r.lit, 'a second signal: heard, dark');
await r.key('EXIT');
check(back(), 'a key during it wakes the screen');
await r.rx(0);
await r.wait(2000);
check(back() && await r.share(20) > 0.9 && (await r.state()).includes('screen MAIN'), 'awake after it, on the main screen');

await r.set('RX LIGHT', 'ON');
await r.key('EXIT');
await r.wait(68000);
check(!back() && await r.share() < 0.35, 'ON: asleep after a minute');
await r.rx(1);
await r.wait(3000);
check(back() && green(), 'ON: a signal wakes the sleeping radio and lights the screen');
await r.rx(0);
await r.wait(22000);
check(!back() && await r.share() < 0.35, 'and it is asleep again soon after');
await r.key('EXIT');

// kept over power-off (MODE_REC byte 25 bit 7)
await r.set('RX LIGHT', 'STAY DARK');
const FILE = 'build/tmp/rxlight_ext.bin';
mkdirSync('build/tmp', { recursive: true });
await r.save(FILE);
r.end();
const k = new Emu(FILE);
await k.cmd('ping');
check((await k.row('RX LIGHT'))[0]?.value === 'STAY DARK', 'kept over power-off: RX LIGHT STAY DARK');
check((await k.row('SCOPE SHOWS'))[0]?.value === 'WAVE' && (await k.row('CALL BREAK-IN'))[0]?.value === 'ALL APPS',
      'the settings in the same byte are as they were');
k.end();
console.log(bad ? `rxlight_emu: ${bad} FAILED` : 'rxlight_emu: all passed');
process.exit(bad ? 1 : 0);
