// The first key on a dark screen only lights it (personal build; app.c APP_Tick, after key_event) in the built image in
// the emulator (emu/boot_chain.py --serve --pins --lcd --texts --calib --tones). Port B bit 7 is the backlight. The keys here are the
// radio's own (the emulator's KEY n ms: the keypad's reading), not the PC's (!key), which act at once while awake.
//   dark by the backlight's time-out: a digit, UP, MENU, EXIT, the side keys, a hold, UP held, a double press and F
//   then a key change nothing but the light; the next press acts; PTT transmits at the first press; a lit screen acts on the
//   first press; BACKLIGHT ALWAYS never swallows; LIGHT ON RX OFF; the sleep warning and the sleep; the key lock;
//   inside FM RADIO; a DTMF digit and the 1750 Hz burst late in a long transmission go out; AUTO LOCK counts from the
//   press that lit the screen; a moving scan on a dark screen; BRIGHTNESS 10%; the sleep warning on a screen that was
//   lit, and the warning ended by SLEEP OFF.
//   node tests/darkkey_emu.mjs          (eight minutes: it waits for the sleep; DARKKEY_DIR=build/x: another build)
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); return ok; };
const BACK = 1 << 7;
const K = { EQ: 0, VM: 2, AB: 3, LAMP: 4, MENU: 5, UP: 6, DOWN: 7, EXIT: 8, 1: 9, 2: 10, 3: 11, '*': 12, 4: 13, 5: 14, 6: 15,
            0: 16, 7: 17, 8: 18, 9: 19, '#': 20 };
class Emu extends LineLink {
  constructor() {
    super();
    this.pb = 0;
    this.texts = [];
    this.tx = 0;                              // how often the BK4819 was put in transmit (REG_30 = 0xC1FE)
    this.tones = 0;                           // writes that start a tone (REG_70 or REG_71, not 0)
    this.onEvent = e => { if (e.startsWith('pb ')) this.pb = parseInt(e.slice(3), 16); };
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--pins', '--lcd', '--texts', '--calib', '--tones',
                           ...(process.env.DARKKEY_DIR ? ['--dir', process.env.DARKKEY_DIR] : [])],
                   { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l === '.') return;
      if (l.startsWith('EXT WRITE OUTSIDE')) check(false, l);
      else if (l.startsWith('#lcd ')) { const x = l.split(' ')[2]; if (x !== 'same') this.lcd = x; }
      else if (l.startsWith('#tone ')) { const w = l.split(' '); this.tx += w[2] === '30' && w[3] === 'C1FE'; this.tones += (w[2] === '70' || w[2] === '71') && w[3] !== '0000'; }
      else if (l.startsWith('#text ')) this.texts.push(l.slice(6).split(' ').slice(2).join(' '));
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
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 200); }      // from the PC
  async press(k, ms = 120, after = 300) { this.line(`KEY ${K[k]} ${ms}`); await this.wait(ms + after); }   // the keypad
  async home() { for (let i = 0; i < 5 && !/screen MAIN(?! app)/.test(await this.state()); i++) await this.key('EXIT'); }
  async row(n) { for (const s of (await readConf(this)).sections) { const r = (await readSection(this, s.id)).find(x => x.name === n); if (r) return r; } return null; }
  async set(name, what) {
    const r = await this.row(name);
    if (!check(r, `${name}: a setting`))
      return;
    const got = await putSetting(this, r.id, (await readOptions(this, r)).indexOf(what));
    check(got.value === what, `${name}: ${got.value}`);
  }
  async tune(f) { for (const c of f) await this.key(c); await this.wait(1700); }
  // PTT-A held for ms, once: whether the radio transmitted (it does not answer the link while it does)
  // key: [k, at, ms], a keypad key that goes down at ms into it (the radio reads no line while it transmits)
  async ptt(ms, key) {
    this.tx = this.tones = 0;
    if (key)
      this.line(`KEY ${K[key[0]]} ${key[2]} ${key[1]}`);
    this.line('PTT a ' + ms);
    await this.idle(50);
    await this.wait(ms + 500);
    return this.tx > 0;
  }
  async rx(on) { this.line('RX ' + on); await this.idle(5); }
  async shot() { this.line('LCD'); await this.idle(3); return this.lcd; }
  // what a key could change: the screen and what is on it, the frequency, the mode, transmit
  async snap() { return (await this.state()).replace(/ rssi .*? (quiet|carrier)/, '').replace(/ up_ms.*/, '') + ' ' + await this.shot(); }
  end() { this.line('QUIT'); this.p.kill(); }
}

const r = new Emu();
const back = () => (r.pb & BACK) !== 0;
const what = s => s.split(' ').slice(0, -1).join(' ');     // a snap without the picture
const dark = async () => { await r.wait(7000); return !back(); };
await r.state();
await r.wait(3000);
await r.home();
await r.set('BACKLIGHT', '5S');
await r.set('BAT SAVE', 'OFF');
await r.set('SLEEP', 'OFF');
await r.set('VIEW', 'SINGLE VFO'); await r.set('DUAL WATCH', 'OFF');        // the state's frequency is the one the keys change

// each key, tapped on a dark screen: the light and nothing else
for (const k of ['5', 'UP', 'DOWN', 'MENU', 'EXIT', 'LAMP', 'EQ', 'AB', 'VM', '#', '*']) {
  const ok = await dark();
  const s0 = await r.snap();
  r.texts.length = 0;
  await r.press(k, 120, 700);                // 700 ms: past the wait for = DOUBLE
  const s1 = await r.snap();
  check(ok && back() && s1 === s0 && !r.texts.length,
        `dark, ${k}: lit, nothing else (${what(s0)} -> ${what(s1)}${s1 === s0 ? '' : ', the picture or the state changed'}${r.texts.length ? ', printed ' + r.texts.join('|') : ''})`);
  await r.home();
}

// held, repeated, pressed twice
const freq = async () => /freq (\S+)/.exec(await r.state())[1];
for (const [k, ms, name] of [['MENU', 900, 'MENU held (HEARD)'], ['#', 900, '# held (F lock)'], ['UP', 2000, 'UP held (it repeats)'],
                             ['EQ', 900, '= held (MONITOR)'], ['LAMP', 900, 'the lamp key held (LAMP HOLD: the light)'], ['*', 1500, '* held (the key lock)']]) {
  const ok = await dark();
  const s0 = await r.snap();
  await r.press(k, ms, 700);
  await r.wait(1000);
  const s1 = await r.snap();
  check(ok && back() && s1 === s0, `dark, ${name}: lit, nothing else (${what(s0)} -> ${what(s1)})`);
  if (k === '#' && s1 !== s0) { await r.key('EXIT'); await r.tune('145520'); }   // old behavior: a scan runs
  if (k === '*' && s1 !== s0) await r.press('*', 1500);
  await r.home();
}
check((await r.row('SLEEP'))?.value === 'OFF' && !(await r.row('KEY LOCK'))?.value?.includes('ON'), 'the keys are not locked');
{
  const ok = await dark();
  const f0 = await freq();
  await r.press('UP', 120, 150);
  await r.press('UP');
  const f1 = await freq();
  await r.press('UP');
  const f2 = await freq();
  check(ok && f1 !== f0 && f2 !== f1, `dark, UP three times: the second and the third act (${f0} -> ${f1} -> ${f2})`);
  await r.tune('145520');
}
{
  // = twice is = DOUBLE (FREQ COPY) on a lit screen; on a dark one the first = is no half of it, the second is = PRESS (SCAN)
  await r.press('EXIT');
  await r.press('EQ', 100, 100);
  await r.press('EQ', 100, 900);
  check((await r.state()).includes('screen TSCAN'), 'lit, = twice: FREQ COPY: ' + what(await r.snap()));
  await r.home();
  const ok = await dark();
  const f0 = await freq();
  await r.press('EQ', 100, 100);
  await r.press('EQ', 100, 900);
  await r.wait(1500);
  const s = await r.state();
  check(ok && s.includes('screen MAIN') && await freq() !== f0, `dark, = twice: no double press, the second = scans (${f0} -> ${await freq()}): ${s}`);
  await r.key('EXIT');                       // the scan stops where it is
  await r.home();
  await r.tune('145520');
  check(await freq() === '145.520', 'tuned back: ' + await freq());
}
{
  // # is F, and F then 0 is FM RADIO
  await r.press('EXIT');
  await r.press('#');
  await r.press('0');
  check((await r.state()).includes('app FM'), 'lit, # then 0: FM RADIO: ' + await r.state());
  await r.home();
  const ok = await dark();
  await r.press('#');
  await r.press('0');
  check(ok && !(await r.state()).includes(' app '), 'dark, # then 0: the # was no F, 0 is a digit: ' + await r.state());
  await r.key('EXIT');                       // the digit is dropped
  await r.home();
}

// the next press acts, and a lit screen acts on the first
check(await dark(), 'dark again');
await r.press('MENU');
check(back() && (await r.state()).includes('screen MAIN'), 'dark, MENU: lit, the main screen');
await r.press('MENU');
check((await r.state()).includes('screen MENU'), 'MENU again: the menu: ' + await r.state());
await r.press('EXIT');
check((await r.state()).includes('screen MAIN'), 'lit, EXIT at the first press: the main screen');
await r.wait(3000);
await r.press('MENU');
check((await r.state()).includes('screen MENU'), 'lit (3 s after a key, BACKLIGHT 5S), MENU at the first press: the menu');
await r.wait(7000);                          // the menu stays (its time-out is longer), dark
check(!back() && (await r.state()).includes('screen MENU'), 'the menu, dark');
await r.press('EXIT');
check(back() && (await r.state()).includes('screen MENU'), 'dark in the menu, EXIT: lit, still the menu');
await r.press('EXIT');
check((await r.state()).includes('screen MAIN'), 'EXIT again: the main screen');

// PTT is no key: it transmits at the first press
check(await dark(), 'dark again');
check(await r.ptt(400) && back() && !r.tones, 'dark, PTT pressed once: it transmits, lit, no tone');
await r.wait(1500);
check(/ RX /.test(await r.state()), 'PTT let go: receive');
await r.press('MENU');
check((await r.state()).includes('screen MENU'), 'a key after it (lit by PTT) acts at the first press');
await r.home();

// A long transmission: the backlight's 5 s run out in it (PTT lights the screen only when it goes down). A digit or =
// pressed then is a DTMF tone or the 1750 Hz burst, and it goes out.
for (const [k, at] of [['5', 1500], ['5', 7000], ['EQ', 7000], ['#', 7000]]) {
  const ok = await dark();
  const tx = await r.ptt(9000, [k, at, 500]);
  check(ok && tx && r.tones > 0, `dark, PTT held 9 s, ${k} pressed ${at} ms in: its tone is sent (${r.tones} writes of REG_70/71)`);
  await r.wait(1500);
  await r.home();
  await r.key('EXIT');
}
check(/ RX /.test(await r.state()) && await freq() === '145.520', 'after them: receive, the frequency as it was: ' + await r.state());
{
  // after a long one with no key the screen is dark, and the rule holds: the first key only lights it
  const ok = await dark();
  const tx = await r.ptt(8000);
  await r.wait(300);
  check(ok && tx && !back() && !r.tones, 'dark, PTT held 8 s, no key: transmitted, no tone, the screen dark after it');
  await r.press('MENU');
  check(back() && (await r.state()).includes('screen MAIN'), 'dark after the transmission, MENU: lit, the main screen');
  await r.press('MENU');
  check((await r.state()).includes('screen MENU'), 'MENU again: the menu');
  await r.home();
}

// AUTO LOCK (15 s with no key): the press that only lit the screen starts its time again
await r.set('AUTO LOCK', 'ON');
await r.press('EXIT');
await r.wait(12500);
{
  const d = !back();
  r.texts.length = 0;
  await r.press('MENU', 120, 100);           // about 13 s after the last key: lights only
  check(d && back() && (await r.state()).includes('screen MAIN'), 'AUTO LOCK, dark 13 s after the last key, MENU: lit, the main screen');
  await r.wait(3000);                        // a look at the screen: 16 s after the last key that acted
  await r.press('MENU');
  check((await r.state()).includes('screen MENU') && !r.texts.some(t => /LOCK/.test(t)),
        'MENU 3 s later: the menu, not KEYS LOCKED: ' + await r.state() + ' ' + r.texts.filter(t => /LOCK/.test(t)).join('|'));
  await r.home();
  await r.set('AUTO LOCK', 'OFF');
  if ((await r.row('KEY LOCK'))?.value?.includes('ON')) await r.press('*', 1500);
  await r.home();
}

// A moving scan does not keep the screen lit. On a dark screen the first key only lights it and the scan goes on;
// the next key stops it.
{
  await r.press('EXIT');
  await r.press('EQ', 100, 1200);            // = PRESS: SCAN
  const a = await freq(); await r.wait(1000); const b = await freq();
  const ok = await dark();
  await r.press('EXIT');
  const lit = back();
  await r.wait(500);
  const c = await freq(); await r.wait(1000); const d = await freq();
  check(a !== b && ok && lit && c !== d, `scanning on a dark screen, EXIT: lit, the scan goes on (moving ${a !== b}, dark ${ok}, lit ${lit}, ${c} -> ${d})`);
  await r.press('EXIT');
  await r.wait(500);
  const e = await freq(); await r.wait(1000); const f = await freq();
  check(e === f, `EXIT again: the scan stops (${e} -> ${f})`);
  await r.key('EXIT');
  await r.home();
  await r.tune('145520');
  check(await freq() === '145.520', 'tuned back: ' + await freq());
}

// BRIGHTNESS 10% (the backlight is a PWM output then, not the plain pin): lit is lit and dark is dark
await r.set('BRIGHTNESS', '10%');
await r.press('EXIT');
await r.wait(2000);
await r.press('MENU');
check((await r.state()).includes('screen MENU'), 'BRIGHTNESS 10%, lit, MENU at the first press: the menu');
await r.home();
await r.wait(8000);
await r.press('MENU');
check((await r.state()).includes('screen MAIN'), 'BRIGHTNESS 10%, dark, MENU: the main screen');
await r.press('MENU');
check((await r.state()).includes('screen MENU'), 'MENU again: the menu');
await r.home();
await r.set('BRIGHTNESS', '100%');

// a key from the PC acts at once: its user looks at the picture there
check(await dark(), 'dark again');
await r.key('MENU');
check(back() && (await r.state()).includes('screen MENU'), 'dark, MENU from the PC: lit, the menu');
await r.home();

// the backlight dimming out (3/4 s) is not dark yet
{
  let ok = false;
  for (let i = 0; i < 3 && !ok; i++) {
    await r.press('EXIT');
    for (let n = 0; n < 4000 && back(); n++) await r.cmd('ping');   // until its first step down
    ok = !back();
    await r.press('MENU', 120, 0);
  }
  await r.wait(300);
  check(ok && (await r.state()).includes('screen MENU'), 'a key while the backlight dims out acts: ' + await r.state());
  await r.home();
}

// LIGHT ON RX: ON lights the screen for a signal, and a key then acts; OFF leaves it dark, and the key only lights it
check(await dark(), 'dark again');
await r.rx(1);
await r.wait(1000);
check(back(), 'LIGHT ON RX ON: a signal lights the screen');
await r.press('MENU');
check((await r.state()).includes('screen MENU'), 'a key during it acts at the first press');
await r.rx(0);
await r.home();
await r.set('LIGHT ON RX', 'OFF');
check(await dark(), 'dark again');
await r.rx(1);
await r.wait(2000);
check(!back() && /carrier/.test(await r.state()), 'OFF: a signal, the screen dark');
await r.press('MENU');
check(back() && (await r.state()).includes('screen MAIN'), 'dark during a signal, MENU: lit, the main screen');
await r.press('MENU');
check((await r.state()).includes('screen MENU'), 'MENU again: the menu');
await r.rx(0);
await r.home();
await r.set('LIGHT ON RX', 'ON');

// the key lock: the first press shows no note, the next one does
await r.press('EXIT');
await r.press('*', 1500);
check(await dark(), 'locked, dark');
await r.wait(3000);                          // KEYS LOCKED has gone
{
  const s0 = await r.snap();
  r.texts.length = 0;
  await r.press('5');
  check(back() && !r.texts.some(t => /LOCKED/.test(t)) && await r.snap() === s0, 'locked and dark, 5: lit, no note: ' + r.texts.join('|'));
  await r.press('5');
  check(r.texts.some(t => /LOCKED: HOLD \*/.test(t)), '5 again: LOCKED: HOLD *: ' + r.texts.join('|'));
  check(await dark(), 'dark again');
  await r.press('*', 1500);
  await r.press('MENU');
  check((await r.state()).includes('screen MAIN'), 'locked and dark, * held: still locked (MENU does nothing)');
  await r.press('*', 1500);
  await r.press('MENU');
  check((await r.state()).includes('screen MENU'), '* held again: unlocked');
  await r.home();
}

// inside an app: FM RADIO sees nothing of the press
await r.press('EXIT');
await r.press('#');
await r.press('0');
check((await r.state()).includes('app FM'), 'FM RADIO open: ' + await r.state());
await r.wait(3000);
check(await dark(), 'dark in FM RADIO');
for (const k of ['UP', '5', 'MENU', 'EXIT']) {
  if (back()) await dark();
  const s0 = await r.snap();
  await r.press(k, 120, 700);
  const s1 = await r.snap();
  check(back() && s1 === s0, `dark in FM RADIO, ${k}: lit, nothing else (${what(s0)} -> ${what(s1)})`);
}
await dark();
await r.press('EXIT');
check((await r.state()).includes('app FM'), 'dark in FM RADIO, EXIT: still open');
await r.press('EXIT');
check(!(await r.state()).includes(' app '), 'EXIT again: closed: ' + await r.state());
await r.home();

// BACKLIGHT ALWAYS: never dark, every key acts
await r.set('BACKLIGHT', 'ALWAYS');
await r.press('EXIT');
await r.wait(30000);
check(back(), 'BACKLIGHT ALWAYS: lit after 30 s');
await r.press('MENU');
check((await r.state()).includes('screen MENU'), 'and MENU acts at the first press');
await r.home();

// The sleep: its warning blinks the backlight, then the screen is off. A screen that was lit until the blinking began
// (BACKLIGHT ALWAYS) was read a moment ago: the key acts. One that was dark before is dark, in a pulse too.
const steady = async on => { let ok = true; for (let i = 0; i < 12; i++) { await r.wait(250); ok = ok && back() === on; } return ok; };
await r.set('SLEEP', '1 MIN');
await r.press('EXIT');
await r.wait(54000);                         // in the warning's last 10 s
await r.press('MENU');
check(back() && (await r.state()).includes('screen MENU'), 'BACKLIGHT ALWAYS, in the sleep warning, MENU at the first press: the menu: ' + await r.state());
await r.home();
await r.press('EXIT');
await r.wait(54000);
await r.set('SLEEP', 'OFF');                 // the warning ends with no key, PTT or signal
check(await steady(true), 'BACKLIGHT ALWAYS, the warning ended by SLEEP OFF: the backlight is on and stays on');
await r.press('MENU');
check((await r.state()).includes('screen MENU'), 'and MENU acts at the first press');
await r.home();
await r.set('BACKLIGHT', '5S');
await r.set('SLEEP', '1 MIN');
await r.press('EXIT');
await r.wait(54000);
await r.press('MENU');
check(back() && (await r.state()).includes('screen MAIN'), 'BACKLIGHT 5S, in the sleep warning, MENU: lit, the main screen');
await r.press('MENU');
check((await r.state()).includes('screen MENU'), 'MENU again: the menu');
await r.home();
await r.press('EXIT');
await r.wait(52000);
{
  let seen = false;
  for (let n = 0; n < 3000 && !(seen = back()); n++) await r.cmd('ping');   // a pulse of the warning
  r.line(`KEY ${K.MENU} 120`);
  await r.wait(420);
  check(seen && back() && (await r.state()).includes('screen MAIN'), `in a pulse of the warning on a screen that was dark (seen ${seen}), MENU: lit, the main screen`);
  await r.press('MENU');
  check((await r.state()).includes('screen MENU'), 'MENU again: the menu');
  await r.home();
}
await r.press('EXIT');
await r.wait(54000);
await r.set('SLEEP', 'OFF');
check(await steady(false), 'BACKLIGHT 5S, the warning on a dark screen ended by SLEEP OFF: the backlight is off and stays off');
await r.press('MENU');
check(back() && (await r.state()).includes('screen MAIN'), 'and MENU only lights it');
await r.home();
await r.set('BACKLIGHT', 'ALWAYS');
await r.set('SLEEP', '1 MIN');
await r.press('EXIT');
await r.wait(68000);
check(!back(), 'a minute: asleep, dark');
await r.press('MENU');
check(back() && (await r.state()).includes('screen MAIN'), 'asleep, MENU: awake, lit, the main screen');
await r.press('MENU');
check((await r.state()).includes('screen MENU'), 'MENU again: the menu');
await r.home();
await r.press('EXIT');
await r.wait(68000);
check(!back(), 'asleep again');
check(await r.ptt(400) && back(), 'asleep, PTT pressed once: it transmits, lit');
await r.wait(1500);
await r.set('SLEEP', 'OFF');
r.end();
console.log(bad ? `darkkey_emu: ${bad} FAILED` : 'darkkey_emu: all passed');
process.exit(bad ? 1 : 0);
