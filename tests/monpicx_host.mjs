// The page's side of the rich picture (tests/monpic_host.py): web/lib/remote.js's Picture reads what src/app/monpic.c
// sent and must show every pixel the radio's shadow has. Lines on stdin, from tests/monpicx_host.c or
// tests/monpicx_island.c:
//   x...  p...  t...      picture lines, fed one at a time as the page does
//   #drop x...            a line lost on the way: not fed
//   =name + 128 rows      what the page must show now (4 hex digits a pixel)
//   @name HASH WRONG N    the same as FNV-1a of the 16384 pixels (high byte first); WRONG: pixels of the shadow that
//                         differ from what was drawn (counted, not checked here); N: colors on the screen
//   ~mix B A N R          THEME_Mix(B, A, N, 15) is R
// Then fixed lines that pin the record layout without the C side. Exit 1 on any difference.
import { readFileSync } from 'node:fs';
import { Picture, mix, offersRich, streamCommand, streamsRich } from '../web/lib/remote.js';

let fails = 0;
const ok = (c, what) => { if (!c) { fails++; console.log('FAIL ' + what); } };
const b64 = bytes => Buffer.from(bytes).toString('base64').replace(/=+$/, '');
const fnv = p => {
  let h = 2166136261;
  for (let y = 0; y < 128; y++) for (let x = 0; x < 128; x++) {
    const v = p.pixel(x, y);
    h = Math.imul(h ^ (v >> 8), 16777619) >>> 0;
    h = Math.imul(h ^ (v & 255), 16777619) >>> 0;
  }
  return h;
};

// ----------------------------------------------------------------------------------- the C side's lines
const l = readFileSync(0, 'utf8').split(/\r?\n/);
const p = new Picture();
let scenes = 0, frames = 0, wire = 0, lines = 0, wrongs = 0, snapped = 0;
for (let i = 0; i < l.length; i++) {
  const s = l[i];
  if (!s) continue;
  if (s[0] === 'x' || s[0] === 'p' || s[0] === 't') { p.feed([s]); wire += s.length + 4; lines++; continue; }
  if (s.startsWith('#drop ')) continue;
  if (s[0] === '=') {
    let bad = 0;
    for (let y = 0; y < 128; y++) for (let x = 0; x < 128; x++)
      if (p.pixel(x, y) !== parseInt(l[i + 1 + y].slice(4 * x, 4 * x + 4), 16)) bad++;
    ok(!bad, `${s.slice(1)}: ${bad} pixels differ from the radio's shadow`);
    ok(!p.wantAll || s === '=drop', `${s.slice(1)}: every line was read`);
    p.wantAll = false;
    i += 128; scenes++;
    continue;
  }
  if (s[0] === '@') {
    const [name, hash, wrong] = s.slice(1).split(' ');
    ok(fnv(p) === parseInt(hash, 16), `${name}: the page's picture is not the radio's shadow`);
    ok(!p.wantAll, `${name}: every line was read`);
    p.wantAll = false;
    frames++; wrongs += +wrong; snapped += +wrong > 0;
    continue;
  }
  if (s.startsWith('~mix ')) {
    const [b, a, n, r] = s.slice(5).split(' ');
    ok(mix(parseInt(b, 16), parseInt(a, 16), +n, 15) === parseInt(r, 16), `mix(${b}, ${a}, ${n}, 15) is ${r}`);
  }
}
ok(scenes + frames > 0, 'something to compare');

// ----------------------------------------------------------------------------------- fixed lines
const red = 0xF800;
{
  // the example of the notes: black index 1 and red index 2 defined (the radio defines black too before its first use),
  // a solid red tile 0x23, then tile 0x24 of black (1) and red (2), red on the left
  const q = new Picture();
  const line = 'x' + b64([0x80, 1, 0, 0, 0x80, 2, 0xF8, 0, 0, 0x23, 2, 1, 0x24, 1, 2, 1, 1, 1, 1, 1, 1, 1, 1]);
  ok(line === 'xgAEAAIAC+AAAIwIBJAECAQEBAQEBAQE', 'the example line: ' + line);
  ok(q.feed([line]) && q.rich && !q.wantAll, 'the example: read whole, and the picture is rich');
  ok(q.pixel(24, 16) === red && q.pixel(31, 23) === red, 'tile 0x23 is red');
  ok(q.pixel(32, 16) === red && q.pixel(32, 23) === red && q.pixel(33, 16) === 0 && q.pixel(39, 23) === 0,
     'tile 0x24: red in its left column (bit 0 of each row), black elsewhere');
}
// each size of list: n colors, pixel (x, y) of tile 0 has value (x + 8y) % n; the indices are 1..n, color = index * 1000
const tileLine = (n, bpp) => {
  const r = [];
  for (let i = 1; i <= Math.max(n, 1); i++) r.push(0x80, i, (i * 1000) >> 8, (i * 1000) & 255);
  const v = (x, y) => (x + 8 * y) % n;
  if (bpp === 8) { r.push(0x10, 0); for (let k = 0; k < 64; k++) r.push(1 + v(k & 7, k >> 3)); return r; }
  r.push(n - 1, 0); for (let i = 1; i <= n; i++) r.push(i);
  const bits = new Uint8Array(8 * bpp);
  for (let y = 0; y < 8; y++) for (let x = 0; x < 8; x++) {
    const c = v(x, y);
    if (bpp === 1) bits[y] |= c << x;
    else if (bpp === 2) bits[2 * y + (x >> 2)] |= c << 2 * (x & 3);
    else if (bpp === 3) { const w = c << 3 * x; bits[3 * y] |= w & 255; bits[3 * y + 1] |= w >> 8 & 255; bits[3 * y + 2] |= w >> 16; }
    else if (bpp === 4) bits[4 * y + (x >> 1)] |= c << 4 * (x & 1);
  }
  return r.concat(Array.from(bits));
};
for (const [n, bpp] of [[1, 0], [2, 1], [3, 2], [4, 2], [5, 3], [8, 3], [9, 4], [16, 4], [40, 8], [64, 8]]) {
  const q = new Picture();
  q.feed(['x' + b64(tileLine(n, bpp))]);
  let bad = 0;
  for (let y = 0; y < 8; y++) for (let x = 0; x < 8; x++) if (q.pixel(x, y) !== ((x + 8 * y) % n + 1) * 1000) bad++;
  ok(!bad && !q.wantAll, `a tile of ${n} colors (${bpp === 8 ? 'raw' : bpp + ' bits a pixel'}): ${bad} pixels wrong`);
}
{
  // the ramp kind 0x11: tile 1 from index 1 (black) to 2 (white), steps 0..15 along each row pair
  const q = new Picture();
  const steps = [];
  for (let k = 0; k < 32; k++) steps.push((2 * k & 15) | (2 * k + 1 & 15) << 4);
  q.feed(['x' + b64([0x80, 1, 0, 0, 0x80, 2, 0xFF, 0xFF, 0x11, 1, 1, 2, ...steps])]);
  let bad = 0;
  for (let y = 0; y < 8; y++) for (let x = 0; x < 8; x++) if (q.pixel(8 + x, y) !== mix(0, 0xFFFF, (8 * y + x) & 15, 15)) bad++;
  ok(!bad && !q.wantAll, `the ramp record: ${bad} pixels wrong`);
}
{
  // a reserved kind: what came before it in the line is drawn, the rest is not, and the page asks for all again
  const q = new Picture();
  q.feed(['x' + b64([0x80, 2, 0xF8, 0, 0, 0, 2, 0x12, 1, 2, 0, 0, 1, 2])]);
  ok(q.pixel(0, 0) === red && q.pixel(8, 0) === 0 && q.wantAll, 'a reserved kind (0x12): the line stops there, wantAll');
  const c = new Picture();
  c.feed(['x' + b64([0x80, 2, 0xF8, 0, 0, 0, 2, 1, 1, 1, 2, 1, 1])]);
  ok(c.pixel(0, 0) === red && c.wantAll, 'a record cut short: wantAll');
  const u = new Picture();
  u.feed(['x' + b64([0, 5, 9])]);
  ok(u.pixel(40, 0) === 0 && u.wantAll, 'an index never defined: black, wantAll');
  const g = new Picture();
  g.feed(['x!!']);
  ok(g.wantAll, 'a line that is not base64: wantAll');
}
{
  // the old lines after rich ones: the old picture again, from black
  const q = new Picture();
  q.feed(['x' + b64([0x80, 2, 0xF8, 0, 0, 0, 2])]);
  q.feed(['p0000FFFF', 't 001']);
  ok(!q.rich && q.pixel(0, 0) === 0xFFFF && q.pixel(8, 0) === 0, 'an old line after rich ones: the old picture, from black');
}
{
  // asking: only a radio that offers it; the answer says what comes
  ok(!offersRich([]) && offersRich(['caps picx']) && offersRich(['caps foo picx bar']) && !offersRich(['caps picxx']),
     'offersRich reads "@caps picx"');
  ok(streamCommand(true, false) === 'pic s 1' && streamCommand(false, false) === 'pic s', 'without the radio offering it: the old commands');
  ok(streamCommand(true, true) === 'pic s 1 x' && streamCommand(false, true) === 'pic s x', 'with it: "1" before "x"');
  ok(streamsRich(['stream 1 x']) && streamsRich(['stream x']) && !streamsRich(['stream 1']) && !streamsRich(['stream']),
     'streamsRich reads the answer');
}

const what = frames ? `${frames} Island frames, ${snapped} with snapped colors (${wrongs} pixels)` : `${scenes} scenes`;
console.log(fails ? `FAIL: ${fails}` : `monpicx_host: all passed (${what}, ${lines} lines, ${wire} bytes on the wire)`);
process.exit(fails ? 1 : 0);
