// The value at the right of each menu row is that row's own, whichever row is selected. BUTTON MAP with several keys
// on different apps showed one app's name on all of them, and which one changed as the selection moved (the label
// of an app was in one buffer for all rows). Every visible row is read at every step, in BUTTON MAP against what
// is stored, and in every other section against what the row showed when the page opened.
//   node tests/bmap_emu.mjs
import { buildCode, extImage } from './userbuild.mjs';
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0, good = 0;
const LOUD = process.argv.includes('--all');
const check = (ok, what) => { bad += !ok; good += !!ok; if (!ok || LOUD) console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
const say = (ok, what) => { bad += !ok; good += !!ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
mkdirSync('build/tmp', { recursive: true });

class Emu extends LineLink {
  constructor(ext) {
    super();
    this.at = new Map();                 // y -> what is printed on that line, by x
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--calib', '--texts', '--ext', ext], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      const m = /^#text (\d+) (\d+) (.*)$/.exec(l);
      if (l.startsWith('EXT WRITE OUTSIDE')) say(false, l);
      else if (l.startsWith('#cls')) this.at.clear();
      else if (m) {                      // a row is drawn again from its left end: what was on it before is gone
        const y = +m[1], x = +m[2];
        let r = this.at.get(y) || [];
        r = r.length && x <= Math.min(...r.map(e => e.x)) ? [] : r.filter(e => e.x !== x);
        r.push({ x, t: m[3] });
        this.at.set(y, r);
      } else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(20); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 250); }
  async page(k) { this.at.clear(); await this.key(k); }   // a key that brings another page: all of it is drawn
  async home() { for (let i = 0; i < 5 && !(await this.state()).includes('screen MAIN'); i++) await this.key('EXIT'); }
  async rows() {
    const s = (await readConf(this)).sections.find(x => x.name === 'BUTTON MAP');
    return s ? readSection(this, s.id) : [];
  }
  async set(n, what) {
    const r = (await this.rows()).find(x => x.name === n), o = await readOptions(this, r);
    const got = o.includes(what) ? await putSetting(this, r.id, o.indexOf(what)) : { value: 'not a choice' };
    say(got.value === what, `${n}: ${got.value}`);
  }
  line(y) { return (this.at.get(y) || []).slice().sort((a, b) => a.x - b.x); }
  title() { return this.line(2).map(e => e.t); }           // the page's name, and NN/MM in the corner
  // The rows of the page: the number in the badge, the name and the value at its right ('' if none)
  list() {
    const out = [];
    for (let y = 15; y <= 99; y += 12) {
      const l = this.line(y), t = l.filter(e => e.x >= 6).map(e => e.t);
      if (t.length)
        out.push({ num: l.filter(e => e.x < 6).map(e => e.t).join(''), name: t[0], value: t.slice(1).join(' ') });
    }
    return out;
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

// stand-ins with the names and the shortcuts of apps a radio may have on its keys
const APP = (name, sc) => `#include "app/userapp.h"
${sc ? `#define APP_SHORTCUTS "${sc}"` : ''}
static void enter(void) { }
static AppsResult_t key(KEY_Code_t k) { return k == KEY_ACT_EXIT ? APPS_EXIT : APPS_STAY; }
static AppsResult_t tick(bool full) { if (full) Clear("${name}", "T"); return APPS_STAY; }
static void leave(void) { }
USER_APP("${name}", enter, key, tick, leave, "EXIT  LEAVE");
`;
const mods = [await buildCode(APP('ZONES+', 'A,B')), await buildCode(APP('THEME+', ''))];
const r = new Emu(extImage(mods, 'build/tmp/bmap_ext.bin'));
await r.cmd('ping');
await r.home();

const WANT = { '= PRESS': 'SCAN', '= DOUBLE': 'SDR', '= HOLD': 'MONITOR', 'LAMP PRESS': 'THEME+', 'LAMP HOLD': 'SDR LEVEL', 'A/B HOLD': 'ZONES+ A', 'V/M HOLD': 'ZONES+', 'MENU HOLD': 'HEARD' };
const NAMES = Object.keys(WANT);
for (const [k, v] of Object.entries(WANT)) await r.set(k, v);
const stored = Object.fromEntries((await r.rows()).map(x => [x.name, x.value]));
say(NAMES.every(n => stored[n] === WANT[n]), 'stored: ' + NAMES.map(n => `${n} ${stored[n]}`).join(', '));
await r.home();

// Walk the menu: every section from the first page, every row of it, down past the end and back up
const fits = (name, value) => name.length + value.length <= 16 ? value : '';   // ui/screen_menu.c: else the name alone
let pages = 0, steps = 0, seenMap = false;
const walk = async (title) => {
  const first = new Map();                     // a row's value when it was first seen on this page
  const inMap = title === 'BUTTON MAP';
  const look = (why) => {
    const rows = r.list();
    steps++;
    if (inMap) {
      check(rows.length === NAMES.length && rows.every((x, i) => x.name === NAMES[i]), `${title}, ${why}: the rows ${rows.map(x => x.name).join(', ')}`);
      for (const x of rows)
        if (x.name in WANT)
          check(x.value === fits(x.name, WANT[x.name]), `${title}, ${why}: ${x.name} shows "${x.value}", is ${WANT[x.name]}`);
    }
    for (const x of rows) {
      if (!first.has(x.name))
        first.set(x.name, x.value);
      check(first.get(x.name) === x.value, `${title}, ${why}: ${x.name} shows "${x.value}", showed "${first.get(x.name)}"`);
    }
  };
  const corner = () => r.title()[1] || '';
  const start = corner();
  let n = 0;
  look('opened');
  do {
    await r.key('DOWN');
    look(`DOWN ${++n}`);
  } while (corner() !== start && n < 40);
  for (let i = 0; i < n + 1; i++) {
    await r.key('UP');
    look(`UP ${i + 1}`);
  }
  return n;
};
await r.page('MENU');
const sections = [];
for (let i = 0; i < 20; i++) {
  await r.page('MENU');
  const st = await r.state(), title = r.title()[0];
  if (!st.includes('screen MENU') || sections.includes(title))
    break;
  sections.push(title);
  const n = await walk(title);
  pages++;
  // BUTTON MAP is a page of its own, opened from a row of SYSTEM
  const map = r.list().find(x => x.name === 'BUTTON MAP');
  if (map && !seenMap) {
    for (let k = 0; k < n && r.title()[1].slice(0, 2) !== map.num; k++)
      await r.key('DOWN');
    await r.page('MENU');
    seenMap = r.title()[0] === 'BUTTON MAP';
    if (seenMap) {
      await walk('BUTTON MAP');
      await r.page('EXIT');              // out and in again
      await r.page('MENU');
      await walk('BUTTON MAP');
      // choosing for the selected key (the last one after the walk): the choices pass under the rule, apps among
      // them, and the other rows keep their own
      const sel = NAMES[Number(r.title()[1].slice(0, 2)) - Number(r.list()[0].num)];
      await r.key('MENU');
      for (let k = 0; k < 12; k++) {
        await r.key('DOWN');
        const rows = r.list();
        for (const x of rows)
          if (x.name !== sel)
            check(x.value === fits(x.name, WANT[x.name]), `choosing for ${sel}, DOWN ${k + 1}: ${x.name} shows "${x.value}", is ${WANT[x.name]}`);
        check(rows.length === NAMES.length && rows.find(x => x.name === sel)?.value === '', `choosing for ${sel}, DOWN ${k + 1}: its own row shows no value`);
      }
      // EXIT ends the choosing and brings nothing back: a choice is taken at each step, and the row shows the one
      // it was left on
      await r.key('EXIT');
      const now = Object.fromEntries((await r.rows()).map(x => [x.name, x.value]));
      say(now[sel] !== WANT[sel], `EXIT from choosing: ${sel} stays ${now[sel]} (was ${WANT[sel]})`);
      say(NAMES.every(n => n === sel || now[n] === WANT[n]), 'EXIT from choosing: the other keys are as stored');
      const after = r.list();
      say(after.length === NAMES.length && after.every(x => x.value === fits(x.name, now[x.name])),
        'EXIT from choosing: each row shows what is stored: ' + after.map(x => `${x.name} "${x.value}"`).join(', '));
      await r.page('EXIT');
    }
  }
  await r.page('EXIT');
  await r.key('DOWN');
}
say(seenMap, 'BUTTON MAP was walked');
say(pages >= 8, `${pages} sections walked (${sections.join(', ')}), ${steps} pages read`);
r.end();
console.log(bad ? `${bad} FAILED of ${bad + good}` : `bmap_emu: all ${good} passed`);
process.exit(bad ? 1 : 0);
