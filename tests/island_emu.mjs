// The ISLAND screens in the built image in the emulator: the main screen, the menu's list and its keys, a page of the
// menu and a value changed there, back out with EXIT, and a radio that was set to CLASSIC before. The screens
// are written to build/ui/island_*.hex (RGB565).
//   node tests/island_emu.mjs            all parts at once
//   node tests/island_emu.mjs list       one of them: list, page, main, over, style, names, set1 to set4 (every setting)
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';
import { buildWxAlert, extImage } from './userbuild.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
const PART = process.argv[2];
const FILE = 'build/tmp/island_ext.bin';
mkdirSync('build/tmp', { recursive: true });
mkdirSync('build/ui', { recursive: true });

class Emu extends LineLink {
  constructor(ext) {
    super();
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--lcd', '--calib', '--tones', ...(ext ? ['--ext', ext] : [])], { stdio: ['pipe', 'pipe', 'inherit'] });
    this.p.on('exit', c => { if (!this.over) { console.log(`FAIL  the emulator ended (${c})`); process.exit(1); } });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l.startsWith('EXT WRITE OUTSIDE')) check(false, l);
      else if (l.startsWith('#txlcd ')) this.tx = l.slice(7);
      else if (l.startsWith('#tone ')) { const w = l.split(' '); if (w[2] === '30' && w[3] !== '0000') this.starts?.push([Number(w[1]), Number(w[4])]); }
      else if (l.startsWith('#lcd ')) { const x = l.split(' ')[2]; if (x !== 'same') this.last = x; }
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(10); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 300); }
  async text() { return (await this.cmd('screen')).join('\n'); }
  async shot(name) {
    await this.wait(300);
    this.p.stdin.write('LCD\n');
    await this.idle(3);
    writeFileSync(`build/ui/island_${name}.hex`, this.last);
  }
  async see(name, ...words) {
    await this.shot(name);
    const t = await this.text();
    const miss = words.filter(w => !t.includes(w));
    check(!miss.length, `${name}: ${words.join(', ')}` + (miss.length ? `   missing ${miss.join(', ')} in\n${t}` : ''));
  }
  async save(f) { await this.wait(8000); this.p.stdin.write(`EXT ${f}\n`); await this.idle(5); }
  end() { this.over = true; this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

async function list(r) {
  const opens = async (what, name) => { await r.wait(600); const s = await r.state(); check(s.includes(what), `${name}: ${s}`); };
  const no = async (what, name) => { const x = await r.text(); check(!what.test(x), name + (what.test(x) ? '\n' + x : '')); };
  await r.key('MENU');
  // the first five rows, CHANNEL chosen: what it holds is under them
  await r.see('list', 'MENU', 'CHANNEL', 'HEARD', 'RADIO', 'UTILITIES', 'SETTINGS', 'FREQ, TONES, POWER');
  await no(/WEATHER|FM RADIO|SCAN|TRANSMIT/, 'and no more');
  await r.key('DOWN');
  await r.key('MENU');
  await opens('app HEARD', 'DOWN, MENU: the second row');
  await r.key('EXIT');
  await r.key('DOWN');
  await r.see('list_radio', 'A/B, VIEW, BANKS');
  for (let i = 0; i < 4; i++) await r.key('DOWN');
  await r.see('list_end', 'RADIO', 'UTILITIES', 'SETTINGS', 'SCAN', 'BT LINK', 'WIRELESS LINK');
  await r.key('DOWN');
  await r.see('list_round', 'CHANNEL', 'FREQ, TONES, POWER');
  await r.key('UP');
  await r.see('list_up', 'BT LINK', 'WIRELESS LINK');
  await r.key('*');
  await r.see('list_star', 'HEARD', 'CHANNEL');
  await r.key('0');
  await r.see('list_zero', 'BT LINK', 'WIRELESS LINK');
  await r.key('6');
  await r.see('scan', 'SCAN');
  await no(/UTILITIES/, '6 opens SCAN');
  await r.key('EXIT');
  await r.see('scan_back', 'MENU', 'SCAN, RANGE, COPY');
  await r.key('9');
  await r.see('list_none', 'MENU', 'SCAN, RANGE, COPY');   // no ninth row
  // the apps: in their order, with versions, without HEARD
  await r.key('4');
  await r.see('util', 'UTILITIES', 'FM RADIO', 'WX ALERT', 'V1.8', 'BANKS', 'THEME', 'OPEN', 'EXIT');
  await no(/HEARD|SETTINGS/, 'HEARD is in the menu only');
  await r.key('9');
  await r.see('util_none', 'UTILITIES', 'FM RADIO');
  await r.key('DOWN');
  await r.key('MENU');
  await opens('app WX_ALERT', 'DOWN, MENU: the second app');
  await r.shot('app');
  await r.key('EXIT');
  await r.see('after_app', 'UTILITIES', 'WX ALERT');
  await r.key('2');
  await opens('app WX_ALERT', '2 opens it too');
  await r.key('EXIT');
  await r.key('EXIT');
  await r.see('util_back', 'MENU', 'UTILITIES', "APPS, VERSIONS");
  await r.key('5');
  await r.see('settings_open', 'SETTINGS', 'TRANSMIT', 'BATTERY');
  await r.key('EXIT');
  await r.see('settings_back', 'MENU', 'SETTINGS');
  await no(/TRANSMIT/, 'EXIT: the list');
  await r.key('EXIT');
  await r.see('main2', 'VFO', 'MHZ');
}

async function page(r) {
  await r.key('MENU');
  await r.key('#');
  await r.see('settings', 'SETTINGS', 'TRANSMIT', 'DISPLAY', 'POWER', 'BATTERY', 'SYSTEM');
  check(!/CHANNEL|SCAN|BLUETOOTH|APPS/.test(await r.text()), 'the settings leave out what is in the list');
  await r.key('UP');
  await r.see('settings_end', 'ABOUT');
  await r.key('MENU');
  check((await r.state()).includes('screen ABOUT'), 'ABOUT opens');
  await r.key('EXIT');
  await r.see('after_about', 'SETTINGS', 'ABOUT');
  await r.key('DOWN');
  await r.key('MENU');
  await r.see('transmit', 'TRANSMIT', 'TX TIMEOUT');
  // an item that is OFF or ON is a switch: MENU turns it over at once
  const lock = async () => {
    for (const s of (await readConf(r)).sections) for (const x of await readSection(r, s.id)) if (x.name === 'BUSY LOCK') return x.value;
  };
  await r.key('DOWN');
  await r.see('switch_off', 'BUSY LOCK', 'ON/OFF');
  const was = await lock();
  await r.key('MENU');
  await r.see('switch_on', 'BUSY LOCK', 'ON/OFF');
  check(await lock() !== was, `MENU on BUSY LOCK: ${was} to ${await lock()}`);
  await r.key('MENU');
  check(await lock() === was, 'and back');
  await r.key('EXIT');
  await r.see('settings2', 'SETTINGS', 'TRANSMIT', 'POWER');
  for (let i = 0; i < 3; i++) await r.key('DOWN');
  await r.key('MENU');
  await r.see('battery', 'BATTERY', 'EXIT', 'BACK');
  await r.key('MENU'); await r.key('DOWN'); await r.key('5');
  await r.see('battery2', 'BATTERY', 'EXIT', 'BACK');
  await r.key('EXIT');
  await r.see('battery_back', 'SETTINGS', 'BATTERY');
  // left open, the menu closes by itself; it opens with the list again
  await r.key('EXIT');
  await r.see('back', 'SETTINGS');
  check(!/TRANSMIT/.test(await r.text()), 'EXIT from the settings: the list');
  await r.key('3');
  await r.see('radio', 'RADIO', 'VIEW', 'DUAL WATCH');
  await r.key('EXIT');
  await r.key('1');
  await r.see('channel', 'CHANNEL', 'FREQUENCY');
  for (let i = 0; i < 5; i++) await r.key('DOWN');
  await r.see('squelch', 'SQUELCH');
  await r.key('MENU');
  await r.see('edit', '<', '>');
  await r.key('UP');
  await r.see('edited', '<', '>');
  await r.key('MENU');
  await r.key('EXIT');
  await r.see('back2', 'CHANNEL');
  check(!/FREQUENCY|SQUELCH/.test(await r.text()), 'EXIT from CHANNEL: the list');
}

async function main(r) {
  await r.see('main', 'VFO', 'MHZ', 'SQ', 'A', 'B');
  for (const c of '1465') await r.key(c);
  await r.see('entry', 'FREQUENCY', '146.5');
  await r.wait(2500);
  await r.key('MENU');
  await r.see('typed', '146.500', 'VFO');      // not `state`: it names the side dual watch is on
  r.p.stdin.write('RX 1\n');
  await r.wait(1500);
  await r.shot('dual_rx');
  // dual watch: heard on the side shown (its rim is green) or on the other (the footer is); green has the most of g
  const px = (x, y) => parseInt(r.last.slice(4 * (y * 128 + x), 4 * (y * 128 + x) + 4), 16);
  const green = c => (c >> 5 & 63) > 30 && (c >> 11) < 12 && (c & 31) < 16;
  check(green(px(0, 40)) !== green(px(0, 90)), 'dual watch: the card of the side heard has a green rim');
  r.p.stdin.write('RX 0\n');
  await r.wait(6000);
  for (const s of (await readConf(r)).sections) for (const x of await readSection(r, s.id))
    if (x.name === 'VIEW') check((await putSetting(r, x.id, 1)).value === 'SINGLE VFO', 'SINGLE VFO'); else if (x.name === 'DUAL WATCH') await putSetting(r, x.id, 0);
  await r.see('single', 'VFO', 'MHZ', 'SQ', 'SIMPLEX');
  r.p.stdin.write('RX 1\n');
  await r.wait(1500);
  await r.see('rx', 'S9+', 'DBM');
  r.p.stdin.write('RX 0\n');
  await r.wait(1500);
  await r.see('heard', 'HEARD');
}

// the menu over FM RADIO, and transmitting
async function over(r) {
  const at = async (what, name) => { const t = await r.state(); check(t.includes(what), `${name}: ${t}`); };
  await r.key('MENU');
  await r.key('4');
  await r.key('1');
  await r.wait(1500);
  await at('screen APP app FM_RADIO', '4, 1: UTILITIES, FM RADIO');
  await r.key('MENU');
  await at('screen MENU app FM_RADIO', 'MENU: the menu over it');
  await r.see('over_fm', 'CHANNEL');
  await r.key('#');
  await r.see('over_settings', 'SETTINGS');
  await r.key('EXIT');
  await r.see('over_back', 'SETTINGS');
  await r.key('EXIT');
  await at('screen APP app FM_RADIO', 'EXIT from the list: FM RADIO');
  for (let i = 0; i < 4 && !(await r.state()).includes('screen MAIN'); i++) await r.key('EXIT');
  await at('screen MAIN', 'EXIT: the main screen');
  await r.wait(1000);
  // the link is not read while the radio sends: the emulator gives the picture as PTT is let go
  const redAt = (h, y) => { const c = parseInt(h.slice(4 * (y * 128), 4 * (y * 128) + 4), 16); return (c >> 11) > 20 && (c >> 5 & 63) < 24; };
  const red = h => redAt(h, 40) || redAt(h, 90);   // the card of side A or B
  r.p.stdin.write('PTTLCD\nPTT a 2500\n');
  await r.wait(5000);
  check(r.tx && red(r.tx), 'PTT: the rim is red');
  if (r.tx) writeFileSync('build/ui/island_tx.hex', r.tx);
  await at(' RX', 'PTT let go: receiving');
  await r.shot('after_tx');
  check(!red(r.last), 'and the rim is not red');
}

// a radio that was set to CLASSIC, a choice there is no more
async function style(r) {
  let n = 0;
  for (const s of (await readConf(r)).sections) for (const x of await readSection(r, s.id)) n += x.name === 'SCREEN STYLE';
  check(n === 0, 'no SCREEN STYLE among the settings');
  await r.save(FILE);
  r.end();
  const d = readFileSync(FILE);
  d.set([0x49, 0, 0xA3], 0xA960);        // 'I', CLASSIC, their sum: the record of the builds that had it
  writeFileSync(FILE, d);
  r = new Emu(FILE);
  await r.cmd('ping');
  await r.see('again', 'MHZ');
  return r;
}

// every item with a value to choose: chosen, its value is under the rows, or on its switch; being changed, it is there
// between arrows and nowhere else, however long it is
const CHANNEL = ['FREQUENCY', 0, 'MODULATION', 'BANDWIDTH', 'STEP', 'SQUELCH', 'RX TONE', 'TX TONE', 'SHIFT', 'OFFSET', 'TX POWER'];   // 0: no such item, or none in a VFO
const RADIO = ['A/B', 'MEMORY', 'VIEW', 'DUAL WATCH', 0, 0, 'REPLY SIDE', 'TONE SEEN', 'CALL BREAK-IN'];
const SCAN = [0, 'SCAN MODE', 'SCAN FROM', 'SCAN TO', 'SKIP TIME', 0, 'TONE SAVE'];
const TRANSMIT = ['TX TIMEOUT', 'BUSY LOCK', 'MIC GAIN', 'MIC METER', 'VOX', 'VOX LEVEL', 'VOX DELAY', 'ROGER', 'PTT ID', 'SIDETONE', 'DTMF HOLD', 'TAIL ELIM', 'RPT TAIL'];
const DISPLAY = ['BACKLIGHT', 'BRIGHTNESS', 'LIGHT ON RX', 'TEXT', 'SHOW A', 'SHOW B', 'BATTERY', 'SCOPE SHOWS', 'AWAKE LED', 'BEEP', 'END BEEP'];
const POWER = ['BAT SAVE', 'SLEEP', 'CHG SLEEP'];
const SYSTEM = [0, 'AUTO LOCK', 'LOCK PTT', 'MENU EXIT'];
const BUTTONS = ['= PRESS', '= DOUBLE', '= HOLD', 'LAMP PRESS', 'LAMP HOLD', 'A/B HOLD', 'V/M HOLD', 'MENU HOLD'];
async function items(r, title, list) {
  const rows = {};
  for (const s of (await readConf(r)).sections) for (const x of await readSection(r, s.id)) rows[x.name] = x;
  await r.see('page_' + title.replace(/\W/g, ''), title);
  for (const name of list) {
    if (name) {
      const seen = name === 'SCOPE SHOWS' ? 'SCOPE' : name;   // its short name in the list
      const x = rows[name], t = await r.text(), last = q => q.trim().split('\n').pop().replace(/^..\|/, '').replace(/\|$/, '').trim();
      const sw = x && /^(ON|OFF)$/.test(x.value) && /ON.OFF/.test(last(t));
      if (sw) check(t.includes(seen), `${name}: a switch`);
      else {
        await r.key('MENU');
        const e = last(await r.text());
        check(t.includes(seen) && last(t) && !/MENU/.test(last(t)) && /^<.*>$/.test(e) && e.slice(1, -1).trim() === last(t), `${name}: "${last(t)}", being changed "${e}"`);
        await r.key('EXIT');
      }
    }
    await r.key('DOWN');
  }
  await r.key('EXIT');
}
const open = async (r, k, down) => { await r.key('MENU'); await r.key(k); for (let i = 0; i < down; i++) await r.key('DOWN'); if (k === '#') await r.key('MENU'); };
const leave = async r => { for (let i = 0; i < 5 && !(await r.state()).includes('screen MAIN'); i++) await r.key('EXIT'); };
async function set1(r) {
  await open(r, '1', 0); await items(r, 'CHANNEL', CHANNEL); await leave(r);
  await open(r, '3', 0); await items(r, 'RADIO', RADIO); await leave(r);
}
async function set2(r) {
  await r.key('MENU'); await r.key('#'); await r.key('2'); await r.key('5');   // its first item's number
  await items(r, 'SCAN', SCAN); await leave(r);
  await open(r, '#', 0); await items(r, 'TRANSMIT', TRANSMIT); await leave(r);
  await open(r, '#', 2); await items(r, 'POWER', POWER); await leave(r);
}
async function set3(r) {
  await open(r, '#', 1); await items(r, 'DISP/SOUND', DISPLAY); await leave(r);
  await open(r, '#', 4); await items(r, 'SYSTEM', SYSTEM); await leave(r);
}
async function set4(r) {
  await open(r, '#', 4); for (let i = 0; i < 4; i++) await r.key('DOWN');
  await r.key('MENU'); await items(r, 'BUTTON MAP', BUTTONS); await leave(r);
}

// a channel with a name: SHOW A says which is large, on one side and on two
async function names(r) {
  const row = async n => { for (const s of (await readConf(r)).sections) for (const x of await readSection(r, s.id)) if (x.name === n) return x; };
  const put = async (n, v) => (await putSetting(r, (await row(n)).id, v)).value;
  await put('VIEW', 1); await put('DUAL WATCH', 0);
  for (const c of '146000') await r.key(c);
  await r.wait(1700);
  await open(r, '1', 13); await r.key('MENU'); await r.key('MENU'); await leave(r);
  await r.key('VM');
  await open(r, '1', 1); await r.key('MENU');
  for (const c of '528') { await r.key(c); await r.wait(1200); }
  await r.key('MENU'); await leave(r);
  const name = (await row('CH NAME'))?.value ?? 'JAT';
  for (const [mode, two] of [['one', 1], ['two', 2]]) {
    await put('VIEW', two); await put('DUAL WATCH', two === 2 ? 1 : 0);
    check(await put('SHOW A', 0) === 'NAME', 'SHOW A NAME');
    await r.see(`name_${mode}`, name, '146.000', '001');
    check(((await r.text()).match(/\|\s+00\s+\|/g) ?? []).length === two - 1, 'the name is large, the frequency small');
    check(await put('SHOW A', 1) === 'FREQ', 'SHOW A FREQ');
    await r.see(`freq_${mode}`, name, '146.000', 'A  00');   // the text screen has whole cells: the name covers the 1
    check(((await r.text()).match(/\|\s+00\s+\|/g) ?? []).length === two, 'the frequency is large, the name small');
    check(await put('SHOW A', 2) === 'NUMBER', 'SHOW A NUMBER');
    await r.see(`number_${mode}`, 'CH-001', '146.000');
  }
  // a name too long for its line: it moves by itself, and nothing else does
  const long = 'MOUNT MITCHE', got = await put('CH NAME', long);
  check(got === long, 'a long name: ' + got);
  for (const [mode, k, y0, y1] of [['NAME', 0, 33, 52], ['FREQ', 1, 15, 32]]) {
    await put('VIEW', 1); await put('DUAL WATCH', 0); await put('SHOW A', k); await r.key('EXIT');   // lit: in the dark it stands still
    const shots = [], line = s => s.slice(y0 * 512, (y1 + 1) * 512), rest = s => s.slice(15 * 512, y0 * 512) + s.slice((y1 + 1) * 512, 69 * 512);
    for (let i = 0; i < 6; i++) { await r.wait(700); await r.shot('roll'); shots.push(r.last); }
    check(new Set(shots.map(line)).size >= 4, `SHOW A ${mode}: the long name scrolls (${new Set(shots.map(line)).size} pictures of 6)`);
    check(new Set(shots.map(rest)).size === 1, '  and the lines around it stand still');
  }
  // with the spectrum under it: the name goes through once, with no burst meanwhile, then stands still and the sweep goes on
  await put('SHOW A', 0); await put('VIEW', 0); await put('DUAL WATCH', 0); await r.key('EXIT');
  const shots = [];
  for (let i = 0; i < 28; i++) {
    r.starts = [];
    await r.wait(150); await r.shot('roll_spec');
    shots.push([r.last.slice(33 * 512, 53 * 512), r.starts.length, r.starts.map(x => x[1])]);
  }
  const rest = shots.at(-1)[0], way = shots.map((s, i) => s[0] !== rest ? i : -1).filter(i => i >= 0), end = way.at(-1);
  const inner = shots.slice(way[0] + 1, end);
  check(way.length >= 6 && end < 24, `SCOPE VIEW: the long name scrolls through once, then stands still (${way.length} pictures of ${shots.length}, the last ${end})`);
  check(inner.every(s => s[1] === 0), `  no burst while it moves (${inner.map(s => s[1])})`);
  const after = shots.slice(end + 1).reduce((n, s) => n + s[1], 0);
  const swept = new Set(shots.slice(end + 1).flatMap(s => s[2])).size;   // while it is lit: in the dark there is no sweep
  check(after > 42 && swept >= 40, `  and then the spectrum sweeps (${after} looks, ${swept} frequencies; in each picture's time ${shots.slice(end + 1).map(s => s[1])})`);
}

const PARTS = { list, page, main, over, style, names, set1, set2, set3, set4 };
if (PART) {
  // the menu's apps: WX ALERT on the external flash, WEATHER's place since Bandit 1.25 (Bandit's catalog, id 1)
  const r = new Emu(PART === 'list' ? extImage([await buildWxAlert()], 'build/tmp/island_wx_ext.bin', null, true) : undefined);
  await r.cmd('ping');
  ((await PARTS[PART](r)) ?? r).end();
} else
  await Promise.all(Object.keys(PARTS).map(p => new Promise(done => {
    let out = '';
    const c = spawn(process.execPath, [process.argv[1], p]);
    c.stdout.on('data', d => { out += d; });
    c.stderr.on('data', d => { out += d; });
    c.on('exit', code => { bad += code !== 0; console.log(`${p}:\n${out}`); done(); });
  })));
console.log(bad ? 'FAILED' : 'all ok');
process.exit(bad ? 1 : 0);
