// What is changed, saved, shown and sent is the active side's, whatever the receiver looks at in that moment: dual watch's
// other side or the PRIORITY CH have their own VFO in gVfo for a while (app.c dw_begin, prio_begin). Found in the audit of
// 2026-12-25: until 1.11 the = key's actions, BANKS and a key while sending on the priority channel went wrong there.
//   node tests/otherside_emu.mjs [which]
import { mkdirSync, writeFileSync } from 'node:fs';
import { Emu, bad, check, chan, dec, image } from './radioemu.mjs';

const only = process.argv[2] || 'all', is = n => only === 'all' || only === n;
mkdirSync('build/tmp', { recursive: true });
const file = n => `build/tmp/otherside_${n}.ext`;
const start = async (n, img, args) => {
  if (img) writeFileSync(file(n), img);
  const r = new Emu(file(n), args);
  await r.state(); await r.wait(3000); await r.home();
  return r;
};
const sent = r => r.events.filter(e => / 30 C1FE/.test(e)).map(e => Number(e.split(' ').pop()));
const ptt = async (r, side) => { r.events.length = 0; r.line(`PTT ${side} 300`); await r.idle(100); await r.wait(2500); return sent(r); };

if (is('eq')) for (const [act, want] of [['POWER', c => c.rx === 14500000 && !c.tx], ['SQUELCH +', c => c.rx === 14500000 && c.step === 4 && c.sq >= 2 && c.sq <= 9]]) {
  // = acts 300 ms after the let-go with something on = DOUBLE. Channel 1 is on A, channel 2 on B; what is in channel 1 after 8 presses?
  const r = await start('eq', image({ 0: chan(14500000, act === 'POWER' ? 0 : 14500000, 'MINE', { sq: 2, step: 4 }), 1: chan(14600000, 14600000, 'OTHER', { sq: 7, step: 2, low: 1 }) }));
  await r.set('VIEW', 'SPLIT VIEW'); await r.set('DUAL WATCH', 'ON'); await r.set('= PRESS', act);
  await r.go('a', 1); await r.go('c', 2); await r.go('a', 0); await r.go('c', 1); await r.wait(3000);
  let last = 2, ok = true, odd = '';
  for (let i = 0; i < 8; i++) {
    await r.wait(500 + 41 * i); await r.key('EQ', 70); await r.wait(2600);
    const c = dec((await r.ext(file('eq') + '.now')).subarray(0, 32));
    if (!want(c) || (act !== 'POWER' && c.sq < last)) { ok = false; odd = odd || `press ${i + 1}: ${JSON.stringify(c)}`; }
    last = c.sq;
  }
  check(ok, `= on ${act} with dual watch: only channel 1's own settings change ${odd}`);
  r.end();
}
if (is('vm')) {
  const r = await start('vm', image({ 0: chan(14500000, 14500000, 'ONE') }));
  await r.set('VIEW', 'SPLIT VIEW'); await r.set('DUAL WATCH', 'ON'); await r.set('= PRESS', 'VFO/MR');
  await r.go('a', 1); await r.go('f', 43900000); await r.go('a', 0); await r.go('m', 0); await r.go('f', 14652000);
  let wrong = '';
  for (let i = 0; i < 9; i++) {
    await r.wait(700 + 53 * i); await r.key('EQ', 70); await r.wait(1500);
    const mr = / MR 0/.test(await r.state()), f = (await ptt(r, 'a'))[0];
    if (Math.abs(f - (mr ? 14500000 : 14652000)) > 100) wrong = wrong || `press ${i + 1}: ${mr ? 'channel ONE (145.000)' : 'the VFO (146.520)'} sent on ${f / 1e5}`;
  }
  check(!wrong, '= on VFO/MR with dual watch: PTT-A sends where the screen says ' + wrong);
  r.end();
}
if (is('banks')) {
  const chans = {}, zones = [];
  for (let i = 0; i < 12; i++) { chans[i] = chan(14500000 + i * 10000, 14500000 + i * 10000, 'CH' + (i + 1)); zones.push(['BANK' + (i + 1), [i]]); }
  const r = await start('banks', image(chans, zones));
  await r.set('VIEW', 'SPLIT VIEW'); await r.set('DUAL WATCH', 'ON'); await r.go('a', 1); await r.go('f', 43900000); await r.go('a', 0);
  let wrong = '';
  // The first of twelve banks is taken 1.5 s after its digit, by no key: is a look at B under way in that moment? A key and a
  // program's reading of a setting both begin dual watch's round anew, so the reading, moved in small steps, finds the moment.
  for (let i = 0; i < 16 && !wrong; i++) {
    await r.go('c', 5); await r.wait(600); await r.key('VM', 700); await r.wait(1500);
    await r.cmd('key 1 70'); await r.idle(16 + i); await r.row('VIEW'); await r.wait(2600);
    const at = new Set();
    for (let k = 0; k < 12; k++) { at.add(/freq ([\d.]+)/.exec(await r.state())[1]); await r.wait(70); }
    if (!at.has('145.000')) wrong = `try ${i + 1}: CH1 is 145.000, the radio on ${[...at].join(' and ')}, PTT-A sends on ${(await ptt(r, 'a'))[0] / 1e5}`;
  }
  check(!wrong, 'a bank picked by its number with dual watch: PTT-A sends on its channel ' + wrong);
  r.end();
}
const withPrio = async n => {                                  // channel 1 is the PRIORITY CH, A is on channel 2 (146.000)
  let r = await start(n, image({ 0: chan(14500000, 14500000, 'PRIO'), 1: chan(14600000, 14600000, 'OWN') }));
  await r.set('DUAL WATCH', 'OFF'); await r.go('c', 2); await r.set('VIEW', 'SINGLE VFO'); await r.wait(6000);
  const e = await r.ext(file(n)); r.end();
  e[0xA800 + 8 * 32 + 29] = 0; e[0xA800 + 8 * 32 + 30] = 0;     // MODE_REC 29-30
  return e;
};
if (is('prio')) {
  const r = await start('prio', await withPrio('prio'), ['--lcd']), pics = [];
  r.line('RX 14500000'); await r.wait(2500);
  check(/freq 145\.000 .*carrier/.test(await r.state()), 'the priority channel is heard and held: ' + await r.state());
  for (const key of ['', 'KEY 6 100 700', 'KEY 4 100 700']) {   // none, UP, the lamp key, 0.7 s into it
    r.events.length = 0; r.txlcd = ''; r.line('PTTLCD'); if (key) r.line(key);
    r.line('PTT a 1800'); await r.idle(300); await r.wait(1500);
    pics.push(r.txlcd.slice(0, 128 * 4 * 62));                  // the frequency and the name: not the time on the air below
    check(Math.abs(sent(r)[0] - 14500000) <= 100, `PTT-A sends on it${key ? ', ' + key : ''}: ${sent(r)}`);
    check(/freq 145\.000/.test(await r.state()), `and it is still held after it${key ? ', ' + key : ''}`);
  }
  check(pics[0] && pics[0] === pics[1], 'UP pressed while sending: the screen names the same frequency');
  check(pics[0] && pics[0] === pics[2], 'and with the lamp key');
  r.line('RX 0'); await r.wait(4500);
  check(/freq 146\.000/.test(await r.state()), 'two seconds after it ends: back on the own channel');
  r.end();
}
if (is('save')) {
  const r = await start('save', await withPrio('save'));
  const listen = async ms => {
    r.line('RX 14500000');
    const t = await r.up(); let at = 0;
    while (!at && await r.up() - t < ms) { if (/145\.000 RX .* carrier/.test(await r.state())) at = await r.up() - t; else await r.idle(3); }
    await r.wait(3000); const held = /145\.000 RX .* carrier/.test(await r.state());
    r.line('RX 0'); await r.wait(4500);
    return [at, held, /146\.000/.test(await r.state())];
  };
  for (const [s, wait, most] of [['OFF', 16000, 2500], ['1:4', 3000, 2500], ['1:4', 16000, 2500], ['1:8', 16000, 3500]]) {
    if ((await r.row('BAT SAVE')).value !== s) await r.set('BAT SAVE', s);
    await r.key('UP'); await r.key('DOWN'); await r.wait(wait);
    const [at, held, back] = await listen(15000);
    check(at && at < most && held && back, `BAT SAVE ${s}, ${wait / 1000} s after a key: the priority channel found after ${at || 'never,'} ms, held ${held}, back after it ${back}`);
  }
  r.line('RX 14600000'); await r.key('UP'); await r.key('DOWN'); r.line('RX 0'); await r.wait(16000);
  r.line('RX 14600000'); const t = await r.up(); let at = 0;
  while (!at && await r.up() - t < 6000) if (/146\.000 RX .* carrier/.test(await r.state())) at = await r.up() - t; else await r.idle(3);
  check(at && at < 2500, `and the own channel as before: heard after ${at || 'never,'} ms`);
  r.end();
}
if (is('vfo')) {
  const r = await start('vfo', image({ 0: chan(14500000, 14500000, 'ONE') }));
  await r.set('DUAL WATCH', 'OFF'); await r.go('f', 14652000); await r.wait(500); await r.go('c', 1); await r.wait(500);
  check(/145\.000 .* MR 0/.test(await r.state()), 'a program picks a channel: ' + await r.state());
  await r.go('m', 0); await r.wait(500);
  check(/146\.520 .* VFO/.test(await r.state()), 'and the VFO again: where it was: ' + await r.state());
  await r.go('v', 0); await r.cmd('live 1'); await r.wait(500);
  const low = (await r.cmd('bk 48')).join(); await r.wait(9000);
  r.line('RX 14652000'); await r.wait(1500);
  const after = (await r.cmd('bk 48')).join();
  check(low !== after, `the level a program set goes with its link: REG_48 ${low} then ${after}`);
  r.end();
}
if (is('wfm')) {
  const r = await start('wfm', image({ 0: chan(14500000, 14500000, 'ONE') }), ['--fmplay', '--bcast']);  // --bcast: bcast.c itself, on a made-up FM block
  await r.set('DUAL WATCH', 'OFF'); await r.set('VIEW', 'SPLIT VIEW');
  await r.go('a', 1); await r.go('f', 14652000); await r.go('a', 0); await r.go('f', 10110000); await r.wait(4000);
  for (let i = 0; i < 2; i++) check(Math.abs((await ptt(r, 'b'))[0] - 14652000) <= 100, 'PTT-B with a broadcast station on A: sends on B: ' + sent(r));
  check(!(await ptt(r, 'a')).length, 'PTT-A on the broadcast station: nothing is sent');
  await r.go('f', 14552000); await r.wait(1500);
  check(Math.abs((await ptt(r, 'b'))[0] - 14652000) <= 100, 'PTT-B with A on 145.520: ' + sent(r));
  r.end();
}
console.log(bad ? `otherside_emu: ${bad} FAILED` : 'otherside_emu: all passed');
process.exit(bad ? 1 : 0);
