// The rich picture's frames on a slow link, the page's side (tests/monpicx_frames.c's lines on stdin, decoded by
// web/lib/remote.js PicStream and Picture as the page does):
//   - with frames, every picture shown at an end of frame is the screen at that draw: the end never comes before a
//     tile of its frame, and no picture shown mixes two draws (a picture shown without an end, after HOLD_MS with
//     none, is counted, not a failure)
//   - a frame's tiles go top to bottom (a tile row never comes after one two rows below it), except once after a
//     break (#again), where the frame goes on round the screen from the tile it was at
//   - after a lost line the picture shown stays as it was until the radio's answer, and the next end is exact again
//   - at the end the picture is the screen
//   - with moves ("82", "pic s x3") the same: a move is never inside a frame, and each frame's end is exact
// Without frames (the plain rich lines, "0" as the first argument) it only counts the pictures the page would show that
// are no screen the radio ever had. Prints the numbers: ends, mixed, held, the time from a draw to its end (median, most).
// LEAST: at least so many ends of frames (moves: a name that scrolls goes in small frames, nearly a frame a step).
//   node tests/monpicx_frames.mjs [0|1] [NAME] [LEAST] < lines
import { readFileSync } from 'node:fs';
import { Picture, PicStream, HOLD_MS } from '../web/lib/remote.js';

const frames = process.argv[2] !== '0', name = process.argv[3] || '', least = Number(process.argv[4] || 1);
let fails = 0;
const ok = (c, what) => { if (!c) { fails++; console.log('FAIL ' + name + ' ' + what); } };
const fnv = p => {
  let h = 2166136261;
  for (let y = 0; y < 128; y++) for (let x = 0; x < 128; x++) {
    const v = p.pixel(x, y);
    h = Math.imul(h ^ (v >> 8), 16777619) >>> 0;
    h = Math.imul(h ^ (v & 255), 16777619) >>> 0;
  }
  return h;
};
// the tiles of a line, in order, and where its ends of frames are (-1)
function records(s) {
  const b = Buffer.from(s, 'base64'), out = [];
  for (let i = 0; i < b.length;) {
    const k = b[i];
    if (k === 0x80) { i += 4; continue; }
    if (k === 0x81) { out.push(-1); i += 2; continue; }
    if (k === 0x82) { i += 6; continue; }        // a move ("pic s x3"): between frames, no tile
    out.push(b[i + 1]);
    const n = k + 1, bpp = k === 0x10 ? 8 : n < 2 ? 0 : n < 3 ? 1 : n < 5 ? 2 : n < 9 ? 3 : 4;
    i += k === 0x10 ? 66 : 2 + n + 8 * bpp;
  }
  return out;
}

const pic = new Picture(), ps = new PicStream();
const draws = new Map(), screens = new Set();
let t = 0, drop = false, ends = 0, mixed = 0, held = 0, shownMixed = 0, order = 0, lastShown = fnv(pic), frozenAt = null;
let rows = [], end = null, wrap = false;
const lat = [];
for (const l of readFileSync(0, 'utf8').split('\n')) {
  if (l.startsWith('@d ')) {                     // N is 8 bits: a frame open for over 256 draws ends with one of them
    const [, n, h, ms] = l.split(' ');
    if (!draws.has(+n)) draws.set(+n, []);
    draws.get(+n).push({ h: parseInt(h, 16), ms: +ms });
    screens.add(parseInt(h, 16));
    continue;
  }
  if (l.startsWith('#t ')) { t = +l.slice(3); continue; }
  if (l === '#gap') { drop = true; rows = []; continue; }   // the lost line may have had an end
  if (l === '#again') { wrap = true; continue; }
  if (l.startsWith('@stream')) { ps.heard(l); rows = []; continue; }   // every tile again, from the top
  if (l.startsWith('@end ')) { end = parseInt(l.slice(5), 16); continue; }
  if (l.startsWith('#stat')) { console.log(name, l.slice(6)); continue; }
  if (l[0] !== '~') continue;
  if (drop) { drop = false; continue; }
  const before = pic.ends, wasFrozen = pic.frozen, framed = pic.frames;
  for (const r of records(l.slice(3))) {
    if (r < 0) { rows = []; wrap = false; continue; }
    if (rows.length && (r >> 4) < Math.max(...rows) - 1) {
      if (wrap) { wrap = false; rows = []; } else order++;
    }
    rows.push(r >> 4);
  }
  const changed = ps.got(l.slice(1), pic, t);
  if (!wasFrozen && pic.frozen) frozenAt = lastShown;
  if (pic.frozen) ok(fnv(pic) === frozenAt, 'after a lost line the picture shown stays until the answer');
  if (!frames) {                                 // what the page would show after this line
    if (changed && !screens.has(fnv(pic))) shownMixed++;
    continue;
  }
  if (pic.ends > before) {
    ends++;
    const h = fnv(pic), d = (draws.get(pic.frame) || []).findLast(x => x.h === h);
    if (!d) mixed++;
    else lat.push(t - d.ms);
    lastShown = h;
  } else if (changed && framed) {
    held++;                                      // HOLD_MS without an end: what there is
    lastShown = fnv(pic);
  }
}
if (frames) {
  ok(ends >= least, `ends of frames came (${ends}, at least ${least})`);
  ok(!mixed, `every picture shown at an end of frame is the screen at that draw (${mixed} of ${ends} are not)`);
  ok(!order, `a frame's tiles go top to bottom (${order} out of order)`);
  ok(fnv(pic) === end, 'at the end the picture shown is the screen');
  lat.sort((a, b) => a - b);
  console.log(`${name} frames: ${ends} ends, ${mixed} mixed, ${held} shown after ${HOLD_MS} ms without an end, draw to its end ${lat[lat.length >> 1] | 0} ms median, ${lat[lat.length - 1] | 0} ms most`);
} else {
  pic.release(Infinity);
  ok(fnv(pic) === end, 'at the end the picture is the screen');
  console.log(`${name} plain: ${shownMixed} pictures shown that the screen never was`);
}
if (fails) process.exit(1);
