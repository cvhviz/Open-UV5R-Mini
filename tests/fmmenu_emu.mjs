// The system menu from inside FM RADIO (personal build, 2026-12-20), in the built image in the emulator: MENU with the
// station playing shows the menu over the app, which stays open with the FM receiver as it was (emu/boot_chain.py
// --fmplay reports FMRX_Open, FMRX_Tune and FMRX_Close as "#fmrx" lines: none may come while the menu is up). A
// setting is changed there, EXIT from the first page comes back to FM RADIO, the menu's time-out too. A call takes the
// menu away and is shown over the app (a row being set then is dropped); PTT, another app, a scan, FREQ COPY and a
// programming session on the cable end FM RADIO first. FM RADIO's own station and volume are refused over the link
// while it is open under the menu, as they are on its screen.
//   node tests/fmmenu_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
class Emu extends LineLink {
  constructor() {
    super();
    this.lcd = '';
    this.menu = '';
    this.call = '';
    this.fmrx = [];
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--lcd', '--fmplay'], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (/OUTSIDE/.test(l)) check(false, l);
      else if (l.startsWith('#fmrx ')) this.fmrx.push(l.slice(6));
      else if (l.startsWith('#menu ')) this.menu = l.slice(6);
      else if (l.startsWith('#bar ')) this.call = l.slice(5).split('|')[0];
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
  async until(f, ms) { const t = await this.up(); while (!f() && await this.up() - t < ms) await this.idle(10); return f(); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 250); }
  async home() { for (let i = 0; i < 5 && !(await this.state()).includes('screen MAIN'); i++) await this.key('EXIT'); }
  async row(n) {
    for (const s of (await readConf(this)).sections) {
      const r = (await readSection(this, s.id)).find(x => x.name === n);
      if (r) return r;
    }
  }
  async set(n, what) {
    const r = await this.row(n), o = await readOptions(this, r);
    return (await putSetting(this, r.id, typeof what === 'number' ? what : o.indexOf(what))).value;
  }
  async shot() {                                     // the screen below the top bar (its clock and battery move)
    this.p.stdin.write('LCD\n');
    await this.idle(3);
    return this.lcd.slice(12 * 128 * 4);
  }
  rx(on) { this.p.stdin.write(`RX ${on}\n`); }
  ptt(ms) { this.p.stdin.write(`PTT a ${ms}\n`); }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
const rows = (s, y0, y1) => s.slice((y0 - 12) * 128 * 4, (y1 - 12) * 128 * 4);
const FM = 'app FM_RADIO';
// the first page keeps its row from the last visit: DOWN until the row's own line is the one asked for
const page = async text => {
  for (let i = 0; i < 11 && !r.menu.startsWith(text); i++) await r.key('DOWN');
  check(r.menu.startsWith(text), 'the first page, on ' + text + ': ' + r.menu);
};

const r = new Emu();
await r.cmd('ping');
await r.wait(3000);
await r.home();
await r.set('LAMP PRESS', 'FM RADIO');
const open = async () => {
  await r.home();
  await r.key('LAMP');
  await r.wait(1500);                                // it starts by itself on the first tick
};
const last = () => r.fmrx[r.fmrx.length - 1];

// FM RADIO, playing
await open();
check((await r.state()).includes('screen APP ' + FM), 'FM RADIO is open: ' + await r.state());
check(r.fmrx.length === 1 && r.fmrx[0].startsWith('open '), 'the FM receiver was opened once: ' + r.fmrx.join(', '));
await r.key('9'); await r.key('8'); await r.key('1');
check(last() === 'tune 98100', '981 tunes to 98.1: ' + last());
// MENU while digits are typed still takes them
await r.key('9'); await r.key('9');
await r.key('MENU');
check((await r.state()).includes('screen APP ' + FM) && last() === 'tune 99000', 'typed 99 and MENU: 99.0, still on the app: ' + last());
await r.wait(2500);                                  // the "TUNE" line is gone
const fmScreen = await r.shot();

// MENU: the system menu over it
let n = r.fmrx.length;
await r.key('MENU');
let s = await r.state();
check(s.includes('screen MENU ' + FM), 'MENU: the menu, the app still open: ' + s);
const menu1 = await r.shot();
check(menu1 !== fmScreen, 'the menu is on the screen');
await r.wait(3000);
check(await r.shot() === menu1, 'the app draws nothing over the menu in 3 s');
// into CHANNEL and change a setting with the keys
await page('FREQ, TONES, POWER');
await r.key('MENU');
await r.key('DOWN');                                 // not FREQUENCY, which is typed
const before = r.menu;
await r.key('MENU'); await r.key('UP'); await r.key('MENU');
check(r.menu !== before && (await r.state()).includes('screen MENU ' + FM), `a setting changed with the keys: ${before} -> ${r.menu}`);
await r.key('MENU'); await r.key('DOWN'); await r.key('MENU');          // and back as it was
check(r.menu === before, 'and changed back: ' + r.menu);
// one that acts on the two-way radio: the squelch, saved at once (the BK4819 gets it when FM RADIO is left)
const sq = await r.row('SQUELCH');
check(!!sq, 'SQUELCH is in the menu');
const sqWas = sq.value;
check(await r.set('SQUELCH', 0) === '0' && sqWas !== '0', `SQUELCH ${sqWas} -> 0 with FM RADIO under the menu`);
await r.wait(1500);
check(!r.call && (await r.state()).includes('screen MENU ' + FM) && (await r.state()).includes(' RX '), 'the menu stays, nothing opens: ' + await r.state());
check(await r.set('SQUELCH', sqWas) === sqWas, 'SQUELCH back to ' + sqWas);
// FM RADIO's own station and volume: the app has its copy and would store that again, so the link is told no
for (const name of ['FM RADIO STATION', 'FM RADIO VOLUME']) {
  const row = await r.row(name);
  let why = row ? 'set' : 'no such row';
  try { if (row) await putSetting(r, row.id, 3); } catch (e) { why = e.message; }
  check(/an app is open/.test(why), `${name} over the link with FM RADIO under the menu is refused: ${why}`);
}
// SAVE CH (the row before CHANNEL's last): its note has no main screen to show on, so the row answers and the menu stays
await r.key('UP'); await r.key('UP'); await r.key('UP');
await r.key('MENU'); await r.key('MENU');
s = await r.state();
check(r.menu.startsWith('CHANNEL SAVED') && s.includes('screen MENU ' + FM), 'SAVE CH under FM RADIO: ' + r.menu + ' ' + s);
// a typed item number walks the menu too
await r.key('0'); await r.key('3');
check((await r.state()).includes('screen MENU ' + FM), 'item 03 typed: still the menu over the app');
// EXIT, EXIT: back in FM RADIO
for (let i = 0; i < 4 && (await r.state()).includes('screen MENU'); i++) await r.key('EXIT');
s = await r.state();
check(s.includes('screen APP ' + FM), 'EXIT from the first page: FM RADIO again, not the main screen: ' + s);
check(r.fmrx.length === n, 'the FM receiver was not closed, opened or tuned meanwhile: ' + r.fmrx.slice(n).join(', '));
await r.wait(800);
{
  const now = await r.shot();
  check(rows(now, 12, 62) === rows(fmScreen, 12, 62), 'the frequency window is drawn again as it was (99.0)');
  check(rows(now, 114, 126) === rows(fmScreen, 114, 126), 'and the key line');
}
await r.key('UP');
check(last() === 'tune 99100' && r.fmrx.length === n + 1, 'UP tunes on from where it was: ' + last());

// the menu's time-out comes back to the app as well
await r.set('MENU EXIT', 0);                         // 5 s
n = r.fmrx.length;
await r.key('MENU');
check((await r.state()).includes('screen MENU ' + FM), 'MENU again');
await r.wait(7000);
s = await r.state();
check(s.includes('screen APP ' + FM) && r.fmrx.length === n, 'the menu timed out: FM RADIO, the receiver untouched: ' + s);

// a call while the menu is up: as inside FM RADIO, the app is left for it and shown again after
await r.key('MENU');
await r.key('MENU');
r.rx(1);
check(await r.until(() => r.call, 3000), 'a call with the menu over FM RADIO: ' + r.call);
s = await r.state();
check(s.includes('screen APP ' + FM), 'the menu gives way, the call is shown over the app: ' + s);
check(last() === 'close', 'the FM receiver closed for the call: ' + last());
r.rx(0);
await r.wait(9000);
check(!r.call && (await r.state()).includes('screen APP ' + FM) && last().startsWith('open 99100'), 'FM RADIO goes on after it: ' + last());

// a call while a row of the menu is being set, FM RADIO opened from its row in APPS (EXIT from it goes to the menu):
// the row is dropped, and the menu EXIT comes to is not left in edit with no row
await r.home();
await r.key('MENU');
await page('TIMEOUT, MIC, VOX');
await r.key('DOWN');                                 // APPS
await r.key('MENU');
for (let i = 0; i < 4; i++) {                        // FM RADIO's row
  await r.key('MENU');
  await r.wait(1500);
  if ((await r.state()).includes('screen APP ' + FM)) break;
  await r.key('EXIT');
  await r.key('DOWN');
}
check((await r.state()).includes('screen APP ' + FM), 'FM RADIO opened from its row in APPS: ' + await r.state());
await r.key('MENU');
await page('FREQ, TONES, POWER');
await r.key('MENU');
for (let i = 0; i < 3; i++) await r.key('DOWN');     // the fourth row, a list (WIDE or NARROW)
await r.key('MENU');
{
  let why = 'set';
  try { await r.set('SQUELCH', sqWas); } catch (e) { why = e.message; }
  check(/typing on the radio/.test(why), 'a row is being set (the link is told so): ' + why);
}
r.rx(1);
check(await r.until(() => r.call, 3000), 'a call with a row being set: ' + r.call);
r.rx(0);
await r.wait(9000);
check(!r.call && (await r.state()).includes('screen APP ' + FM), 'FM RADIO goes on after it: ' + await r.state());
await r.key('EXIT');
s = await r.state();
check(s.includes('screen MENU') && !s.includes('app '), 'EXIT from FM RADIO: the menu it was opened from: ' + s);
{
  let why = 'set';
  try { await r.set('SQUELCH', sqWas); } catch (e) { why = e.message; }
  check(why === 'set', 'that menu is not in edit: SQUELCH over the link is ' + why);
}
await open();

// another app from the menu: FM RADIO ends first (ABOUT, then 1: SYSTEM INFO)
await r.wait(2000);
n = r.fmrx.length;
await r.key('MENU');
await page('VERSION, CREDITS');                      // ABOUT
await r.key('MENU');
s = await r.state();
check(s.includes('screen ABOUT ' + FM) && r.fmrx.length === n, 'ABOUT over FM RADIO: ' + s);
await r.key('1');
s = await r.state();
check(s.includes('app SYSTEM_INFO'), 'SYSTEM INFO opens: ' + s);
check(r.fmrx.length === n + 1 && last() === 'close', 'and FM RADIO was closed first: ' + r.fmrx.slice(n).join(', '));
await r.key('EXIT');
s = await r.state();
check(s.includes('screen ABOUT') && !s.includes('app '), 'EXIT from it: ABOUT, no app under it now: ' + s);
await r.home();
check((await r.state()).includes('screen MAIN'), 'and EXIT goes to the main screen');

// the apps' rows in the menu: FM RADIO's own comes back to it as it is, another app ends it first
{
  let own = 0, other = 0;
  for (let i = 0; i < 3 && !(own && other); i++) {
    await open();
    await r.key('MENU');
    await page('TIMEOUT, MIC, VOX');                 // TRANSMIT; APPS is the row after it ("3 APPS")
    await r.key('DOWN');
    check(/^\d+ APPS/.test(r.menu), 'APPS: ' + r.menu);
    await r.key('MENU');
    for (let k = 0; k < i; k++) await r.key('DOWN');
    n = r.fmrx.length;
    await r.key('MENU');
    await r.wait(1000);
    s = await r.state();
    if (s.includes('screen APP ' + FM)) {
      own++;
      check(r.fmrx.length === n, 'FM RADIO\'s own row: back to it, the receiver untouched: ' + r.fmrx.slice(n).join());
    } else {
      other++;
      check(s.includes('screen APP app ') && r.fmrx[n] === 'close', `row ${i + 1} of APPS: FM RADIO closed first, then the app: ${s} ${r.fmrx.slice(n).join()}`);
      await r.key('EXIT');
      s = await r.state();
      check(s.includes('screen MENU') && !s.includes('app '), 'EXIT from it: the menu, with no app under it: ' + s);
    }
  }
  check(own === 1 && other >= 1, `both kinds of row were tried (${own}, ${other})`);
}

// PTT with the menu over FM RADIO: as inside it, FM RADIO is left and the main screen comes
await open();
n = r.fmrx.length;
await r.key('MENU');
check((await r.state()).includes('screen MENU ' + FM), 'MENU over FM RADIO once more');
r.ptt(400);
await r.wait(1500);
s = await r.state();
check(s.includes('screen MAIN') && !s.includes('app ') && last() === 'close', 'PTT: FM RADIO closed, the main screen: ' + s);
await r.wait(1500);

// a scan started from the menu ends FM RADIO too
await open();
n = r.fmrx.length;
await r.key('MENU');
await page('SCAN, RANGE, COPY');
await r.key('MENU');
await r.key('MENU');                                 // its first row starts a scan
await r.wait(500);
s = await r.state();
check(s.includes('screen MAIN') && !s.includes('app ') && r.fmrx.slice(n).join() === 'close', 'SCAN from the menu: FM RADIO closed, the main screen: ' + s + ' ' + r.fmrx.slice(n).join());
await r.key('EXIT');

// a programming session on the cable (CHIRP, the CPS) with the menu over FM RADIO: FM RADIO ends, the main screen comes
await open();
n = r.fmrx.length;
await r.key('MENU');
check((await r.state()).includes('screen MENU ' + FM), 'MENU over FM RADIO for the cable');
r.p.stdin.write('PROGRAMCOLORPROU\n');
r.p.stdin.write('E\n');                              // the session's end
for (let i = 0; i < 6; i++) r.p.stdin.write('\n');
await r.wait(1000);
s = await r.state();
check(s.includes('screen MAIN') && !s.includes('app ') && r.fmrx.slice(n).join() === 'close',
      'a programming session: FM RADIO closed, the main screen: ' + s + ' ' + r.fmrx.slice(n).join());
await r.key('LAMP');
await r.wait(1500);
s = await r.state();
check(s.includes('screen APP ' + FM) && last().startsWith('open '), 'and FM RADIO opens again from its key: ' + s + ' ' + last());
await r.key('EXIT');
r.end();
console.log(bad ? `${bad} failed` : 'all passed');
process.exit(bad ? 1 : 0);
