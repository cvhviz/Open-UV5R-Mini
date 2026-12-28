// "!live" (src/app/live.c), the main screen as data, in the built image: every kind of line comes after "!live 1", then
// only what changed; what the lines say is what the radio does; tuning by the settings commands shows; another screen
// leaves only ~LM; it ends by itself without "!live"; the picture streamed beside it loses no line. HEARD's list, and what
// WEATHER, SDR and FM RADIO say of themselves while they are open. WEATHER is WX ALERT since Bandit 1.25 (Bandit's catalog, id 1,
// installed here on the external flash): the same lines and letters.
//   node tests/live_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { extImage, buildWxAlert } from './userbuild.mjs';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
mkdirSync('build/tmp', { recursive: true });
const EXT = extImage([await buildWxAlert()], 'build/tmp/live_ext.bin', null, true);   // WX ALERT, WEATHER's place since Bandit 1.25
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
const NAMES = {
  M: 'screen app side view dual watching scan monitor locked fkey battery volume light typed name bottom',
  0: 'rx tx ch name zone mode narrow high rxonly rxtone txtone squelch step skip',
  2: 'state dbm pk noise fm mic heard since', S: 'kind mark at step pkf pkdbm col',
};
NAMES[1] = NAMES[0]; NAMES[3] = NAMES[2];
class Emu extends LineLink {
  constructor() {
    super();
    this.live = {}; this.n = {}; this.bytes = 0; this.pic = []; this.odd = [];
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--calib', '--lcd', '--fmplay', '--rds', 'build/tmp/live_rds.txt', '--ext', EXT], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l.startsWith('~L')) {
        const k = l[2], v = l.slice(3).split('|'), keys = NAMES[k]?.split(' ');
        this.bytes += l.length + 2;
        if ('ABHI'.includes(k)) { v.pop(); this.live[k] = v; this.n[k] = (this.n[k] || 0) + 1; }
        else if (!keys || v.pop() !== '' || (v.length !== keys.length && !(k === 'M' && v.length === 2) && !(k === 'S' && v.length === 1))) this.odd.push(l);
        else { this.live[k] = Object.fromEntries(keys.map((n, i) => [n, v[i]])); this.n[k] = (this.n[k] || 0) + 1; }
      } else if (l[0] === '~') this.pic.push(l);
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async up() { return Number(/up_ms (\d+)/.exec((await this.cmd('state'))[0])[1]); }
  // the emulator takes one line of stdin a tick: "ping" is one, and "!live" goes along to keep it
  async wait(ms, keep = true) { const t = await this.up(); for (let i = 0; await this.up() - t < ms; i++) { for (let k = 0; k < 6; k++) await this.cmd('ping'); if (keep && i % 8 === 0) await this.cmd('live'); } }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 300); }
  async set(n, v) {
    for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === n) {
      const o = await readOptions(this, x).catch(() => []);
      return (await putSetting(this, x.id, o.includes(v) ? o.indexOf(v) : v)).value;
    }
    throw new Error('no setting ' + n);
  }
  say(l) { this.p.stdin.write(l + '\n'); }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
mkdirSync('build/tmp', { recursive: true });
// after the name: its own word for its programs, COUNTRY with traffic news and music, Extended Country Code A0, three more frequencies, 190 blocks of 200
writeFileSync('build/tmp/live_rds.txt', '300 PS WOPN\n400 RT FLEETWOOD MAC - DREAMS\n450 AT 78:474f4c4420202020000a01000100a0038c42ac\n450 AT 136:be0000000a000000\n');
const r = new Emu();
await r.cmd('ping'); await r.wait(3000, false);
check(!Object.keys(r.live).length, 'nothing comes unasked');
check((await r.cmd('caps'))[0].split(' ').includes('live'), 'caps names it');
await r.cmd('live 1'); await r.wait(600);
check(['M', 'H', 'I', '0', '1', '2', '3', 'S'].every(k => r.live[k]), 'after !live 1 every kind: ' + Object.keys(r.live).join(' '));
console.log('      ' + JSON.stringify(r.live.M)); console.log('      ' + JSON.stringify(r.live[0])); console.log('      ' + JSON.stringify(r.live[2])); console.log('      ' + JSON.stringify(r.live.S));
const st = /freq ([\d.]+)/.exec((await r.cmd('state'))[0])[1];
const side = () => r.live[Number(r.live.M.side)];
check(Math.round(Number(st) * 1e5) === Number(side().rx), `the side in use is on ${side().rx}, the radio on ${st}`);
// quiet: what a second costs
r.bytes = 0; await r.wait(3000);
console.log(`      quiet: ${Math.round(r.bytes / 3)} bytes a second`);
await r.set('FREQUENCY', '146.52'); await r.wait(400);
check(side().rx === '14652000', 'tuned by the settings command: ' + side().rx);
await r.set('A/B', '+').catch(() => {}); await r.wait(400);
console.log('      side in use ' + r.live.M.side);
r.say('RX 14652000'); await r.wait(1500);
const now = () => r.live[2 + Number(r.live.M.side)];
console.log('      with a signal ' + JSON.stringify(r.live[2]) + JSON.stringify(r.live[3]));
check([2, 3].some(k => r.live[k].state === '1' && Number(r.live[k].dbm) > -100), 'a signal: receiving, with its level');
r.say('RX 0'); await r.wait(1500);
check(r.live.H[0] === '14652000' && r.live.H.length % 6 === 0 && Number(r.live.H[2]) >= 5, 'the reception in the list of HEARD: ' + r.live.H.join(' '));
await r.set('VIEW', 'SPLIT VIEW'); await r.wait(400);
check(r.live.M.view === '2' && r.live.S.kind === '0', 'SPLIT VIEW: view 2, no panel');
await r.set('VIEW', 'SCOPE VIEW'); r.say('RX 14657000'); await r.wait(5000);
check(r.live.M.view === '0' && r.live.S.kind === '2' && r.live.S.col.length === 42 && Number(r.live.S.step) > 0 && [...r.live.S.col].some(c => c.charCodeAt(0) - 48 > 20), 'SCOPE VIEW: the spectrum in 2 dB steps, ' + JSON.stringify(r.live.S)); r.say('RX 0');
await r.key('1'); await r.key('4');
check(/^14/.test(r.live.M.typed), 'digits typed on the radio: ' + r.live.M.typed);
await r.key('EXIT'); await r.key('EXIT');
const before = { ...r.n };
await r.key('MENU'); await r.wait(400);
check(r.live.M.screen === 'MENU' && r.live.M.side === undefined, 'the menu: only its name');
await r.wait(500);
check(r.n[2] - before[2] <= 4 && r.n.S - before.S <= 4, 'and no more of the main screen');
for (let i = 0; i < 4 && r.live.M.screen !== 'MAIN'; i++) await r.key('EXIT');
await r.wait(400);
check(r.live.M.screen === 'MAIN' && r.live.M.side !== undefined, 'back on the main screen');
r.pic = []; const was = r.n[0];
for (let i = 0; i < 4; i++) { await r.set('FREQUENCY', `146.${10 + i}`); await r.wait(400); }
check(r.n[0] >= was + 4 && side().rx === '14613000' && !r.pic.length, 'each frequency came, and no picture');
const n = JSON.stringify(r.n);
await r.wait(5500, false); const m = JSON.stringify(r.n);
await r.set('FREQUENCY', '147.3'); await r.wait(600, false);
check(JSON.stringify(r.n) === m, 'without !live it ends after 5 s');
await r.cmd('live 1'); await r.wait(500);
check(side().rx === '14730000', 'started again: ' + side().rx);
await r.cmd('live 0'); const e = JSON.stringify(r.n); await r.set('FREQUENCY', '145.5'); await r.wait(500, false);
check(JSON.stringify(r.n) === e, '!live 0 ends it');
// "!go": at once, and said in the feed
await r.cmd('live 1');
const go = async s => { try { await r.cmd('go ' + s); } catch (e) { return (e.lines || []).join(' ') + ' ' + e.message; } await r.wait(400); return ''; };
await go('f 14740000'); check(side().rx === '14740000', 'go f: ' + side().rx);
await go('u 1'); check(Number(side().rx) === 14740000 + Number(side().step), 'go u 1: a step up, ' + side().rx);
await go('a 1'); check(r.live.M.side === '1', 'go a 1: side B'); await go('a 0'); check(r.live.M.side === '0', 'go a 0: side A');
await go('o 1'); check(r.live.M.monitor === '1', 'go o 1: monitor'); await go('o 0'); check(r.live.M.monitor === '0', 'go o 0');
await go('s 1'); check(r.live.M.scan !== '0', 'go s 1: scanning'); await go('s 0'); check(r.live.M.scan === '0', 'go s 0');
// the sound before the knob: 15 is the radio's own level, 0 silent, and tuning keeps what was set
check(r.live.M.volume === '15', 'the level at power-on: ' + r.live.M.volume);
await go('v 5'); check(r.live.M.volume === '5', 'go v 5: ' + r.live.M.volume);
await go('f 14741000'); check(r.live.M.volume === '5' && side().rx === '14741000', 'tuned: the level stays');
await go('v 0'); check(r.live.M.volume === '0', 'go v 0: ' + r.live.M.volume);
check(/0 to 15/.test(await go('v 16')) && /0 to 15/.test(await go('v -1')) && r.live.M.volume === '0', 'go v 16 and -1: refused');
await go('v 15'); await go('f 14740000');
{ const no = [await go('f 500'), await go('c 998'), await go('q 1'), await go('f')];
  check(/range/.test(no[0]) && /channel/.test(no[1]) && /letter/.test(no[2]) && /LETTER/.test(no[3]), 'what cannot be done is refused with why: ' + no.join(' / ')); }
await r.key('1'); { const no = await go('f 14650000'); check(/typing/.test(no), 'while digits are typed on the radio: refused, ' + no); } await r.key('EXIT');
// the apps
await r.cmd('live 1');
await go('x 1'); await r.wait(2500);
check(r.live.M.app === 'WX ALERT' && r.live.A?.length === 3 && /^162/.test(r.live.A[0]) && r.live.A[2] >= 1, 'WEATHER: ' + r.live.A);
await go('c 3'); check(r.live.A[0] === '16247500' && r.live.A[2] === '3', 'WEATHER, go c 3: ' + r.live.A);
check(r.live.B?.length === 8 && r.live.B[0] === '1' && r.live.B.slice(1).every(v => Number(v) < -60 && Number(v) >= -160), 'WEATHER, all seven levels: ' + r.live.B);
r.say('RX 16255000'); await go('s 0'); await r.wait(1500);
check(r.live.B[0] === '2' && r.live.A[2] === '3' && Number(r.live.B[1]) === Math.max(...r.live.B.slice(1).map(Number)), 'go s 0: looked again, channel 1 is the strongest, still on 3: ' + r.live.A + ' / ' + r.live.B);
await go('s 1'); await r.wait(1500); check(r.live.B[0] === '3' && r.live.A[2] === '1', 'go s 1: on the strongest, ' + r.live.A);
await go('x -1');
delete r.live.A; delete r.live.B; await r.wait(800);
check(r.live.M.screen === 'MAIN' && !r.live.A, 'left: it says nothing more'); check(!r.live.B, 'and no second line');
r.say('RX 14560000'); await r.set('FREQUENCY', '145.5'); await go('x 43'); await r.wait(3000);
check(r.live.M.app === 'SDR' && r.live.A?.length === 14 && r.live.A[12].length === 64 && r.live.A[13].length === 64, 'SDR: ' + r.live.A);
{ const [, , , , , mid, w] = r.live.A.map(Number), col = [...r.live.A[12]].map(c => c.charCodeAt(0) - 48), at = col.indexOf(Math.max(...col)), f = mid + (at - 32) * w;
  check(Math.abs(f - 14560000) <= w, `its strongest column is the station: ${f / 1e5} of columns ${w / 100} kHz`); }
await go('f 14560000'); await r.wait(800); check(r.live.A[3] === '1' && r.live.A[4] === '14560000' && Number(r.live.A[9]) > -90, 'SDR, go f: listening there, ' + r.live.A.slice(0, 12));
await go('m 2'); check(r.live.A[1] === 'AM', 'go m 2: ' + r.live.A[1]); await go('l 0'); check(r.live.A[3] === '0', 'go l 0: sweeping');
{ const w = Number(r.live.A[6]); await go('z 1'); check(Number(r.live.A[6]) > w, `go z 1: columns of ${r.live.A[6]}, before ${w}`); }
await go('b 1'); check(r.live.A[5] === '44000000', 'go b 1: 70 cm, ' + r.live.A[5]); await go('q -95'); check(r.live.A[8] === '-95', 'go q -95: ' + r.live.A[8]);
await go('p 1'); check(r.live.A[10] === '1', 'go p 1'); await go('a 1'); check(r.live.A[2] === '1', 'go a 1'); await go('a 0');
check(/app/.test(await go('c 3')), 'a letter SDR has not: refused');
r.bytes = 0; await r.wait(3000); console.log(`      SDR sweeping: ${Math.round(r.bytes / 3)} bytes a second`);
r.say('RX 0'); await go('x 0'); await r.wait(5000);
check(r.live.M.app === 'FM RADIO' && r.live.A?.length === 11 && r.live.A[6] === 'WOPN' && r.live.A[7] === 'FLEETWOOD MAC - DREAMS', 'FM RADIO: ' + r.live.A);
check(r.live.B?.join('|') === '31539|23|95|160|GOLD|1015 941 1047', 'FM RADIO, the rest of what the station says: ' + r.live.B?.join('|'));
await go('f 9870000'); await go('v 7'); check(r.live.A[0] === '9870000' && r.live.A[4] === '7' && r.live.A[7] === '', 'FM RADIO, go f and v: ' + r.live.A);
await go('k 1'); check(r.live.A[5] === '1' || r.live.A[0] !== '9870000', 'go k 1: seeking, ' + r.live.A.slice(0, 6));
await go('x -1'); check(r.live.M.screen === 'MAIN', 'go x -1: the main screen');
check(!r.odd.length, 'no line out of form ' + r.odd.slice(0, 2).join(' '));
r.end();
console.log(bad ? `live_emu: ${bad} failed` : 'live_emu: all passed');
process.exit(bad ? 1 : 0);
