// web/lib/updater.js compare(): what an update in place sends. An app the image has built in and the radio has not
// (ZONES and THEME, built in on 2026-12-22, on a radio that ran an older build) goes with it, unless something stays
// in its way or the radio has an app of its number in the external flash.
//   node tests/compare_host.mjs [firmware.bin]        (by default the build in build/fw)
import { existsSync, readFileSync } from 'node:fs';
import { compare } from '../web/lib/updater.js';
import { modulesOf, systemOf, headOf, sectorSum } from '../web/lib/patch.js';

const file = process.argv[2] || ['build/fw/firmware.bin', 'build/fw/firmware-nrfb.bin'].find(f => existsSync(f));
if (!file) { console.log('skip: no build in build/fw (make first, or give a firmware.bin)'); process.exit(0); }
const image = new Uint8Array(readFileSync(file)), sys = systemOf(image), h = headOf(sys), mods = modulesOf(image);
let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
const has = (l, m) => l.some(x => x.id === m.id && x.at === m.at);
const names = l => l.map(m => m.name).join(', ') || 'nothing';
const radio = (list, ext = []) => ({ kind: h.kind, layout: h.layout, sum: sectorSum(sys), api: h.api,
  mods: list.map(({ at, id, size, crc, name, ver }) => ({ at, id, size, crc, name, ver })), ext, shelf: { mod: 0xC000 } });

const zones = mods.find(m => m.id === 41), theme = mods.find(m => m.id === 42);
if (!zones || !theme) { console.log(`skip: ${file} has no ZONES and THEME built in`); process.exit(0); }

let c = compare(radio(mods), image);
check(!c.system && !c.changed.length && !c.fresh?.length, 'the radio has all of it: nothing to send, ' + names(c.changed));

const old = mods.filter(m => m !== zones && m !== theme);
c = compare(radio(old), image);
check(has(c.changed, zones) && has(c.changed, theme) && c.changed.length === 2, 'a radio from before them: both go, ' + names(c.changed));
check(c.fresh?.length === 2 && c.absent.length === 2, '  as fresh ones');

c = compare(radio(old.map(m => m.id === 1 ? { ...m, crc: m.crc ^ 1 } : m)), image);
check(c.changed.length === 3 && has(c.changed, zones) && has(c.changed, theme), 'with a changed app too: ' + names(c.changed));

c = compare(radio(old, [{ ext: true, id: 41, ver: 0x206, size: 7000, crc: 1, sectors: 2, name: 'ZONES' }]), image);
check(!has(c.changed, zones) && has(c.changed, theme), 'an app of its number in the external flash: that one stays, ' + names(c.changed));

const stranger = { at: theme.at, id: 33, size: 900, crc: 7, name: 'MINE', ver: 0x100 };
c = compare(radio([...old, stranger]), image);
check(!has(c.changed, theme) && has(c.changed, zones), 'an app of the radio where THEME goes: THEME waits, ' + names(c.changed));

const mover = mods.find(m => m.id === 1);
c = compare(radio([...old.filter(m => m !== mover), { ...mover, at: theme.at }]), image);
check(has(c.changed, theme) && c.changed.some(m => m.id === 1), 'one that moves out of its way: THEME goes too, ' + names(c.changed));

// SDR is bigger than the 16 KB a radio takes whose system is from before it was built in (no mod= in @shelf)
const sdr = mods.find(m => m.id === 43), noSdr = mods.filter(m => m !== sdr);
if (sdr) {
  check(sdr.size > 0x4000, `SDR is ${sdr.size} bytes`);
  c = compare(radio(noSdr), image);
  check(has(c.changed, sdr) && !c.later.length, 'a radio that takes it: SDR goes, ' + names(c.changed));
  for (const shelf of [null, { cache: 1 }]) {
    c = compare({ ...radio(noSdr), sum: 1, shelf }, image);
    check(c.system && !has(c.changed, sdr) && c.later.length === 1 && has(c.later, sdr), 'an older system: the system goes and SDR is for later, ' + names(c.later));
  }
  c = compare(radio(mods), image);
  check(!c.later.length, 'a radio that has it: nothing for later');
}

console.log(bad ? bad + ' FAILED' : 'compare_host: all passed');
process.exit(bad ? 1 : 0);
