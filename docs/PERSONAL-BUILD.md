# Bandit compared with the official firmware

Bandit is [@cvhviz](https://github.com/cvhviz)'s personal build of Open UV-5R Mini. It is not the official firmware: that is
[MegaTheLEGEND/Open-UV5R-Mini](https://github.com/MegaTheLEGEND/Open-UV5R-Mini), whose README of the time Bandit started from it
is in [OFFICIAL-README.md](OFFICIAL-README.md). There is no warranty and no build of it is known to be safe to flash.
Most of it has been tested on the PC and in the emulator only. Builds of it up to Bandit 1.14 have run on one NRFB radio
([what has been tried on a radio](#what-has-been-tried-on-a-radio)). It began as the branch `personal/cvh`; the pictures here
are from then, and those of today's screens are in [ISLAND.md](ISLAND.md).

## Pictures

The pictures are drawn by `python tests/ui_preview.py`, which runs the firmware's own screen code on the PC with made-up
stations, names and levels. They are not photographs of a radio. The screen is 128 x 128 pixels, shown here 4 times
larger.

### Main screen: the three views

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
| VIEW and DUAL WATCH | Two settings since 2026-12-23. VIEW: SCOPE VIEW, SINGLE VFO, SPLIT VIEW (both sides). DUAL WATCH on or off in any of them: the one-side views have the other side in the footer, with a blue rim while it is watched, green with its level while it is heard | One WATCH MODE: SINGLE VFO, SINGLE WATCH, DUAL WATCH |
| SCOPE VIEW | One side, with a panel under its tags: the spectrum around the frequency while quiet (peak hold, auto scale, a steady floor, the strongest signal's frequency; the frequency itself is listened to 400 ms at a time between the spectrum's 50 ms bursts, and the spectrum waits while something is on it), the voice as WAVE or BARS while a signal is heard (SCOPE SHOWS in the menu), and a scan map while scanning | None |
| SINGLE VFO | A large view: the name and the frequency in one large window, with the badges kept | One side shown at the normal size |
| DUAL WATCH while scanning | The other side is still looked at while one side scans, and the scan goes on 0.5 s after the other side's signal ends | The other side is not checked while a side scans |
| Signal bar | Falls smoothly, holds a white peak segment, shows broadcast FM's level in color, and is painted only where it changes. Empty while nothing is received (the official build shows the noise floor in gray on one side). On one side a label in front names what it shows: RSSI, MIC or TX while sending, FM on broadcast FM | No smooth fall or peak hold |
| Spectrum colors | SCOPE VIEW's columns, the wave and the bars are in their level's color (green, yellow, red), scaled between the sound's recent low and high levels | Not applicable |
| Theme | The built-in apps (WEATHER, HEARD), the SCAN tag, the call bars, the key help and the app update screen follow THEME's colors. The core's cable update screen keeps its fixed colors | THEME sets the system's screens; apps built as modules use the default colors |
| Key badges and panels | Keys as badges on the bottom line of every screen, item numbers as badges in menu rows, rows on tinted panels, the big name and the menu's value in display windows, ABOUT as tiles | Plain text rows |
| Key help | Keys in badges, headings in a band, the way to press (HOLD, X2, F) marked as a note | A plain list |
| Menu sections | CHANNEL, RADIO, SCAN, TRANSMIT, APPS, BLUETOOTH, DISPLAY/SOUND, POWER, SYSTEM. Eight settings rows a page, each setting's value at the right of its row | CHANNEL, SCAN, TRANSMIT, APPS, BLUETOOTH, SYSTEM |
| Scanning | A scan stops where it is on EXIT (it went back to where it began). Keys stop it on the press, without waiting for the let-go. The SCAN tag is in the accent color and no scan counter is shown | EXIT goes back to where the scan began; these keys act on the let-go |
| PTT-A and PTT-B on hardware V1.0 | Since Bandit 1.18 one NRF build is for both hardware versions. The two buttons are on each other's pins on V1.0, and the radio reads which hardware it is from the factory's record on the chip (`src/app/version.c`). SYSTEM, SWAP PTT turns them round by hand, for a radio whose record names no hardware | A build of its own with `ENABLE_SWAP_PTT=1` |
| Priority channel | MENU, RADIO, PRIORITY: one channel checked each second, shown while it has a signal, and PTT-A sends on it meanwhile | None |
| REPLY SIDE | PTT-A sends on the side that last heard a signal, for 5 s, 10 s or until a key | None |
| END BEEP | A sound on this radio when a signal heard ends: OFF, BEEP, TWO-TONE or CHIRP | None |
| TONE SEEN | The CTCSS or DCS of a signal is read and shown when no receive tone is set | None |
| ROGER | OFF, STOCK, CHIRP 1, CHIRP 2 | OFF, ON |
| Zones | Written on the radio: CH ZONES in the CHANNEL menu puts a channel in a zone or takes it out, and the ZONES+ app adds, renames and deletes zones | The radio reads the zone table and does not write it |
| FREQ COPY and TONE SCAN | Built into the system as stock has them, with TONE SCAN as FREQ COPY's 0 key, and on BUTTON MAP | FREQ COPY is an app |
| BUTTON MAP | FREQ COPY as an action. A radio whose keys were never saved starts with `=` FREQ COPY, `=` twice SCAN, A/B HOLD VIEW, V/M HOLD BANKS and MENU HOLD the HEARD app, besides `=` HOLD MONITOR and LAMP | Only `=` HOLD (MONITOR) and LAMP are set |
| Airband and broadcast FM | An 8.33 kHz airband step shown by channel names. Memory channels in 87.5 to 108 MHz open in WFM, and a channel keeps the width chosen on it. AM FIX was taken out (off since 2026-12-18, its code gone in Bandit 1.13), with airband received as stock does | AM FIX in the menu |
| Signal colors | Every signal bar and number goes from red, weak, over yellow to green, strong, with no steps in it: all green from S9 (`src/ui/level.h`, Bandit 1.12). The microphone, the wave and the spectrum keep green to red | Green under S9, yellow, red from S9+20 |
| TEXT | DISPLAY/SOUND, since Bandit 1.19. SHARP, as it comes: the letters with firm edges. SMOOTH: smoothed, as they were until 1.18. Letters only; the icons and the round corners stay smooth (`ISL_Edge` in `src/ui/island_text.c`). Not tried on a radio | One look, smoothed |
| LIGHT ON RX | DISPLAY/SOUND (RX LIGHT until Bandit 1.11). ON: a reception lights the screen and keys and wakes a sleeping radio. OFF: a screen that is dark when the reception starts (backlight timed out, or asleep) stays dark until a key or PTT; the sound and the green LED are as always. Not tried on a radio | A reception always lights the screen |
| First key on a dark screen | The first press of a key on a dark screen lights it and does nothing else; the next press acts. Dark means the backlight timed out, LIGHT ON RX off kept it off, the sleep warning blinks a screen that was already dark, or the radio is asleep. A screen that an open app lit itself is not dark. The hold, the repeat and a double press of that key do nothing either, and an open app does not see it. PTT always transmits at the first press, and while PTT is down or the radio transmits every key acts: a digit, `*`, `#` or `=` late in a long transmission still sends its DTMF tone or the 1750 Hz burst, although the backlight's time runs out during a transmission. After a transmission longer than the BACKLIGHT time the screen is dark, and the first key then only lights it. A moving scan does not keep the screen lit: on a dark screen the first key lights it and the scan goes on, the second key stops it (on a lit screen one key stops it, as before). The press that only lights the screen starts the AUTO LOCK's 15 s and the menu's time-out again. A key pressed while the backlight is still dimming out acts, and so does a key pressed from the PC or phone while the radio is awake. In the sleep warning a screen that was lit until the blinking began acts on the first key, so with BACKLIGHT ALWAYS a key is lost only asleep. No setting. Not tried on a radio | A key on a screen whose backlight timed out lights it and acts. Only the key that wakes a sleeping radio does nothing else |
| CALL BREAK-IN | Whether a call on a channel interrupts an open app: ALL APPS, NOT FM APP (the FM RADIO app plays on, other apps give way), NEVER. It does nothing on the main screen | A call interrupts the app |
| Home apps | None since Bandit 1.13: the main screen is always the radio's own | HOME APP and SET AS HOME? let an app take the main screen's place |
| TASK MANAGER | None since Bandit 1.13 (a gap in `src/module/modules.def`). Apps open and are deleted in the APPS list, and Bandit Control installs them | In SYSTEM: memory, storage, what runs, the apps |
| The screen's picture on a computer | Not sent since Bandit 1.13 (`features.mk` ENABLE_SCREEN_PICTURE): `!pic` answers @err and `!caps` does not offer it. Bandit Control draws its own screens from `!live` | The web remote shows the radio's screen |
| The sound sent to a computer | From 24 kHz through a filter since Bandit 1.14, level to 2.5 kHz; by cable, for a program that asks (`!audio 1 8`), at 8 kHz and level to 3.4 kHz (`src/app/audiolink.c`). The answer says the rate: `@audio 1 out 3 at 8` | 6 kHz, the mean of four samples: 2.5 dB less at 2.5 kHz, and what is above 3 kHz comes back folded into the voice |
| What is sent of it | Since Bandit 1.15 also what WEATHER, SDR and FM RADIO play, and a station on the main screen. WEATHER and SDR hear with the main receiver, as the main screen. Broadcast FM comes from the processor's own receiver: its samples are taken before the volume (`src/platform/jl_sdk/fmrx.c` FMRX_Listen), by cable only, as Bluetooth ends with FM. `!caps` says `appsound`. Not tried on a radio | Only the main screen's channels |
| At power-on | The logo, BAND in blue and IT in white, with OPEN UV-5R MINI as wide under it (`src/ui/island.c` ISL_LogoDraw, Bandit 1.16), until a picture is sent to the radio. It notes that one was (`src/store/settings.h` SETTINGS_PIC_OWN), as nothing else tells it from the picture stock keeps at the same place | The picture in the flash, or none |
| What an app says of itself | Since Bandit 1.16 also `~LB` (`src/app/live.h`): the rest of what a station sends (code, music or speech, traffic, other frequencies, how much of its data comes whole), and the level of all seven weather channels, which `!go s` looks at again | Not in it |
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
| Size | NRFB system image 297,648 bytes of 311,296 (Bandit 1.19) | Not measured for this page |

Not in this branch yet: the three newest commits of the official `main` (the longer BACKLIGHT times).

## What has been tried on a radio

All on one NRFB radio. These are the ticked lines of [testing.md](../testing.md) that this branch added:

- UP and DOWN while scanning, in VFO and in channels (2026-12-16).
- The level that SCOPE VIEW's wave reads (REG_6F) follows the received voice (2026-12-17).
- SCOPE VIEW did not open the squelch for a modest repeater until MONITOR was held, while SINGLE VFO and DUAL WATCH
  heard it (2026-12-20). The spectrum's timing was changed for that. On 2026-12-25 (Bandit 1.10, BLUETOOTH off) a factory radio beside
  it still opened on a station where this one did not, and closed sooner after it: see Bandit 1.11 in testing.md.
- The main screen's signal bar shows broadcast FM's level, and it matched the reading at the bottom right (2026-12-15).
- FM RADIO 2.1's level meter fills on a station (2026-12-15).
- A first report on build `ceb7b19` (2026-12-20, section "First report from a radio"): MENU and EXIT register every
  time, also right after switching BLUETOOTH; after a transmission the channel still received or the radio showed a lock
  note (the report did not say which); a saved channel is there after a power cycle; the radio's screen shows correctly
  on the web page; receive and transmit audio sound as before.

These are short checks. The detailed lines for each feature in testing.md are not ticked. Everything else in the table,
and everything after `ceb7b19` (FM RADIO 2.8 to 2.12 and the DIAL view), is tested on the PC and in the emulator only.

## Build it yourself

Check which kind your radio is first: [Which radio](OFFICIAL-README.md#which-radio). Then follow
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
   | `5RMINI NRF`, Hardware V1.0 | V0.27 | `make ufw TOOLCHAIN=...`, the same as V1.7 since Bandit 1.18 | `build/open-uv5r-mini.ufw` |
   | `5RMINI NRF`, Hardware V1.0 | V0.26 | `make ufw-nrfhw10 TOOLCHAIN=...` | `build/open-uv5r-mini-nrf-hw1.0.ufw` |

   The build should end with `ALL OK`. No Bandit has run on a Hardware V1.0 radio; owners report that the official
   firmware does. The update mode of such a radio is PTT-B + `=`.
6. Put it on the radio with the cable and `python tools/uv5r_flasher.py`, choosing **From file** (BUILDING.md, step 6).
   The flasher takes the kind from the stock file, and its default is the NRF V0.27 one. For another kind give it your
   own stock file (the Stock .ufw field, or `--stock firmware/stock-nrfb-v0.04-hw1.7.ufw`,
   `stock-nrfb-v0.05-hw1.7.ufw` or `stock-nrf-v0.26-hw1.0.ufw`), and choose the file from your row of the table.

## Keys and apps

The short version is [Using Bandit](KEYS.md). This one has every detail. Everything here is read from the source (this branch and the apps'
`my-apps` branch). It is not a report from a radio. The radio shows the same lists itself: see "The key help" below.

In the tables HOLD is half a second, and F is the `#` key pressed and let go before the next key.

### The main screen

| Key | Press | HOLD, or F then the key |
| --- | --- | --- |
| 0 to 9 | Types a channel number (3 digits) in channel mode, a frequency in VFO mode | See the next rows |
| 1 | | The next tuning STEP |
| 2 | | A/B |
| 3 | | VFO/MR |
| 4 | | FREQ COPY |
| 5 | | SDR |
| 6 | | POWER, low or high |
| 7 | | VOX on or off. F then 7 only: 7 held does nothing |
| 8 | | VIEW: the next one |
| 9 | | MONITOR on or off |
| 0 | | The FM RADIO app, if it is in the radio (a low beep if not) |
| `#` | F on, F off | HOLD: F LOCK, F stays on for every key until `#` or EXIT |
| `*` | W/N (and WFM where broadcast FM is received). While typing a frequency: the decimal point | HOLD 1 second: key lock on or off |
| UP, DOWN | The next channel, or one step in frequency | F then UP or DOWN: SQUELCH + or - |
| MENU | The menu. While typing: done | HOLD: BUTTON MAP's MENU HOLD (default: the HEARD app) |
| EXIT | While typing: drops what was typed | F then EXIT: F off |
| A/B | The other side. In SCOPE VIEW and SINGLE VFO the two sides change places | HOLD: BUTTON MAP's A/B HOLD (default: VIEW). F then A/B: REVERSE |
| V/M | VFO mode or channel mode | HOLD: BUTTON MAP's V/M HOLD (default: BANKS; there 0 to 9 use that bank at once, 0 is all channels). F then V/M: the channel into the VFO |

The `=` and LAMP buttons and the two PTT keys, with what BUTTON MAP gives them on a radio whose keys were never saved:

| Button | Default |
| --- | --- |
| `=` pressed | FREQ COPY. While scanning it stops the scan |
| `=` pressed twice (the second within 0.3 s) | SCAN: starts a scan |
| `=` held | MONITOR, open while it is held. While transmitting, `=` held sends the 1750 Hz tone, whatever is set |
| LAMP pressed | LAMP: the flashlight off, on, strobe |
| LAMP held | LAMP: the same |
| EXIT held | The key help. Not in BUTTON MAP: it cannot be changed. On an app in the menu it asks to delete the app |
| PTT-A, PTT-B | With one side shown (SCOPE VIEW, SINGLE VFO) PTT-A sends on the side shown and PTT-B on the other. In SPLIT VIEW PTT-A sends on side A and PTT-B on side B. The same with DUAL WATCH on and the other side heard |

`=`, the two LAMP rows and the three HOLD buttons do what BUTTON MAP says on the main screen only, with the keys unlocked,
and `=` and LAMP not while a number is being typed. On every other screen LAMP pressed or held is the flashlight
while its row is LAMP, and does nothing otherwise. With the
keys locked LAMP works only where its row is LAMP. A held digit or `#` does its second job only when nothing
is being typed and no scan runs.

**The key help.** Hold EXIT on any screen (on an app in the menu that asks to delete it): the radio lists what the keys do on that screen, with YOUR BUTTONS (what
BUTTON MAP is set to) first on the main screen's page. UP and DOWN scroll it, EXIT goes back. It opens with the keys
locked too. In an app it shows the app's own keys, and under FROM MAIN SCREEN the buttons set to open that app.

**The three views.** VIEW goes SCOPE VIEW, SINGLE VFO, SPLIT VIEW and around again. Four ways to step it: hold 8,
F then 8, hold A/B (the default of A/B HOLD), or MENU, RADIO, VIEW. The keys in the tables above are the same in
all three; only A/B and the PTT keys differ, as their rows say. What SCOPE VIEW draws while a signal is heard (WAVE or
BARS) is SCOPE SHOWS in the menu's DISPLAY/SOUND section.

**While scanning.** A scan starts with `=` twice, or from the menu's SCAN section.

| Key | While a scan runs |
| --- | --- |
| UP, DOWN | The scan goes on that way, also from a signal it stopped on |
| 0 | Skips for now the channel or frequency the scan is stopped on. Away from a signal it says SCAN NOT HOLDING |
| 1 | Undoes the skips (SKIPS CLEARED) |
| `=` | Stops the scan at once (with `=` PRESS set to SCAN, or to FREQ COPY with `=` DOUBLE set to SCAN) |
| 2 to 9, MENU, EXIT, A/B, V/M | Stops the scan where it is. A held key counts as a press |
| `*` | Stops the scan when it is let go. Held 1 second it is the key lock, not a stop |
| `#` | F on or off, and the scan goes on. There is no hold, and F does nothing until the scan has stopped |
| LAMP | What LAMP PRESS says, and the scan goes on: the flashlight by default. Set to SCAN, A/B, VFO/MR, W/N, SQUELCH + or -, REVERSE or CH TO VFO it stops the scan. Held: the same with what LAMP HOLD says |

**A dark screen.** The first key pressed on a dark screen (backlight timed out, LIGHT ON RX off, or asleep) only
lights it. The next press acts. So with the screen dark, stopping a scan takes two presses. PTT always transmits at
the first press. The row "First key on a dark screen" in
[Differences from the official firmware](#differences-from-the-official-firmware) has the details.

### BUTTON MAP

MENU, SYSTEM, BUTTON MAP. Eight rows, each set to one action:

| Row | The press |
| --- | --- |
| `=` PRESS | `=` pressed once |
| `=` DOUBLE | `=` pressed twice |
| `=` HOLD | `=` held |
| LAMP PRESS | LAMP pressed |
| LAMP HOLD | LAMP held |
| A/B HOLD | A/B held |
| V/M HOLD | V/M held |
| MENU HOLD | MENU held |

The actions, in the radio's order: NONE, MONITOR, SCAN, A/B, VFO/MR, W/N, POWER, LAMP, VIEW, KEY LOCK,
SQUELCH +, SQUELCH -, REVERSE, CH TO VFO, TEMP SKIP, FREQ COPY, DUAL WATCH (on and off). TEMP SKIP is the 0 key of a scan.

After those come the apps in the radio, by name, in the menu's order. A button set to an app opens it from the main
screen. An app that declares shortcuts (`APP_SHORTCUTS` in its source, up to four) adds a choice for each under its
own, as `APP NAME`: the button then opens the app and tells it which one. An app that offers a mode (`APP_MODE`,
`APP_MODES` or `APP_RF`) cannot have shortcuts.

| App | In BUTTON MAP | Shortcuts of its own |
| --- | --- | --- |
| SDR (built in since 1.13) | SDR | SDR LIST, SDR LEVEL, SDR AUTO (`APP_SHORTCUTS "LIST,LEVEL,AUTO"`): see [SDR 1.8](#sdr-18) |
| ZONES+ 2.4 | ZONES+ | None |
| THEME+ 1.4 | THEME+ | None |

V/M HOLD is BANKS by default (CH TO VFO until 2026-12-24; a radio saved with that gets BANKS once). With `=` DOUBLE set to something, a single `=`
press waits 0.3 s for a second one before it acts.

### The apps

**Install.** On the [Apps page](https://megathelegend.github.io/Open-UV5R-Mini/remote.html#apps), under "Apps from
other people", paste this link, then use Install on each app's card:

```
https://github.com/cvhviz/UV-5R-Mini-Apps/tree/my-apps
```

The Apps page builds apps against the official firmware (see [Cautions](#cautions)).

**Open.** MENU, APPS, the app's row, MENU. Or set a button to it in BUTTON MAP. EXIT held on an app's row in the menu
asks to delete the app.

**In every app.** LAMP is the flashlight (while LAMP PRESS is LAMP), EXIT held is the app's key help, `*` held is the key lock. `#` is F for one
key: F then UP is the app's `#` and F then DOWN is its `*` (SDR takes `#` for an F of its own instead). The BUTTON MAP
buttons do not act inside an app. PTT is not ignored: it leaves the app, and the same press then transmits as on the
main screen. SDR is the exception: it claims PTT, so a press there sends nothing and the app stays open.

#### SDR 1.8

A panadapter: it only receives. It opens on the radio's own frequency and in its mode; the rest is as it was left, the
view too. Three views, A/B from one to the next: PAN (the spectrum and waterfall), LIST (the strongest signals of the
last sweeps: four large rows of the seven kept, each with its frequency, how long ago and its level), LEVEL (one
frequency's level, large, with an S-meter, lowest, average, highest and a history). LEVEL listens all the time, except
on a frequency the radio cannot tune (660-840 MHz): there it shows `---`, and UP, DOWN, 4, 6 and 5 act as in "PAN,
sweeping". It has no menu and no held keys of its own; the bands under F 4 and F 6 are its presets. It is part of the
firmware since 1.13; its settings are in the last two sectors of the app area.

"Listening" below means a frequency is heard: after MENU, when AUTO took a signal, after F 5, or in LEVEL.

| Key | PAN, sweeping | PAN, listening | LIST | LEVEL (always listening) |
| --- | --- | --- | --- | --- |
| UP, DOWN | Cursor one column | The next channel by the VFO's channel step: 100 kHz in WFM, a 25th of the step in USB, the 8.33 kHz channels in the airband (118-137 MHz) with the VFO's step at 2.5 kHz | The row | As PAN, listening. The bottom line's STEP is this step |
| 4, 6 | Pan a quarter of the span | Fine tune: 1 kHz, 100 Hz in USB, 50 kHz in WFM | As PAN | Fine tune |
| 2, 8 | Zoom in, zoom out | The same | The same | The same |
| 5 | Center on the cursor | Nothing | As PAN | Nothing |
| 7, 9 | Cursor to the previous or next signal over the squelch | Leave this signal and listen to the previous or next one, or sweep again if there is none that way. AUTO does not take the signal left again for 30 s | As PAN | To the previous or next signal. With none that way it stays on this one |
| 0 | The next mode that can be heard at the cursor's frequency. Mostly NFM, FM, AM, USB: WFM comes only where the FM receiver reaches (64-108 MHz), and not if it failed to start. In 87.5-108 MHz NFM and FM are heard as WFM, so there it is AM, USB, WFM. All five come only in 64-87.5 MHz | The same, heard at once | The same | The same |
| 1 | Trace: LIVE, AVG, PEAK | The same | The same | RESET: lowest, average, highest and the history |
| 3 | AUTO LISTEN on or off | The same | The same | The same |
| `*` | AUTO SQUELCH: 10 dB over the noise floor. Before the first sweep has measured the floor (SDR opened straight into LEVEL, for one) it shows NO SWEEP YET and changes nothing | The same | The same | The same |
| MENU | Listen at the cursor: on the signal there if the column is over the squelch, else on the radio's own or the typed frequency if it is in the column, else on the column's first channel | Stop listening, sweep again. With AUTO LISTEN on, AUTO does not take that signal again for 30 s | Listen to the row's signal, in the mode it was found in, shown in PAN | Nothing |
| V/M | Save the cursor's signal in the first empty channel, receive only | Save the frequency heard, with the tone read from it | Save the row's frequency | Save the frequency heard |
| A/B | To LIST | To LIST, still listening | To LEVEL, which listens on the cursor's frequency, or goes on with what is heard | To PAN: the listening stops and the sweep goes on |
| `=` | Type a frequency | The same | The same | The same |
| EXIT | Leave, with the radio's VFO as it was before | The same | The same | The same |
| PTT | RECEIVE ONLY: see below | The same | The same | The same |

In PAN and LIST a frequency listened to that has been quiet for a second lets the sweep go on in short bursts between
the listens, so the picture and LIST stay current. Not in WFM, not for a signal AUTO took (that listen ends by itself
after 1.5 s of quiet), and not with the radio's own squelch at 0.

F in SDR is `#`: it waits 3 seconds for the next key, and `#` again or EXIT lets it go. With the key lock on, `#` does
not start F. A key with no second job (7, 9, `*`, A/B, V/M, `=`) does its first job after F, and F is used up: F then
A/B changes the view, F then `=` starts typing.

| F then | What it does |
| --- | --- |
| MENU | Leave tuned: back to the main screen with the radio's VFO on the frequency heard, or with nothing heard on the low edge of the cursor's column, in the mode SDR had it. The radio comes back in VFO mode with no shift, also when it was on a memory channel before. NOT IN RANGE where the radio cannot tune |
| UP, DOWN | Squelch up or down 3 dB. Held, it repeats |
| 2, 8 | Volume up or down, 0 to 15, the menu's VOLUME. F stays on, so 2 and 8 again go on with it. The volume is kept when SDR is left |
| 5 | CALL jump: to the radio's own frequency, and listen there. The view stays. In PAN, MENU stops |
| 1 | HOLD: the sweep stops, or goes on. While listening in PAN or LIST: the bursts between the listens stop (HOLD: LISTEN ONLY), or go on. NOT WHILE LISTENING in LEVEL and in WFM |
| 3 | Skip, or unskip: LIST's row, the frequency heard, or the cursor's column. Up to 8 are kept: a ninth pushes the oldest out. AUTO, 7, 9 and LIST pass a skipped one by, and its rows leave LIST at once. Skipping the frequency heard stops the listening and the sweep goes on, except in LEVEL |
| 0 | Clear the skips |
| 4, 6 | The previous or next band, shown in PAN: 2M 144-148, 70CM 432-448, AIR 118-138, MARINE 156-162, WEATHER 162.4, FRS GMRS 462, FM BCAST 88-108. A band sets the span and the mode too (NFM for 2M and 70CM, AM for AIR, FM for the rest), puts the cursor in the middle and stops any listening |

| Key | While typing a frequency (after `=`) |
| --- | --- |
| 0 to 9 | Up to 8 digits: three for the MHz, then the decimals. 1465 then MENU is 146.500. The eighth digit finishes it |
| `*` | Deletes the last digit |
| MENU or `=` | Goes there. LEVEL listens on it at once. NOT IN RANGE where the radio cannot tune |
| EXIT | Drops it |

**The top bar** is the radio's own, with the battery and the key lock's padlock. In it: the view's name (SDR PAN, SDR
LIST, SDR LEVEL; the "SDR" goes when there is no room), a yellow F at the left while F waits for its key, and one pill
at the right:

| Pill | What it means |
| --- | --- |
| SWEEP | The band is being swept |
| HOLD | The sweep is stopped (F 1) |
| LISTEN | A frequency is listened to, and its squelch is closed |
| RX | A frequency is listened to, and a signal is heard |
| IDLE | Nobody has touched the radio for a while: nothing is drawn. See below |

Under the frequency are the pills for the mode heard, the trace when it is not LIVE (AVG or PEAK, short AV or PK),
AUTO (short A) and the station's CTCSS or DCS tone once it is read. In PAN and LIST the level in dBm is at the right
(the number alone when there is no room for the letters); LEVEL has it large instead. PAN's bottom line has the band's
two ends and the span, LEVEL's the STEP and the squelch. Under the spectrum a blue tick is a memory channel, a red
tick a skipped frequency and a green tick a call.

**CALL.** SDR has the receiver to itself, so a call on the radio's own frequency does not come over it. Once a sweep
it looks there itself. A signal there on two sweeps in a row shows as a CALL pill by the frequency, the green tick and
the note CALL: F 5 GOES THERE.

**Idle.** After the shorter of the BACKLIGHT and SLEEP times with no key and nothing heard, the pill is IDLE, the
bottom line IDLE: SCREEN RESTS, and nothing more is drawn. The sweep goes on, so LIST, the peaks, the waterfall and
CALL are current for whoever comes back. From SLEEP's time on the sweep rests too (IDLE: ANY KEY SWEEPS), or with AUTO
on goes on slowly (IDLE: AUTO LISTENS ON). Any key, or a signal heard, brings the picture back. With BACKLIGHT on
ALWAYS and SLEEP off it never idles.

**PTT.** SDR claims PTT while it is open: a press shows RECEIVE ONLY, sends nothing and does not close the app. To
transmit, leave with EXIT, or with F MENU to take the frequency along.

**BUTTON MAP.** SDR declares three shortcuts, so BUTTON MAP has four choices for it: SDR opens it as it was left, SDR
LIST opens it in LIST, SDR LEVEL in LEVEL (listening on the radio's own frequency), SDR AUTO in PAN with AUTO LISTEN
on.

**On a 1.0.25 radio** the app runs, but that system cannot tell an app its settings or the key lock. So there is no
idle, the pill does not make room for the padlock, and `#` starts F with the keys locked too. Everything else is the
same. On a system without the key claim SDR has no F of its own and does not hold PTT: `*` is then squelch down and
F then UP squelch up, the F table above and AUTO SQUELCH are not there, and PTT is as in "In every app".

#### ZONES+ 2.4

Sets the zone of the selected side, and adds, renames and deletes zones. No key in it changes side. `*` works on a
system with zone writing, which this build has; elsewhere it says UPDATE THE SYSTEM.

| Screen | Key | What it does |
| --- | --- | --- |
| The zone list | UP, DOWN | Move, around the ends. The first row is ALL CHANNELS (no zone), then the zones |
| | 0 to 9 | Go to that zone number; 0 is ALL CHANNELS. 1 waits 1.5 s for a second digit when there is a zone 10 or higher, 2 when there is a zone 20 or higher |
| | MENU | Use the zone on the selected side, and leave. On ALL CHANNELS: the side leaves its zone. Not on a side that is on VFO (SIDE A IS ON VFO), and not a zone with no filled channel (THE ZONE IS EMPTY) |
| | V/M | The zone's channels. An empty zone says NO CHANNELS IN IT, and ALL CHANNELS says ALL: USE THE RADIO |
| | `*` | The actions |
| | EXIT | Leave, nothing changed |
| A zone's channels | UP, DOWN | Move |
| | Three digits | Go to that channel number, if it is in the zone |
| | MENU | Use the zone and leave on that channel |
| | EXIT | Back to the list |
| The actions | UP, DOWN | ADD A ZONE, RENAME IT, DELETE IT, UNDO LAST CHANGE (the ones that apply) |
| | MENU | Pick |
| | EXIT | Back |
| A zone's name | 2 to 9 | Letters, as on a phone. 0 is a space, 1 is punctuation. Up to 12 characters |
| | `#` | Letters or numbers |
| | `*` | Deletes the last character |
| | UP, DOWN | Changes the last character, or puts a first one in |
| | MENU | Save. An empty name is not saved (NO NAME: NOT SAVED) |
| | EXIT | Back, nothing saved |
| DELETE ZONE | MENU | Delete. The zone's channels stay in the radio |
| | EXIT | Keep |

#### THEME+ 1.4

The colors of the radio's screens. Colors you pick are not on the radio until 2 (APPLY). 3 (DEFAULTS) and a font act
at once.

| Screen | Key | What it does |
| --- | --- | --- |
| The role list | UP, DOWN | Choose a role |
| | MENU | Pick its color |
| | 1 | Presets |
| | 2 | APPLY |
| | 3 | DEFAULTS: the default colors are back at once. It does not ask, and needs no APPLY |
| | 4 | Fonts |
| | EXIT | Leave. With colors not applied it asks once: EXIT leaves, any other key goes back. After going back, the next EXIT leaves without asking |
| The color palette | UP, DOWN | A row |
| | 4, 6 | A column |
| | MENU | Take the color |
| | EXIT | Back |
| Presets | UP, DOWN | Move |
| | MENU | Use it in the list. 2 there applies it |
| | EXIT | Back |
| Fonts | UP, DOWN | Move |
| | 4, 6 | What the font is for: 4 NAME (the channel name), 6 MENUS |
| | MENU or 2 | Use the font, at once |
| | EXIT | Back |
| A notice | EXIT | Leave THEME+ (the notice's key line says MENU BACK, EXIT LEAVE). With colors not applied it asks first, once |
| | Any other key | Back to the list |

#### FM RADIO (built in)

Hold 0 or F then 0 on the main screen, or MENU, APPS.

| Key | What it does |
| --- | --- |
| UP, DOWN | Tune 100 kHz |
| 0 to 9 | A frequency: 885 is 88.5, 1015 is 101.5. MENU tunes to fewer digits, EXIT drops them |
| `=` | Seek on or off |
| A/B | The next view: BARS, DIAL, RDS |
| MENU | The radio's menu, and the station plays on |
| EXIT | From DIAL or RDS back to BARS. From BARS: leave |

The volume is the knob.

The song scrolls large under the frequency, to its end and round. It does not start over while the station sends the same
text again. A station that has no radio text and passes the song by in its name has it put together from the pieces.

## Cautions

- **Check your radio kind.** A file made for one kind must never go on another: NRF and NRFB differ, and an NRFB radio
  that shipped with V0.05 does not start after the V0.04 file. The README's "Which radio" has the details.
- **Keep the stock files.** The stock `.ufw` for your radio and its to-stock patch are how you go back (**Stock** in the
  flasher). Read [TESTING.md](TESTING.md) first and be ready for its rescue route.
- **The official web flasher builds the official code**, not this branch. To get this build, build it yourself as above
  and flash the file.
- **Apps from the official Apps page are built against the official firmware.** The personal apps (ZONES+, the SDR app
  and the others marked with a +) are in
  [cvhviz/UV-5R-Mini-Apps, branch my-apps](https://github.com/cvhviz/UV-5R-Mini-Apps/tree/my-apps). Their keys are in
  [Keys and apps](#keys-and-apps).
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
