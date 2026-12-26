// What the site says about each app: the build switch it goes by, the name the radio shows, a picture and a line or two.
// news: what each version brought, { '1.1': 'in a few words' }, for the radio's question and the Apps page.
// moved: in builds up to 1.0.7 (1.0.17 for SPECTRUM and the others moved on 2026-12-03) only, now one of the external
// flash's (lib/ours.js).
// An app of a newer version that is missing here still shows, with its switch's help text. id: src/module/modules.def.

export const APPS = [
  { id: 0, sw: 'ENABLE_APP_FM', name: 'FM RADIO', title: 'FM radio', cat: 'Listen', img: 'app_fm_rds',
    text: 'Broadcast radio from 64 to 108 MHz with presets and RDS. It needs a system built with FM, which the usual builds are.',
    news: { '2.0': 'Now an app of its own instead of part of the system', '2.1': 'The signal meter fills: it reads the FM receiver\'s level as the negative value it is', '2.2': 'A new look in panels and tags. It plays at the system\'s VOLUME and the knob sets the rest: no volume keys or tag. It shows the bars or wave SCOPE SHOWS picks for the main screen, moving with the sound, the station\'s call sign and type as tags and its time in the title bar; A/B shows the RDS page, which is in panels too', '2.3': 'After a crash at the start it says so in words, with the address for a bug report', '2.4': 'The RDS page\'s G, S and D cover the last 5 seconds, and G says what held the radio when RDS fell behind', '2.5': 'With RDS coming in but no station name (or a blank one between song titles), the call sign shows in its place instead of NO RDS YET', '2.6': 'A station that puts passing text in its name: its radio text scrolls large in the name\'s place, and the name goes on the line under it', '2.7': 'The signal bar under the frequency moves as the SDR app\'s meter: 10 times a second, falling back smoothly, with a peak hold', '2.8': 'A third view, DIAL: A/B goes from the bars to a tuning dial in their place (a scale of the band with a needle at the station), then to the RDS page, then back; EXIT goes back to the bars. The signal bar is twice as high', '2.9': 'The RDS page says NOT SENT for a type name, a time or alternative frequencies the station does not send, and RECEIVING while one is coming in. The time goes on by itself between the station\'s time signals. Alternative frequencies are listed only when heard twice in a proper list, and not the station\'s own. This needs the system of the same build', '2.10': 'The RDS page is laid out again: the name in a display window, the PI beside the tags, the radio text broken at spaces, MUSIC or SPEECH and TP as tags beside SYNC and PILOT, and the share of bad blocks. Rows with nothing yet show a waiting mark. The date is the local one, the AF row ends in +n when there are more, and the tag line no longer runs over. With this build\'s system the FM screen shows the frequency and the name in a display window as the main screen does', '2.11': 'MENU opens the radio\'s menu with the station still playing, and EXIT from its first page comes back to FM RADIO. It needs this build\'s system: on an older one MENU leaves the app. Opening another app, a scan or FREQ COPY from there closes FM RADIO first', '2.12': 'The RDS page shows a long radio text whole again: one that does not fit when broken at spaces is cut every 21 characters, where 2.10 dropped its end. With this build\'s system the name and the text lines sit centered in their panels, the time row no longer says NOT SENT after two missed time signals, and a station whose time signal carries no time gets NOT SENT', '2.13': 'The radio text scrolls smoothly, a pixel at a time. It needs this build\'s system', '2.14': 'The song scrolls and does not start over while the station sends it again; one that a station passes by in its name is put together and scrolls too', '2.15': 'The same, with its screens in the app instead of in the system', '2.16': 'Its data for the Mac app (!live)', '2.17': 'The level from red, weak, to green, strong', '2.18': 'More of the station for the Mac app (!live)' } },
  { id: 1, sw: 'ENABLE_APP_WEATHER', name: 'WEATHER', title: 'Weather', cat: 'Listen', img: 'app_weather',
    text: 'The NOAA and Canadian weather channels. It finds the strongest one when you open it.',
    news: { '1.1': 'Picks the strongest channel reliably: reads each one three times.',
            '1.2': 'FM RADIO\'s look: panels, the signal in segments, the seven channels as tags, the keys as badges, in the THEME colors.',
            '1.3': 'A black background instead of blue panels',
            '1.4': 'The system\'s new badges',
            '1.5': 'MHz beside the frequency',
            '1.6': 'The keys at the bottom as buttons',
            '1.7': 'Small text in light blue, easier to read from the side', '1.8': 'Its data for the Mac app (!live)', '1.9': 'The level from red, weak, to green, strong', '1.10': 'All seven levels for the Mac app (!live)' } },
  { id: 2, sw: 'ENABLE_APP_HEARD', name: 'HEARD', title: 'Heard', cat: 'Tools', img: 'app_heard',
    text: 'What you received last: where, for how long and how long ago. Pick one to go there.',
    news: { '1.1': 'The menu\'s list: the side and the channel number as badges, as on the main screen, then the name or frequency; the frequency large and how long it lasted under the list. The pick stays on its row when a new one comes in',
            '1.2': 'In the ISLAND style, rows as large as the menu\'s',
            '1.3': 'One row for each channel or frequency, the latest first, with how many times', '1.4': 'Its empty list in the letters of the rest' } },
  { id: 41, sw: 'ENABLE_APP_ZONES', name: 'BANKS', was: 'ZONES', title: 'Banks', cat: 'Tools', img: null,
    text: 'The banks (zones) and their channels. Press a number to use that bank on the selected side; add, rename and delete banks on the radio, or have the scan skip one, with undo.',
    news: { '2.7': 'Part of the firmware, and named ZONES',
            '2.8': 'Small text in light blue, easier to read from the side',
            '2.9': 'Skip in scan: a scan of all channels leaves the zone out',
            '2.10': 'Zones are called banks now',
            '2.11': 'Hold V/M to open it; a number uses that bank at once, 0 all channels, from a frequency too' } },
  { id: 42, sw: 'ENABLE_APP_THEME', name: 'THEME', title: 'Theme', cat: 'Tools', img: null,
    text: 'The colors of the radio\'s screens, and the fonts of the channel name and the menus.',
    news: { '1.7': 'Part of the firmware, and named THEME',
            '1.8': 'Dim text is brighter in every theme, easier to read from the side' } },
  { id: 43, sw: 'ENABLE_APP_SDR', name: 'SDR', title: 'SDR', cat: 'Listen', img: null,
    text: 'The band around your frequency as a spectrum over a waterfall. Listen to a signal, list the strongest, or watch one level. Receive only.',
    news: { '1.13': 'Part of the firmware. It keeps the settings of the app it was', '1.14': 'Its data for the Mac app (!live)', '1.15': 'A frequency sent by the Mac app is not replaced by AUTO\'s own look; dBm written as dBm' } },
  { id: 44, sw: 'ENABLE_APP_CHANS', name: 'CHANNELS', title: 'Channels', cat: 'Tools', img: null,
    text: 'The memory channels by name, all of them or a zone\'s. Put the side on one; rename and delete them, in the scan or out, in a zone or out, with undo.',
    news: { '2.0': 'Part of the firmware, with the look of ZONES', '2.1': 'SKIP on a zone the scan leaves out', '2.2': 'Zones are called banks now' } },
  { moved: true, id: 3, sw: 'ENABLE_APP_SPECTRUM', name: 'SPECTRUM', title: 'Spectrum', cat: 'Tools', img: 'app_spectrum',
    text: 'The band around your frequency as bars, with the peak marked.',
    news: { '1.1': 'EXIT stops listening and goes back to the sweep', '1.2': 'Up to 1300 MHz' } },
  { moved: true, id: 4, sw: 'ENABLE_APP_METER', name: 'SIGNAL METER', title: 'Signal meter', cat: 'Tools', img: 'app_meter',
    text: 'Level, S-units, peak and history for fox hunting, with a tick that speeds up.',
    news: { '1.1': 'Up to 1300 MHz' } },
  { moved: true, id: 5, sw: 'ENABLE_APP_CHANNELS', name: 'CHANNELS', title: 'Channels', cat: 'Tools', img: 'app_channels',
    text: 'Your channel list with names. Scroll, pick, talk.' },
  { moved: true, id: 6, sw: 'ENABLE_APP_APRS', name: 'APRS', title: 'APRS', cat: 'Digital', img: null, exp: true,
    text: 'Sends your position, lists the stations it hears, and sends and reads messages. Or set MODULATION to APRS: the main screen then shows each station it hears, takes messages and sends your beacon.',
    news: { '1.1': 'Messages: read, answer and send; a new receive mode', '1.2': 'MODULATION can be APRS: stations and messages on the main screen; beacons wait for a clear channel' } },
  { moved: true, id: 7, sw: 'ENABLE_APP_SUBGHZ', name: 'SUB-GHZ', title: 'Sub-GHz', cat: 'Digital', img: null, exp: true,
    text: 'Listens for 315 and 433 MHz remotes and reads their codes. Receive only.' },
  { moved: true, id: 8, sw: 'ENABLE_APP_MORSE', name: 'MORSE', title: 'Morse', cat: 'Digital', img: 'app_morse',
    text: 'Reads Morse off the air, sends what you type, and gives you practice groups.',
    news: { '1.1': 'EXIT stops sending first, then leaves' } },
  { moved: true, id: 9, sw: 'ENABLE_APP_BREAKOUT', name: 'BREAKOUT', title: 'Breakout', cat: 'Games', img: 'app_breakout',
    text: 'Bricks, a ball and a paddle.' },
  { moved: true, id: 10, sw: 'ENABLE_APP_CWBEACON', name: 'CW BEACON', title: 'CW beacon', cat: 'Digital', img: 'app_cwbeacon',
    text: 'Sends a line of Morse once, or every 1 to 30 minutes.',
    news: { '1.1': 'EXIT stops sending first, then leaves' } },
  { moved: true, id: 11, sw: 'ENABLE_APP_FCOPY', name: 'FREQ COPY', title: 'Frequency copy', cat: 'Tools', img: 'app_fcopy',
    text: 'Hold a transmitting radio nearby and it finds the frequency and tone, then saves both.' },
  { moved: true, id: 12, sw: 'ENABLE_APP_SNAKE', name: 'SNAKE', title: 'Snake', cat: 'Games', img: 'app_snake',
    text: 'Eat, grow, don\'t bite yourself.',
    news: { '1.1': 'A new game waits for your first key' } },
  { moved: true, id: 13, sw: 'ENABLE_APP_BTSCAN', name: 'BLE SCAN', title: 'BLE scan', cat: 'Bluetooth', img: null, exp: true, bt: true,
    text: 'Bluetooth LE devices around you, strongest first.' },
  { moved: true, id: 14, sw: 'ENABLE_APP_BTBEACON', name: 'BT BEACON', title: 'BT beacon', cat: 'Bluetooth', img: null, exp: true, bt: true,
    text: 'Makes the radio a beacon: its name, an iBeacon or a web address.',
    news: { '1.1': 'Sends the radio\'s own name' } },
  { moved: true, id: 27, sw: 'ENABLE_APP_FINDHUB', name: 'FIND HUB', title: 'Find Hub tracker', cat: 'Bluetooth', img: null, exp: true, bt: true,
    text: 'A tracker signal that Android phones nearby report. Needs a Python tool on your PC, run every 4 days, and is not in the Google app. Not tried on a radio yet.' },
  { moved: true, id: 28, sw: 'ENABLE_APP_TEXT', name: 'TEXT', title: 'Text messages', cat: 'Digital', img: null, exp: true,
    text: 'Text messages to other radios with this app, to UV-5R Minis with jakegarrett13-afk\'s mod, or to a UV-K5 with the UV_K5_playground messenger. Not tried on a radio yet.',
    news: { '1.1': 'Messages start with the radio\'s name', '1.2': 'Your message opens TEXT on their radio. 4 turns that off' } },
  { moved: true, id: 15, sw: 'ENABLE_APP_BTSERIAL', name: 'BT SERIAL', title: 'BT serial', cat: 'Bluetooth', img: null, exp: true, bt: true,
    text: 'A terminal over Bluetooth. Remote control and updates over Bluetooth need this one.',
    news: { '1.1': 'A link that is in use stays after EXIT' } },
  { moved: true, id: 16, sw: 'ENABLE_APP_BTCHIRP', name: 'BT CPS', title: 'Bluetooth CPS', cat: 'Bluetooth', img: null, exp: true, bt: true,
    text: 'Program the radio without the cable, from the web page\'s CPS or from CHIRP.',
    news: { '1.1': 'Shows the radio\'s own name', '1.2': 'Leaves the remote control its link', '1.4': 'Renamed from BT CHIRP' } },
  { moved: true, id: 17, sw: 'ENABLE_APP_BTINFO', name: 'BT INFO', title: 'BT info', cat: 'Bluetooth', img: null, exp: true, bt: true,
    text: 'The radio\'s Bluetooth address and what the chip can do.',
    news: { '1.1': 'EXIT goes back, other keys do nothing' } },
  { id: 18, sw: 'ENABLE_APP_SYSINFO', name: 'SYSTEM INFO', title: 'System info', cat: 'Tools', img: 'app_sysinfo',
    text: 'Battery, calibration, flash, channels and uptime. Opens from ABOUT with 1.',
    news: { '1.1': 'EXIT goes back, other keys do nothing', '1.2': 'The version is the release, or the commit it was built from', '1.3': 'The rows on a panel, EXIT as a key badge' } },
  { id: 40, name: 'TASK MANAGER', title: 'Task manager', cat: 'Tools', img: null, builtin: true,
    text: 'Memory, storage, what is running and the apps. In the SYSTEM menu.',
    news: { '1.1': 'MEMORY and STORAGE in panels; RUNNING as an info page and APPS as the menu\'s list, with the size and where it is stored; keys as badges', '1.3': 'The keys at the bottom as buttons' } },
  { moved: true, id: 19, sw: 'ENABLE_APP_WATERFALL', name: 'WATERFALL', title: 'Waterfall', cat: 'Tools', img: 'app_waterfall',
    text: 'The band over time as colors, so you can see what was sent a moment ago. Put the marker on it and tune there.',
    news: { '1.1': 'Keeps its rows when a call comes in', '1.2': 'Up to 1300 MHz' } },
  { moved: true, id: 20, sw: 'ENABLE_APP_FREQLIST', name: 'FREQ LIST', title: 'Frequency list', cat: 'Tools', img: 'app_freqlist',
    text: 'Calling frequencies, APRS, the ISS, marine, air and licence-free channels. Pick one and the VFO goes there.' },
  { moved: true, id: 21, sw: 'ENABLE_APP_MARINE', name: 'MARINE', title: 'Marine', cat: 'Listen', img: 'app_marine',
    text: 'The marine channels, ship and coast side. Receive only.' },
  { moved: true, id: 22, sw: 'ENABLE_APP_ANTENNA', name: 'ANTENNA', title: 'Antenna', cat: 'Tools', img: 'app_antenna',
    text: 'Type a frequency and it tells you how long to cut the wire, in centimetres and inches.' },
  { moved: true, id: 23, sw: 'ENABLE_APP_TIMER', name: 'TIMER', title: 'Timer', cat: 'Tools', img: 'app_timer',
    text: 'Stopwatch and countdown. The countdown can repeat, handy for the ten-minute ID.',
    news: { '1.1': 'Goes on in the background, shown by the battery' } },
  { moved: true, id: 24, sw: 'ENABLE_APP_HAMREF', name: 'HAM REF', title: 'Ham reference', cat: 'Tools', img: 'app_hamref',
    text: 'Phonetic alphabet, Q codes, RST and Morse to look up.' },
  { moved: true, id: 25, sw: 'ENABLE_APP_DODGE', name: 'DODGE', title: 'Dodge', cat: 'Games', img: 'app_dodge',
    text: 'Stay out of the way of the red, catch the green. It keeps getting faster.' },
  { moved: true, id: 26, sw: 'ENABLE_APP_REFLEX', name: 'REFLEX', title: 'Reflex', cat: 'Games', img: 'app_reflex',
    text: 'Wait for green, hit a key. Keeps your best time and your average.' },
];
export const APP_ROOM = 100;             // KB of the main flash for apps (src/module/map.h)
export const RUN_KB = 16;                // of them: where the external flash's apps run, on systems that can have those
export const roomOfVersion = files => APP_ROOM - (/\bMAP_RUN\b/.test(files['src/module/map.h'] || '') ? RUN_KB : 0);

const bySw = new Map(APPS.map(a => [a.sw, a])), byId = new Map(APPS.map(a => [a.id, a]));
export const appBySwitch = sw => bySw.get(sw) || null;
export const appById = id => byId.get(id) || null;

// a version's modules, from its src/module/modules.mk: {switch: {id, kb}}
export function modulesOfVersion(files) {
  const out = {}, t = files['src/module/modules.mk'];
  if (!t) return out;
  let sw = null;
  for (const l of t.replace(/\r/g, '').split('\n')) {
    const a = /^ifneq \(\$\((ENABLE_\w+)\),0\)/.exec(l), b = /APP_(SECTORS|UNITS)=(\d+).*APP_ID=(\d+)/.exec(l);
    if (a) sw = a[1];
    if (b && sw) { out[sw] = { id: +b[3], kb: b[2] * (b[1] === 'UNITS' ? 2 : 4) }; sw = null; }
  }
  return out;
}

// " · by @name" for a card's line of facts, the name a link to the GitHub profile; nothing without an author
export function appAuthor(author) {
  if (!author) return [];
  const a = document.createElement('a');
  a.href = 'https://github.com/' + author.slice(1); a.textContent = author; a.target = '_blank'; a.rel = 'noopener noreferrer';
  return [' · by ', a];
}

// an app's picture, or a tile with its first letters (the radio's own screen colours)
export function appPicture(a) {
  if (a.img || a.pic) {
    const i = document.createElement('img');
    i.src = a.pic || `img/${a.img}.png`; i.width = i.height = 96; i.alt = ''; i.loading = 'lazy';
    i.className = 'app-pic';
    return i;
  }
  const d = document.createElement('div');
  d.className = 'app-pic app-tile'; d.textContent = a.title.replace(/^(BT|BLE) /, '').slice(0, 4).toUpperCase(); d.setAttribute('aria-hidden', 'true');
  return d;
}

// Only inline HTTPS links are supported; all other card text stays literal text.
export function appText(text) {
  const out = [], pattern = /\[([^\]\r\n]+)\]\((https:\/\/[^\s<>"'()]+)\)/g;
  let end = 0;
  for (const match of text.matchAll(pattern)) {
    let url;
    try { url = new URL(match[2]); } catch { continue; }
    if (url.protocol !== 'https:' || !url.hostname || url.username || url.password) continue;
    out.push(text.slice(end, match.index));
    const a = document.createElement('a');
    a.href = url.href; a.textContent = match[1]; a.target = '_blank'; a.rel = 'noopener noreferrer';
    // the label says what the writer of the card likes, so ask first, showing where it goes; the card isn't picked
    a.onclick = a.onauxclick = e => { e.preventDefault(); e.stopPropagation(); if (e.button !== 2) leaving(a.href); };
    out.push(a); end = match.index + match[0].length;
  }
  out.push(text.slice(end));
  return out;
}

// "You're leaving this site": the full address, then Cancel or Continue.
export function leaving(href) {
  const make = (tag, cls, text) => { const e = document.createElement(tag); e.className = cls; e.textContent = text; return e; };
  const d = make('dialog', 'leaving', ''), acts = make('div', 'leaving-acts', '');
  const stay = make('button', '', 'Cancel'), go = make('button', 'primary', 'Continue');
  stay.type = go.type = 'button';
  stay.onclick = () => d.close();
  go.onclick = () => { d.close(); window.open(href, '_blank', 'noopener,noreferrer'); };
  d.onclose = () => d.remove();
  acts.append(stay, go);
  d.append(make('h2', '', "You're leaving Open UV-5R Mini"),
    make('p', '', "This link goes to a site that isn't part of this project. We don't run it or check what's on it."),
    make('p', 'leaving-url', href), acts);
  document.body.append(d);
  d.showModal();
}
