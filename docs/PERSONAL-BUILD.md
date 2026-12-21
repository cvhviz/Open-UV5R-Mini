# The personal build (branch `personal/cvh`)

This branch is [@cvhviz](https://github.com/cvhviz)'s personal build of Open UV-5R Mini, kept on the fork
[cvhviz/Open-UV5R-Mini](https://github.com/cvhviz/Open-UV5R-Mini). It is not the official firmware: that is
[MegaTheLEGEND/Open-UV5R-Mini](https://github.com/MegaTheLEGEND/Open-UV5R-Mini), and its README follows the note at
the top of this branch's [README](../README.md). The branch is the official code with about 145 commits on top, and the
official `main` is merged in from time to time. There is no warranty and no build of it is known to be safe to flash.
Most of it has been tested on the PC and in the emulator only. Earlier builds of it have run on one NRFB radio, the
latest being `ceb7b19` ([what has been tried on a radio](#what-has-been-tried-on-a-radio)).

## Pictures

The pictures are drawn by `python tests/ui_preview.py`, which runs the firmware's own screen code on the PC with made-up
stations, names and levels. They are not photographs of a radio. The screen is 128 x 128 pixels, shown here 4 times
larger.

### Main screen: the three WATCH MODE views

| SCOPE VIEW, quiet | SCOPE VIEW, receiving (WAVE) | SCOPE VIEW, receiving (BARS) | SCOPE VIEW, scanning |
| --- | --- | --- | --- |
| <img src="personal/scope-view-idle.png" width="192" alt="SCOPE VIEW, quiet"> | <img src="personal/scope-view-rx-wave.png" width="192" alt="SCOPE VIEW receiving, WAVE"> | <img src="personal/scope-view-rx-bars.png" width="192" alt="SCOPE VIEW receiving, BARS"> | <img src="personal/scope-view-scan.png" width="192" alt="SCOPE VIEW scanning"> |
| The spectrum around the frequency, with peak hold and the strongest signal on the PK row | The voice's level going by, in its level's color | The same sound as bars, taller toward the middle | The SCAN tag and the scan map: the level each look read |

| SINGLE VFO, quiet | SINGLE VFO, receiving | SINGLE VFO, scanning |
| --- | --- | --- |
| <img src="personal/single-vfo-idle.png" width="192" alt="SINGLE VFO, quiet"> | <img src="personal/single-vfo-rx.png" width="192" alt="SINGLE VFO receiving"> | <img src="personal/single-vfo-scan.png" width="192" alt="SINGLE VFO scanning"> |
| The name and the frequency large in one window, the badges under it | The name in green, the signal bar with its white peak segment, time and strength on the bottom line | A VFO scan, with the step in the window |

| DUAL WATCH, quiet | DUAL WATCH, a scan stopped on a signal |
| --- | --- |
| <img src="personal/dual-watch-idle.png" width="192" alt="DUAL WATCH, quiet"> | <img src="personal/dual-watch-scan-stopped.png" width="192" alt="DUAL WATCH, a scan stopped on side B"> |
| Both sides, the selected one in color | Side B heard a signal while it scanned |

### Menu and key help

| A menu section | The key help |
| --- | --- |
| <img src="personal/menu-channel.png" width="192" alt="The CHANNEL section of the menu"> | <img src="personal/key-help.png" width="192" alt="The key help"> |
| Item numbers as badges, each setting's value at the right of its row, the selected one's value in a display window | Keys in badges, headings in a band, how to press in yellow |

### FM RADIO

| BARS | DIAL |
| --- | --- |
| <img src="personal/fm-radio-bars.png" width="192" alt="FM RADIO, BARS"> | <img src="personal/fm-radio-dial.png" width="192" alt="FM RADIO, DIAL"> |
| The frequency and the station's name in a window, the signal bar, the sound as bars (always bars here, whatever SCOPE SHOWS says), RDS tags and radio text | A slide-rule dial: the needle stands still and the scale moves under it; the glow behind the needle is the tuning eye |

| The RDS page | The RDS page, NOT SENT |
| --- | --- |
| <img src="personal/fm-radio-rds.png" width="192" alt="The RDS page with every field"> | <img src="personal/fm-radio-rds-not-sent.png" width="192" alt="The RDS page with NOT SENT rows"> |
| Name, call sign, program type, PI, radio text, type name, clock, other frequencies, and the decoder's counters | A row the station does not send says NOT SENT, not an empty line |

The theme (the THEME app's colors) reaches these screens too. The preview has no scene in a second theme, so there is
no picture of one here.

## Differences from the official firmware

"Official" is `main` of MegaTheLEGEND/Open-UV5R-Mini on 2026-12-20. Every row is from this branch's commits. Unless
[the next section](#what-has-been-tried-on-a-radio) names it, a row has been tested on the PC or in the emulator only.

| Area | The personal build | The official firmware |
| --- | --- | --- |
| WATCH MODE | SCOPE VIEW, SINGLE VFO, DUAL WATCH, in that order. SCOPE VIEW takes SINGLE WATCH's place | SINGLE VFO, SINGLE WATCH, DUAL WATCH |
| SCOPE VIEW | One side, with a panel under its tags: the spectrum around the frequency while quiet (peak hold, auto scale, a steady floor, the strongest signal's frequency; the frequency itself is listened to 400 ms at a time between the spectrum's 50 ms bursts, and the spectrum waits while something is on it), the voice as WAVE or BARS while a signal is heard (SCOPE SHOWS in the menu), and a scan map while scanning | None |
| SINGLE VFO | A large view: the name and the frequency in one large window, with the badges kept | One side shown at the normal size |
| DUAL WATCH while scanning | The other side is still looked at while one side scans, and the scan goes on 0.5 s after the other side's signal ends | The other side is not checked while a side scans |
| Signal bar | Falls smoothly, holds a white peak segment, shows broadcast FM's level in color, and is painted only where it changes. Empty while nothing is received (the official build shows the noise floor in gray on one side). On one side a label in front names what it shows: RSSI, MIC or TX while sending, FM on broadcast FM | No smooth fall or peak hold |
| Spectrum colors | SCOPE VIEW's columns, the wave and the bars are in their level's color (green, yellow, red), scaled between the sound's recent low and high levels | Not applicable |
| Theme | The built-in apps (WEATHER, HEARD, TASKS), the SCAN tag, the call bars, the key help and the app update screen follow THEME's colors. The core's cable update screen keeps its fixed colors | THEME sets the system's screens; apps built as modules use the default colors |
| Key badges and panels | Keys as badges on the bottom line of every screen, item numbers as badges in menu rows, rows on tinted panels, the big name and the menu's value in display windows, ABOUT as tiles | Plain text rows |
| Key help | Keys in badges, headings in a band, the way to press (HOLD, X2, F) marked as a note | A plain list |
| Menu sections | CHANNEL, RADIO, SCAN, TRANSMIT, APPS, BLUETOOTH, DISPLAY/SOUND, POWER, SYSTEM. Eight settings rows a page, each setting's value at the right of its row | CHANNEL, SCAN, TRANSMIT, APPS, BLUETOOTH, SYSTEM |
| Scanning | A scan stops where it is on EXIT (it went back to where it began). Keys stop it on the press, without waiting for the let-go. The SCAN tag is in the accent color and no scan counter is shown | EXIT goes back to where the scan began; these keys act on the let-go |
| Priority channel | MENU, RADIO, PRIORITY: one channel checked each second, shown while it has a signal, and PTT-A sends on it meanwhile | None |
| REPLY SIDE | PTT-A sends on the side that last heard a signal, for 5 s, 10 s or until a key | None |
| END BEEP | A sound on this radio when a signal heard ends: OFF, BEEP, TWO-TONE or CHIRP | None |
| TONE SEEN | The CTCSS or DCS of a signal is read and shown when no receive tone is set | None |
| ROGER | OFF, STOCK, CHIRP 1, CHIRP 2 | OFF, ON |
| Zones | Written on the radio: CH ZONES in the CHANNEL menu puts a channel in a zone or takes it out, and the ZONES+ app adds, renames and deletes zones | The radio reads the zone table and does not write it |
| FREQ COPY and TONE SCAN | Built into the system as stock has them, with TONE SCAN as FREQ COPY's 0 key, and on BUTTON MAP | FREQ COPY is an app |
| BUTTON MAP | FREQ COPY as an action. A radio whose keys were never saved starts with `=` SCAN, `=` twice FREQ COPY, A/B HOLD WATCH MODE and MENU HOLD the HEARD app, besides `=` HOLD MONITOR and LAMP | Only `=` HOLD (MONITOR) and LAMP are set |
| Airband and broadcast FM | An 8.33 kHz airband step shown by channel names. Memory channels in 87.5 to 108 MHz open in WFM, and a channel keeps the width chosen on it. AM FIX is out of the menu and off, with airband received as stock does | AM FIX in the menu |
| RX LIGHT | DISPLAY/SOUND. ON: a reception lights the screen and keys and wakes a sleeping radio. STAY DARK: a screen that is dark when the reception starts (backlight timed out, or asleep) stays dark until a key or PTT; the sound and the green LED are as always. Not tried on a radio | A reception always lights the screen |
| CALL BREAK-IN | Whether a call on a channel interrupts an open app: ALL APPS, NOT FM APP (the FM RADIO app plays on, other apps give way), NEVER. It does nothing on the main screen | A call interrupts the app |
| FM RADIO views | The main screen's look. A/B goes from the BARS panel to DIAL to the RDS page. The signal bar is 4 rows high. Call sign, program type and stereo as tags, the station's clock in the title bar | A level bar, with a separate RDS page |
| FM RADIO, DIAL | A slide-rule dial behind glass, 64 to 108 MHz, 1 pixel for each 100 kHz, with a tuning eye. Not tried on a radio | None |
| FM RADIO, RDS page | PTYN, the clock and AF by the standard. A row says NOT SENT or RECEIVING, so an empty row is explained. Bad blocks, lost syncs and dropped samples are counted on the page | Text lines, with no word on what a station does not send |
| FM RADIO, MENU | MENU opens the radio's menu over FM RADIO and the station plays on | MENU does not open the radio's menu from FM RADIO |
| RDS decoder | A bit-timing slip that lost sync about every 100 s is fixed. Program type, TP, TA and music/speech only from a sure block, the same three times running. A 1024-sample ring. Sync is lost only when more than 35 of 50 blocks are bad | The decoder before these fixes |
| NRFB receive | The synthesizer's lock is checked after each receive calibration and calibrated again when it failed (RX RELOCKED, RX NO LOCK: RETUNE on the bottom line) | No check |
| Keys while a station is heard | After a slow tick (a menu or a screen drawn after a key) the squelch and the lock bit are read once, not once for each 10 ms owed, so one closed reading at a key press no longer mutes or closes a station. A key beep that only the radio chip could play is left out while a station is heard. Meant to end the cut at each key press in the menu, the help page or an app; from the code and the PC tests, not confirmed on a radio, and a squelch that reads closed for 30 ms after a redraw still mutes. Not changed, and meant: with dual watch on and the station on the other side, or a station held on the PRIORITY CH, any key but one in a game, TIMER, HAM REF or a quiet app goes back to the active side and leaves it. Switching views (WATCH MODE by F 8 or its menu row, from side B too) no longer sets the receiver up again, so a station is heard through it; the same for the tuning step, the transmit tone, shift, offset and power, SCAN MODE, HOME APP and PRIORITY CH, which change nothing that is received. In the emulator (`tests/viewkeep_emu.mjs`), not confirmed on a radio. Still a 30 ms mute: letting go of MONITOR on a station | The owed steps run back to back, so one closed reading can mute or close a station. Every step of a menu row, WATCH MODE too, starts the receiver again: about 30 ms of silence |
| Audit fixes of 2026-12-20: keys | The keypad settles in real time at any clock, the debounce counts the time between readings, and BLUETOOTH ON or OFF is applied only after the keys and PTT are let go | Key presses could be missed around switching BLUETOOTH |
| Audit fixes: saves | A save gets past a dirty slot (it could fail at every key press after a power loss mid-write). The VFOs and POWER OFF are always kept. The remote link's error answer and picture read are bounded | As before the audit |
| Audit fixes: radio | 1 ms after the chip's wake before the rest is written, stock's REG_73 for voice on NRFB, airband listening in the spectrum as the main receiver has it, VOX ends only its own transmissions and waits for quiet | As before the audit |
| Audit fixes: speed | The squelch bit is read once a 10 ms step, and bars and typed digits are painted only when they change | Read on every call |
| Scan audit fixes of 2026-12-21 | The fast scan's noise average no longer counts signals, is kept for each band and starts fresh with each scan, so busy channels do not make the scan pass the ones after them. A scan does not start or look while the radio transmits. Mapped SQUELCH + and -, REVERSE and CH TO VFO end a running scan and do nothing more, and MONITOR is ignored while a scan moves. An app's tune calls end a scan it started. Down from between two steps the first hop is the step under it, and no step is passed under 118 MHz. Temporary skips: a zone does not fall back to its SCAN ADD OFF channels, the skips are undone (ALL SKIPPED: UNDONE) when nothing else is left, and a channel skipped for now shows a SKIP tag in the note color. SEARCH started on a signal that stays goes one step on first. Squelch 0 scans as squelch 1 does, with the audio open. A candidate with a carrier is kept for three squelch readings, and a hit 12 dB over the open level gets the whole 300 ms. PC tests and emulator only ([testing.md](../testing.md), "Scan audit fixes") | A few busy channels raise the level a signal needs, squelch 0 stops a CARRIER scan on its first channel, and skipping every channel ends the scan until power-off |
| Key beep | The beep on a key press plays whole. The speaker amp stays on until the tone and 30 ms of silence behind it have gone into the DAC, counted in samples, and the tone and that silence go on into the DAC while the key's screen is drawn, so the amp goes off about 30 ms after the tone even in a long draw and is not on over an empty DAC there. If the DAC takes nothing for 300 ms the beep is ended, so the amp, VOX and SCOPE VIEW are not held. The LCD driver's hook for this is in the system only: the core (power-on and the cable update mode) is byte for byte as before. SCOPE VIEW's burst waits for the beep, and a key with a BUTTON MAP action starts one beep, not two. From the code and `tests/beep_host.py`, not confirmed on a radio. A key whose work blocks for more than 21 ms without drawing still gets its beep late, but whole | The amp is held by the main loop's clock and the DAC is fed once a pass: after MENU or EXIT (a pass of 65 ms or more) almost none of the 40 ms tone is heard, and after a shorter draw it is cut ("it kind of mute pops") |
| RAM | The main RAM region went from 97 % to 79 % used: the remote's picture is in the low RAM, and the channel sector buffer borrows the RDS ring | The region is nearly full |
| Size | NRFB system image 264,264 bytes of 311,296 | Not measured for this page |

Not in this branch yet: the three newest commits of the official `main` (the longer BACKLIGHT times).

## What has been tried on a radio

All on one NRFB radio. These are the ticked lines of [testing.md](../testing.md) that this branch added:

- UP and DOWN while scanning, in VFO and in channels (2026-12-16).
- The level that SCOPE VIEW's wave reads (REG_6F) follows the received voice (2026-12-17).
- SCOPE VIEW did not open the squelch for a modest repeater until MONITOR was held, while SINGLE VFO and DUAL WATCH
  heard it (2026-12-20). The spectrum's timing was changed for that; the change has not been on a radio yet.
- The main screen's signal bar shows broadcast FM's level, and it matched the reading at the bottom right (2026-12-15).
- FM RADIO 2.1's level meter fills on a station (2026-12-15).
- A first report on build `ceb7b19` (2026-12-20, section "First report from a radio"): MENU and EXIT register every
  time, also right after switching BLUETOOTH; after a transmission the channel still received or the radio showed a lock
  note (the report did not say which); a saved channel is there after a power cycle; the radio's screen shows correctly
  on the web page; receive and transmit audio sound as before.

These are short checks. The detailed lines for each feature in testing.md are not ticked. Everything else in the table,
and everything after `ceb7b19` (FM RADIO 2.8 to 2.12 and the DIAL view), is tested on the PC and in the emulator only.

## Build it yourself

Check which kind your radio is first: [README, "Which radio"](../README.md#which-radio). Then follow
[BUILDING.md](BUILDING.md) with this branch in place of the official code:

1. Install the tools (BUILDING.md, step 1).
2. Get this branch:

   ```
   git clone -b personal/cvh https://github.com/cvhviz/Open-UV5R-Mini.git
   cd Open-UV5R-Mini
   ```

3. Put the stock file for your kind and its to-stock patch in `firmware/`, then run `python tools/setup.py`
   (BUILDING.md, step 2, and its NRFB sections for the NRFB file names). A Hardware V1.0 radio with stock V0.26 needs
   `firmware/stock-nrf-v0.26-hw1.0.ufw` and the V0.27 to-stock patch (README, "Which radio").
4. For FM RADIO and Bluetooth, copy JieLi's libraries into `build/sdk/` (the `ENABLE_APP_FM` row of BUILDING.md, step 5).
   Without them the build leaves both out with a warning.
5. Build with the target for your kind:

   | Radio (suffix: hold 8 at power-on; hardware: MENU, Radio Info) | Stock firmware | Command | Result |
   | --- | --- | --- | --- |
   | `5RMINI NRF`, Hardware V1.7 | V0.27 | `make ufw TOOLCHAIN=<path>/pi32v2-llvm/bin` | `build/open-uv5r-mini.ufw` |
   | `5RMINI NRFB` | V0.04 | `make ufw-nrfb TOOLCHAIN=...` | `build/open-uv5r-mini-nrfb.ufw` |
   | `5RMINI NRFB` | V0.05 | `make ufw-nrfb05 TOOLCHAIN=...` | `build/open-uv5r-mini-nrfb-v0.05.ufw` |
   | `5RMINI NRF`, Hardware V1.0 | V0.26 | `make ufw-nrfhw10 ENABLE_SWAP_PTT=1 TOOLCHAIN=...` | `build/open-uv5r-mini-nrf-hw1.0.ufw` |

   The build should end with `ALL OK`. Nobody has run the Hardware V1.0 / V0.26 build on a radio, in the official code
   or in this branch, and its update mode is PTT-B + `=`.
6. Put it on the radio with the cable and `python tools/uv5r_flasher.py`, choosing **From file** (BUILDING.md, step 6).
   The flasher takes the kind from the stock file, and its default is the NRF V0.27 one. For another kind give it your
   own stock file (the Stock .ufw field, or `--stock firmware/stock-nrfb-v0.04-hw1.7.ufw`,
   `stock-nrfb-v0.05-hw1.7.ufw` or `stock-nrf-v0.26-hw1.0.ufw`), and choose the file from your row of the table.

## Cautions

- **Check your radio kind.** A file made for one kind must never go on another: NRF and NRFB differ, and an NRFB radio
  that shipped with V0.05 does not start after the V0.04 file. The README's "Which radio" has the details.
- **Keep the stock files.** The stock `.ufw` for your radio and its to-stock patch are how you go back (**Stock** in the
  flasher). Read [TESTING.md](TESTING.md) first and be ready for its rescue route.
- **The official web flasher builds the official code**, not this branch. To get this build, build it yourself as above
  and flash the file.
- **Apps from the official Apps page are built against the official firmware.** The personal apps (ZONES+, the SDR app
  and the others marked with a +) are in
  [cvhviz/UV-5R-Mini-Apps, branch my-apps](https://github.com/cvhviz/UV-5R-Mini-Apps/tree/my-apps).
- Builds of this branch up to `ceb7b19` have run on one NRFB radio. The newer commits have not been on any radio, and
  testing.md has no report of this branch on an NRF radio.
- Transmit limits are the official firmware's. This branch changes no transmit lock.

## Every change

- The commits: [commits on personal/cvh](https://github.com/cvhviz/Open-UV5R-Mini/commits/personal/cvh).
- The whole difference from the official `main`:
  [compare](https://github.com/MegaTheLEGEND/Open-UV5R-Mini/compare/main...cvhviz:Open-UV5R-Mini:personal/cvh).
- Locally, after the clone above: `git remote add upstream https://github.com/MegaTheLEGEND/Open-UV5R-Mini.git`,
  `git fetch upstream`, then `git log --oneline upstream/main..HEAD`.
- What a person should try on a radio, feature by feature: [testing.md](../testing.md).
