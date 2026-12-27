# To test on a radio

What is written but nobody has tried on a radio yet, as of 2026-11-30. Tick a box when it works; write what happened next to it when it doesn't. How to flash, and the risks: [docs/TESTING.md](docs/TESTING.md).

Transmit tests: into a dummy load or on a band you may use, lowest power.

## 1. First: the new start-up (do this before anything else)

For a radio that has not run an image in parts (core, system, apps) before. It runs on one radio. **If the core doesn't start, the cable update may not work either and the only way back is the case-open rescue.** Have the rescue wires and a full backup ready. This build needs one full flash; after that updates go in parts.

- \[-\] The radio starts and shows the main screen
- \[-\] It starts as fast as before
- \[-\] Switch off. Hold PTT-A + `=`, switch on: `UPDATE...` shows
- [ ] A full cable update from there works (**prove this before testing any patch**)
  - \[x\] NRFB V0.05, one radio (2026-12-10): works on the second try; the first stopped in the loader fetch (step 4, before any flash write) and the radio started as before after a power cycle ([UPDATE-MODE](docs/UPDATE-MODE.md))
- [ ] Receive, transmit, menu, settings and channels are as before
- [ ] Every app opens: APPS, BLUETOOTH, ABOUT → SYSTEM INFO
- [ ] After a day of use: no restarts, nothing odd on the screen

## 3. Updates in parts (charge the battery first)

On the page: Apps → connect. Or `python tools/radio_update.py`.

By cable:

- [ ] Connecting shows the right apps and build
- [ ] With an older build in the radio, the radio shows UPDATE AVAILABLE
- [ ] EXIT on it: nothing changes
- [ ] Pressing MENU on the **page's** keypad does not start it
- [ ] The radio's screen stays on from the question to the restart, with BACKLIGHT at 5S and SLEEP on, also if the radio was asleep; a phone's screen too
- [ ] Updates over the cable no longer end with FAILED and `crc` (Sean saw it on every app): one small app, APRS, then the system
- [ ] Delete one app from the page (Sean: it failed on the build before this): the radio says DELETE THIS APP? and MENU DELETE, and it is gone after the restart
- [ ] Delete several from the page: DELETE THESE APPS? with their names
- [ ] Menu: hold EXIT on an app: DELETE?; EXIT keeps it; MENU deletes it, the radio carries on, the app sharing its flash sector still opens
- [ ] Menu: hold EXIT on FM RADIO: it asks before deleting it (an app since 1.0.22); a short EXIT on an app still goes back
- [ ] Menu: the version under OPEN
- [ ] After deleting on the radio: install the app again from the page
- \[x\] First flash the build with layout 3: cause of the deletes coming back found (writes went 4 KB too low). The apps damaged before are back after it
- [ ] On an older build the Apps page says to flash once and offers nothing
- \[-\] Menu delete and page delete: the app is still gone after switching off and on (Sean: it came back). If it fails, note the words it shows (`FLASH LEFT ...`, `FLASH ERASE ...`)
- \[x\] Install an app that was deleted: it is in the menu after the restart (Sean: it did not show up)
- [ ] FM RADIO stays open once it plays, with no signal and with the squelch at 1 (Sean: it fell back to the main screen)
- [ ] 1.7: a radio close by stops sending: the hiss after it is short, from the loudspeaker and in Listen. A weak or fading station is not chopped
- [ ] 1.7: Listen on for a minute, squelch 1 to 3 and then 0: the sound log of the Mac app has "# tail" lines (C, O, Q); the sound does not stutter
- [ ] 1.8: squelch 1, 2 and 3 on empty UHF channels for some minutes: shut. Just tuned, the first second too
- [ ] 1.8: a weak station that breaks up at squelch 4: whole at 1, and more so at 1 than at 3; the hiss after it is short at each
- [ ] 1.8: VHF (145, 162 MHz) at squelch 1: shut on an empty channel, and a weak station there is heard sooner than at 4
- [ ] 1.8: a scan and dual watch at squelch 1 stop on stations only
- [ ] WATERFALL runs past 42 rows without starting again (Sean: reset after 3 lines)
- [ ] SPECTRUM, WEATHER and MARINE stay open 5 minutes with no call
- [ ] A real call in BREAKOUT, HAM REF or another app: the top bar turns green with A or B, the name or frequency and the strength; you hear it; the app goes on; its own bar is back 5 s after
- [ ] The same in FM RADIO, SPECTRUM and WATERFALL: the picture waits, you hear the call, and 5 s after it the app goes on (WATERFALL with its rows)
- [ ] The same for a call on the other side with dual watch: the bar says that side, and keys in a game don't cut the call
- [ ] PTT during such a call answers on the right side (PTT-A on A, PTT-B on B), the bar is red, the app stays open
- [ ] EXIT and MENU during such a call in SPECTRUM: EXIT closes the app, MENU goes to the main screen
- [ ] Main screen: after a call each side shows how long ago it was (seconds up to 60, then minutes); change channel and back: still there; nothing on a channel not heard; `0` in HEARD clears it
- [ ] TIMER: start it, leave the app: its time takes turns with the battery (3 s battery, 5 s timer) on the main screen, in the menu and in other apps
- [ ] TIMER: the countdown beeps at zero with the app closed, also with the screen asleep; `#` (again) starts it over
- [ ] EXIT is back everywhere: typing, then a page (FM RDS, APRS details and settings, BLE SCAN details), then the app, then the menu page it was opened from
- [ ] EXIT while MORSE or CW BEACON sends: stops; EXIT again leaves. SPECTRUM listening: EXIT sweeps again
- [ ] SYSTEM INFO and BT INFO: only EXIT leaves
- [ ] WEATHER and MARINE: no gap in the sound (Sean: a hiccup every second)
- [ ] After a full flash of the newest commit the page offers no update; a commit without firmware changes offers none either (Sean: it did)
- [ ] The question says what is new; UP and DOWN scroll it
- [ ] Update everything (system and apps): one MENU press, one restart, and it does not ask again after
- [ ] Connect again after an update: no second question for the same thing
- [ ] Install all the others: one restart
- [ ] A write that fails: the radio and the page say why (note the words here)
- [ ] Remove SNAKE: gone from the menu after the restart, all else there
- [ ] Install SNAKE again: it plays
- [ ] Several installs and deletes in one go: one MENU press, one restart
- [ ] The page connects again by itself after the restart (cable)
- [ ] Remove one small app: the one sharing its flash sector still opens (WEATHER and HEARD share one)
- [ ] Update one small app: the same
- [ ] Switch off right while an app is being written: the others still work (its sector neighbour may be gone)
- [ ] Update all apps
- [ ] Update one app
- [ ] Update the system: progress on the screen, then the new build in ABOUT
- [ ] Settings, channels and calibration are the same after it
- [ ] PTT-A + `=` still shows `UPDATE...` after it
- [ ] Pull the cable while an app is coming in: LINK LOST, the radio carries on
- [ ] Pull the cable while the system is coming in: the same
- [ ] Switch off in the middle of INSTALLING UPDATE, then on: it goes on and finishes
- [ ] The same three times, at different points
- [ ] With the battery under 20 %: refused
- [ ] PTT during an update: NO TX: UPDATING
- [ ] A long time without an answer: the question goes away

By Bluetooth (BT SERIAL, press 9). The last try (1.0.0) lost the link after a few seconds; the fix is untried, so check that first:

- [ ] BT SERIAL stays connected for five minutes
- [ ] Connecting shows the apps
- [ ] The question shows on the radio and the link stays
- [ ] Update one app
- [ ] Update the system as a patch
- [ ] Update the whole system (1 to 2 minutes expected)
- [ ] Walk out of range in the middle: the radio carries on

Faster Bluetooth (1.0.9), BLUETOOTH ON, timed before and after:

- [ ] An app and a whole system over Bluetooth from the PC: quicker, no more lines sent again than before
- [ ] The link holds through it, and 5 minutes idle after it
- [ ] When the link stops in the middle, the page connects again by itself and the update goes on
- [ ] With 48 receive buffers (after 1.0.9): long sending as fast as the PC can no longer loses the link
- [ ] The remote's picture and keys are quicker
- [ ] The same from a phone
- [ ] BITCHAT beside it still works

Apps in the external flash (1.0.8). Keep the last cable-installable file at hand.

- [ ] After the system update everything that was in the radio still opens, before anything is moved
- [ ] The Apps page shows two memories; CALC and BITCHAT in the main flash say *Can move*; **Update everything** moves them, HAM REF too; all open after the restart
- [ ] The external flash's data is as before: calibration (power, squelch), channels, settings, power-on picture
- [ ] After the RAM fix for FM transmit (the power-on picture and calibration are read through the shared scratch RAM): the picture shows whole at power-on, HIGH/LOW power and the squelch act as before
- [ ] A build with FM transmit ticked on the web page builds and starts
- [ ] In that build: FM RADIO still receives, with the RDS station name, after transmitting (one RDS ring and 2 KB of the FM heap moved)
- [ ] CALC, BREAKOUT, GLASS opened one after the other: each opens within a second (how long?), the right one, and works
- [ ] The same app again opens at once; after switching off and on too
- [ ] Thirty times back and forth between two of them: never a wrong screen, a hang or a restart
- [ ] Bluetooth on and the remote linked while one is opened: the link stays, or comes back
- [ ] FM radio playing, then an app opened from a key: the sound stops and it opens
- [ ] BITCHAT in the background, BREAKOUT opened and left: BITCHAT is back by itself
- [ ] A message for TEXT or AES TEXT by its calling tone opens it, AES TEXT from the external flash
- [ ] EXIT held on such an app in the menu, MENU: deleted; installed again from the page
- [ ] BUTTON MAP: a key on an app of the external flash opens it
- [ ] Power switched off while an app is being sent, and while one is opened: the radio starts, the app is the old or the new one, or says so
- [ ] The page: an app changed in UV-5R-Mini-Apps is offered within ten minutes
- [ ] An app over 16 KB (RX-P25 1.1, 38 KB) installs from the page and opens (from the big slot); then CALC, then it again: each the right one
- [ ] A system update with a big app installed: afterwards it opens again (it is copied back into the slot)

## 4. Everyday use

- [ ] Dual watch: 2 s on a side after a signal, half a second after a transmission
- [ ] The DW tag goes away while dual watch is paused and comes back
- [ ] Dual watch while one side scans: the other side is looked at once a second, a signal there is heard and held 0.5 s after it ends, then the scan goes on from where it was; a stop on a signal on the scanning side keeps it there
- \[x\] Dual watch while an app is open
- [ ] Fast scan: faster, stops on a signal, doesn't skip weak ones
- [ ] Issue 23: fast scan in VFO on VHF at the default squelch runs quickly again and still stops on weak signals, NRF and NRFB
- [ ] Scan with a signal on one channel and on one VFO frequency (squelch 3): it stops there and stays, with and without a receive tone (before 2026-12-02 it ran past)
- [ ] Another station stops sending: no rush of noise at the end (strong and weak signal, simplex and through a repeater); weak or moving signals are not chopped up
- [ ] Frequency trim (`0xF216`, needs an SDR or a counter): on a radio with `F216 = 9`, the carrier on a known channel moves about +70 Hz at 145 MHz and +210 Hz at 435 MHz compared with the build before; TEXT and AES TEXT still receive on that channel
- [ ] Squelch at 185 MHz (180-199 MHz) opens at the `0xF0C9` threshold less `0xF0F0`, whatever the level, on a radio whose `0xF0F9` differs from `0xF0F0`; below 130 MHz it is the same as before
- [ ] A receive-only channel: a red TX tag in place of H/L (one side: the TX row's name in red, no frequency), the name or frequency at its usual place; PTT still says RX ONLY CHANNEL
- [ ] Squelch tag at the right of each side's tags (SQ3), none in the top bar; with two different tones it is only the digit; the DW tag sits by the F
- [ ] Scan: skip a channel while scanning
- [ ] Scan from / scan to in the menu
- [ ] Reverse (listen on the repeater's input)
- [ ] Channel to VFO
- [ ] SHOW A / SHOW B in the menu
- [ ] A call while an app is open leaves the app open, with its state (see the green bar boxes in section 3)
- [ ] Each VFO keeps its own squelch
- [ ] Battery save and sleep; wakes for a call
- [ ] Bandit 1.10, BLUETOOTH on: the Mac connects as fast as before, Live and Listen go on for ten minutes, the link stays overnight
- [ ] Bandit 1.10, dark for more than a minute: a key, PTT and a call each find the radio at once; the picture is whole; the first key beep is there
- [ ] Bandit 1.10: battery in the evening and in the morning, the same settings as with 1.9
- [ ] Bandit 1.11, BLUETOOTH off, squelch 1, SCOPE VIEW: a weak station opens the squelch as soon as on a factory radio beside it (1.10 did not
  open: the spectrum took the receiver away while the squelch was counting)
- [ ] Bandit 1.11: the same with DUAL WATCH on, on either side, and with PRIORITY CH
- [ ] Bandit 1.11, BLUETOOTH off: the channel closes about as soon after a station as on the factory radio, and speech is not cut
- [ ] Bandit 1.11, on a channel, by cable and by BLUETOOTH: the squelch turned quickly from 0 to 9 and back in Bandit Control: the link stays, the
  sound goes on, and the channel has the last one after a power cycle (it is written once, a second after the last step)
- [ ] Bandit 1.12, DUAL WATCH on, a button on POWER, W/N, SQUELCH or VFO/MR, pressed at any moment: only the active side changes, and PTT-A
  sends where the screen says (`node tests/otherside_emu.mjs`: until 1.11 it could go to the other side, and into the channel's memory)
- [ ] Bandit 1.12, DUAL WATCH on, ten banks or more, a bank picked by its number: the channel shown is the one heard and sent on
- [ ] Bandit 1.12, PRIORITY CH heard and answered with PTT-A, a key pressed while sending: the screen goes on naming the priority channel
- [ ] Bandit 1.12, PRIORITY CH with BAT SAVE on, a minute after the last key: it is still found within a second or two
- [ ] Bandit 1.12, a broadcast station playing on A in SPLIT VIEW, PTT-B on a channel that may send: it sends at the first press
- [ ] Bandit 1.12, FM RADIO with CALL BREAK-IN ALL APPS: a call still breaks in, and noise does not
- [ ] Bandit 1.12: the main screen is as quick as before in all three views, a long name scrolls evenly, the meter moves smoothly
- [ ] Bandit 1.12, the screen dark, then a key: what it shows is of now, not of when it went dark
- [ ] Bandit 1.12: a weak station's bar and number are red to yellow, a strong one's green, in every view, FM RADIO, WEATHER, FREQ COPY and SDR
- [ ] Bandit 1.12, DISPLAY/SOUND, LIGHT ON RX: a switch, and as it was set before the update
- [ ] Bandit 1.13: SYSTEM has no HOME APP and no TASK MANAGER, every other setting and button is as it was before the update, and closing an app goes back to the main screen
- [ ] Bandit 1.13, by cable and by BLUETOOTH: Live, Listen, the spectrum and channels in Bandit Control go on as with 1.12 (the screen's picture is no longer in the firmware)
- [ ] Bandit 1.14, Listen by cable: voices are clearer than with 1.13, nothing stutters on a busy screen, and the radio answers its keys as before
- [ ] Bandit 1.14, Listen by BLUETOOTH for some minutes: no buzz, no gaps that 1.13 did not have, the link stays (the sampling's interrupt is 9 % longer)
- [ ] Bandit 1.14: the recordings of a voice made by cable have sound between 3 and 3.5 kHz (whether the radio chip passes any is not known)
- [ ] Bandit 1.15, by cable, Listen on: WEATHER is heard on the computer as on the radio, and a channel on the main screen after it
- [ ] Bandit 1.15, by cable: SDR, listening on a signal, is heard, and nothing while it sweeps
- [ ] Bandit 1.15, by cable: FM RADIO is heard for some minutes without gaps, the radio's own speaker plays as before, its keys and RDS answer,
  and it changes stations; the same for a station on the main screen
- [ ] Bandit 1.15: from SDR on a channel to WFM and back, and out of FM RADIO with a channel heard: the sound comes each time (Listen lets
  go of the converter before the FM receiver starts)
- [ ] Bandit 1.18, an NRF radio of hardware V1.0: ABOUT says HW V1.0, and with SWAP PTT OFF the large PTT sends on side A and the small one on side B,
      also after an update from Open UV-5R Mini; the update mode is still the small PTT + =
- [ ] Bandit 1.18, a radio of hardware V1.7: PTT-A and PTT-B as before; SYSTEM, SWAP PTT ON turns them round, also after switching off and on
- [ ] Bandit 1.17: switched on, the radio shows BAND in blue and IT in white with Open UV-5R Mini under it for a moment, then the main screen; the beeps are as before
- [ ] Bandit 1.16: a picture sent from Bandit Control is shown at the next power-on instead, also after settings were changed; Use the
  Bandit Logo brings the logo back
- [ ] Bandit 1.16, by cable, FM RADIO on a station with RDS: Bandit Control shows its code, music or speech, traffic and other frequencies, and
  the station plays on without gaps
- [ ] Bandit 1.16, WEATHER in Bandit Control: Look Again and Strongest take about a second, and the seven levels are likely
- [ ] Bandit 1.13: airband sounds as with 1.12, near and far stations (AM FIX's code is gone; it was off)
- [ ] Bandit 1.13: an app installed from Bandit Control opens from APPS, and HOLD EXIT there deletes it
- [ ] Automatic battery full voltage: with no saved reference, it starts near 7.7 V. Leave the radio awake at a steady load through a full charge; a higher voltage sustained for 60 s raises the reference, which survives off/on. Check that unplugging, transmit recovery, sleep and load changes do not learn a brief peak. Nothing is learned while
      it counts as charging: after a full charge, unplug and leave it awake for a few minutes. See [BATTERY-AUTO-FULL](docs/BATTERY-AUTO-FULL.md).
- [ ] The battery icon agrees with the percentage: four bars at 100 %, and it loses them as the percentage drops
- [ ] BATT RESET (switch on with = held): shows the voltage that reads 100 %; MENU, MENU: RESET, FULL 7.6V or 7.7V, also after off and on
- [ ] Sleep overnight on a full battery: what BATTERY says in the evening and the morning (before 2026-11-29 the battery was empty by morning)
- [ ] Asleep, no restart: ABOUT does not say RESTARTED after a night (the CPU now stops between ticks, new)
- [ ] Asleep: a key and both PTTs still wake it, the power switch still turns it off, and the cable remote still reaches it
- [ ] Woken by a call, it goes back to sleep about 15 s after the call
- [ ] Asleep with SPECTRUM or WATERFALL open: it sleeps, and a key brings the app back
- [ ] Asleep with FM RADIO or WEATHER open: it plays on
- [ ] First call after a sleep on VHF and on UHF: as strong as before (the receive switches are turned off asleep)
- [ ] Dual watch in SNAKE or BREAKOUT while pressing keys all the time
- [ ] Typing with the keys; `#` switches letters and numbers; caps
- [ ] Power-off with the switch
- [ ] MENU → SYSTEM: BATTERY, BAT SAVE, SLEEP, LOCK PTT, = PRESS, = DOUBLE, = HOLD keep what they were set to before this build, change, and stay after off and on (their code was rewritten for the Tools tab)
- [ ] MENU → SYSTEM → BUTTON MAP: opens, EXIT goes back to its row; = PRESS, = DOUBLE, = HOLD are as they were set before this build
- [ ] BUTTON MAP: an app on LAMP PRESS, A/B HOLD, V/M HOLD, MENU HOLD and the = keys opens; still set after off and on
- [x] Hold `*` 1 s: keys lock, and again unlocks (main screen, menu, in an app). Hold `#` on the main screen: scan. Tap `*`: W/N. Tap `#`: F (Sean, NRF, 2026-12-10: works)
- [ ] BUTTON MAP: A/B, V/M and MENU tapped work as before, also with a hold set; the flashlight key held is still the help page
- [ ] BUTTON MAP: MONITOR on a hold is open while the key is down; with an action on LAMP PRESS the light still works in apps and menus
- [ ] 840–1300 MHz: type `1296*5` MENU, 915000, 840000; UP over 660 goes to 840; something strong is heard (a 900 MHz signal near by); PTT there is refused
- [ ] The same in SPECTRUM and WATERFALL; 18–660 MHz is as before
- [ ] MENU: BANDWIDTH, MODULATION, SCAN MODE, TONE SAVE, RX TONE and TX TONE step through all values, both ways
- [-] Airband AM (issue #60): an ATIS or AWOS is clear, without popping, with AM FIX on and off (NRF, Sean, 2026-12-17: the AM fix tried, the result was not described; AM FIX on against off not reported)
- [ ] Personal build: a channel scan and a frequency scan stopped with EXIT, = (SCAN) or another key stay on the channel or frequency the scan was on, not where it began
- [ ] SDR app (personal, UV-5R-Mini-Apps sdr/): a known station stands up on PAN at its frequency and in the waterfall; MENU hears it in NFM, FM, AM (airband) and USB; LIST has it; LEVEL reads it and the history moves; V/M saves a receive-only channel; EXIT puts the VFO back as it was
- [ ] Personal build, while scanning: one short tap of any key (=, a digit, #, A/B, V/M, MENU, EXIT) stops the scan at once, every time; with = PRESS on SCAN, = stops it on the press, with no wait (= DOUBLE and = HOLD do nothing while scanning); 0 still skips and UP/DOWN still turn it round
- [ ] Personal build: quick taps in the menu and on the main screen are all counted, none twice (a key counts at once after a long tick)
- [ ] Personal build, BLUETOOTH ON (and in FM RADIO): every key works on the first press, MENU and EXIT too; KEY TEST's ROWS readout is the same as with BLUETOOTH OFF (the keypad's 20 us settle is now in real time, it was about 7 us at the fast clock)
- [ ] Personal build: quick taps right after a slow moment (a redraw, a scan's sweep) count once, none twice and none lost (the debounce now times the gap between two readings of the keys)
- [ ] Personal build: MENU, BLUETOOTH, UP to ON, then MENU and EXIT at once: every press is taken; PAIR YOUR PHONE NOW and the link come about half a second after the last key is let go; the same to OFF; UP held on the row ends on one value and the link follows it once; BLUETOOTH set from the web page's settings still acts at once (`tests/btkey_emu.mjs`)
- [ ] Personal build: MENU, BLUETOOTH, UP to ON, then PTT at once and held for some seconds: the transmission is whole (no gap, PTT's release and the roger as always); PAIR YOUR PHONE NOW and the link come about half a second after PTT is let go (`tests/btkey_emu.mjs`)
- [ ] Personal build: `!font` alone (and `!font nonsense`) typed on the remote link, by cable and over Bluetooth, answers one `@err` line with the list of font commands and the radio carries on (it wrote past a buffer before; `tests/monitor_host.py`)
- [ ] Personal build: `!boot r 0 999` on the remote link answers 8 lines and `@ok`, and the radio stays live; the web page's Tools tab still reads the power-on picture whole
- [ ] Personal build: after the battery is pulled right as a setting is saved, the next changes still save (no SAVE FAIL on every key press) and are there after a restart (`tests/settings_host.py`)
- [ ] Personal build: a radio whose VFO log is blank or bad (VFOs back at 145.520 after every restart) keeps the VFO frequency, tones, power, step and squelch over a restart from the first change on; CHIRP then reads the VFOs as set (`tests/vfosave_emu.mjs`)
- [ ] Personal build: MENU, POWER, OFF on a VFO (not a channel): after a restart POWER still reads OFF and PTT does not transmit; HIGH or LOW chosen again transmits again; the side's squelch is as it was; the web CPS saving the VFOs keeps it (`tests/vfosave_emu.mjs`)
- [ ] Personal build (NRFB), power-on on a frequency that does not lock: RX NO LOCK: RETUNE shows on the bottom line (it said nothing before, and the lock watch was off until the next power-on); tuned away and back it hears again. On a radio that hears well everywhere: no RX NO LOCK note in the first minute, on three different frequencies (if there are two notes and then none, the lock bit says nothing in receive: report it)
- [ ] Personal build (NRFB), on a frequency that shows RX NO LOCK: RETUNE from power-on: key presses with BEEP on, a squelch or menu change, and a wake from BAT SAVE leave the note there (two key beeps used to switch the lock watch off, and the note went away with the channel still deaf); tuned away and back it hears again (`tests/radio_host.py`)
- [ ] Personal build: no AM FIX row in SYSTEM (nor on the web page's settings); airband sounds as it did with AM FIX off; near stations are not distorted
- [ ] Personal build: dual watch, the priority channel, a scan and BUSY LOCK still stop on and hold a signal as before, and leave it as fast when it ends; the signal bar and the spectrum of SCOPE VIEW come and go with the signal as before (the chip's squelch bit is now read once every 10 ms, not on every question; `tests/radio_host.py`, `tests/watch_emu.mjs`)
- [ ] Personal build: the signal bar looks as before on two sides, one side, SCOPE VIEW and the large SINGLE VFO: it rises and falls with the signal, the white peak segment holds and falls, the microphone's level shows while transmitting, and no segment is left lit or dark behind it, also after A/B, a menu and back, and a theme change (only the segments that change are painted now; `tests/ui_preview.py`)
- [ ] Personal build: typing a frequency or a channel number on SINGLE VFO, SCOPE VIEW and two sides: each digit shows at once, EXIT or the end of the entry brings the name or frequency back whole, nothing of the digits is left (the big line is painted when the digits change, not on every tick)
- [ ] Personal build, WATCH MODE SCOPE VIEW with MIC METER OFF: the panel is a flat line while transmitting (the chip is not read at all then); with MIC METER ON the wave moves with the voice as before. Say whether the quiet pulse in the transmitted audio is there with OFF in SCOPE VIEW
- [ ] Personal build: a channel in a zone shows the zone's name in its header as before; after RADIO, ZONE to another zone, or the zone renamed (ZONES+, the web page), the header shows the new name within a second
- [ ] Personal build: scanning memory channels in SCOPE VIEW, the panel's columns fill in the scan's order and the marked column moves as before (`tests/scan_view_host.py`, `tests/scan_emu.mjs`)
- [ ] MODULATION, USB: an SSB station on 2 m or 70 cm (or another radio's carrier, which gives a tone that changes as you tune) with squelch 0; is speech understood
- [ ] USB: UP and DOWN tune by 0.1 to 4 kHz (a 25th of STEP); PTT says NO TX IN AM/USB
- [ ] After USB or AM, FM on the same side and the other side sounds as before, with dual watch too; the spectrum as before
- [ ] USB is still chosen after switching off and on

## 5. Apps

- [ ] WEATHER: finds the strongest channel; keys 1–7, up and down
- [ ] WEATHER 1.1: opens on the strongest channel every time (each read three times)
- [ ] A fading station is no longer cut into pieces: a dip under what was being heard is not cut (2026-12-05)
- [ ] The noise burst after a call is still gone: 100 ms of the level staying 8 dB under what was being heard mutes it, before the chip closes
- [ ] A strong signal is still heard on a radio whose RSSI reads under the squelch's open level: the two are never compared (2026-12-05, it went silent)
- [ ] Squelch 1 opens on a weak station the monitor hears (162.400 read -118 dBm), stays open while it is there and closes when it goes; 2 to 9 open on progressively stronger signals (2026-12-05: no level but 0 opened on it)
- [ ] TIMER: start it, EXIT, open TIMER again: it shows the time still running and keeps counting (the app takes the clocks back)
- [ ] DTMF: hold PTT and press a digit, * or #: the tone goes out while the key is down (1.0.20 sent none)
- [ ] Signal colors: the one-side bar and the both-sides bar are green below S9, yellow from S9, red from S9+20, with hard cuts; sending is all red
- [ ] Receiving a steady station: the signal value (the dBm and S reading on the bottom line and in the header) holds still, changing only when the level really moves (averaged over 0.6 s, then a 1 dB dead band), while the bars follow the signal at once; a new or ended signal shows at once; the idle noise floor is as steady
- [ ] One side: the signal bar is the whole row (personal build: after its label); receiving, the bottom line has the time at the left and the signal at the right in its strength color, "RX 0:42  S9+10 -79DBM" (both sides: "A 0:42 ..."), from the start; idle, the other side's line has the noise floor at its right where it fits; MONITOR held reads "MONITOR  S2 -121DBM"; on a channel with a receive tone that matches, the time and signal show instead of TONE OK; a tone that does not match still shows NO TONE MATCH
- [ ] MONITOR held on an empty channel: the bar and the S reading show the noise level (one side and both); a weak signal under the squelch shows its level; let go, the meter is empty again
- [ ] Both sides: a side receiving shows a thin bar across its panel under the name, and its S reading at the right of its header in the same color; sending shows a red bar and "TX"; an idle side shows no bar
- [ ] DTMF heard: a code of 3 or more digits (a second radio's PTT-ID) shows at the right of the bottom line in yellow, with the RX time still at the left; a single digit (one key tapped on the second radio) is not shown
- [ ] An app that transmits (SPECTRUM or a game keys through its own leave, TONECALL): left with EXIT while it is keyed, the
  transmission ends with it, the red LED goes out and receive comes back
- [ ] TX TIMEOUT 0 (unlimited): a PTT held for two minutes is not cut, and the next PTT works
- [ ] TX TIMEOUT 3: a held PTT ends at 45 s; TX TIMEOUT 8: at 120 s, as before (the 60 s ceiling is the app's)
- [ ] An app's transmission (TONECALL, MORSE 1) ends by itself with TX TIME OUT and a beep: at 15 s X TX TIMEOUT when
  that is 1 to 3 (45 s at 3), else at 60 s (so the same at TX TIMEOUT 0 and 8); a PTT pressed under a `ptt_stays` app
  (SIGNAL METER) is still the radio's and keeps TX TIMEOUT
- [ ] FM RADIO's transmitter (`ENABLE_APP_FMTX`, dummy load): a broadcast is not cut after a minute
- [ ] VFO to channel mode goes back to the channel you were on, not channel 1
- [ ] ABOUT and SYSTEM INFO show the release number when installed from a release, the commit otherwise
- [ ] FM RADIO (an app since 1.0.22): opens with 0 on the main screen and from APPS; plays, seeks, RDS, volume, a call over it, plays on asleep, as before
- [ ] FM RADIO: read the name and text on two RDS stations in succession. Check that audio and keys stay responsive while RDS is decoding.
- [ ] KEYS 1.2 (an example, on the page): the KEPT count goes up by one each time it opens — wait at least 5 s after
  the previous save, or the save is refused and the screen's count leads the stored one — and is still there after
  EXIT and a restart (its own two sectors of the external flash); taking it off the shelf removes the count with it
- [ ] KEYS (an example, on the page): PTT and MENU are the app's — A and B count on PTT and the radio does not
  transmit, MENU counts and the app stays, EXIT leaves; with PTT held at EXIT, the radio is still receiving and the next
  PTT is the radio's
- [ ] HEARD: lists calls; MENU goes to one; 0 clears
- [ ] FREQ COPY: frequency and tone of a nearby radio; the tone scan can be left with EXIT; MENU saves
- [ ] MORSE: reads code off the air; typing; 1 transmits; 2 plays; 3 practice
- [ ] CW decode on the main screen: no false letters on noise
- [ ] CW BEACON: one ID, then every 10 minutes
- [ ] APRS: the call sign, position and beacon set before this build are still there
- [ ] APRS: hears packets; sends a beacon that another station hears
- [ ] APRS: OK counts up on real packets in mode M1 (the new receive values)
- [ ] APRS: 2 opens messages; write one, SEND, the screen says IT WAS RECEIVED when the other station answers
- [ ] APRS: a message to you opens by itself; MENU answers it; a numbered one is acknowledged on the air
- [ ] APRS: EXIT steps back: typing, message, messages, list
- [ ] Menu: RX TONE, TX TONE, OFFSET and the rest show their values (Sean: all said 74)
- [ ] SUB-GHZ: decodes a remote
- [ ] SPECTRUM, SIGNAL METER, CHANNELS after the move to modules
- [ ] SPECTRUM (and WATERFALL) show bars and mark a strong signal, with Bluetooth connected and after FM RADIO too (the 3.2 ms settle now in real time)
- [ ] FM RADIO, its presets, and RDS on a strong station
- \[x\] BREAKOUT
- [ ] SNAKE after the move to modules; a new game waits for the first steering key
- [ ] WATERFALL: colours match what is on the air; the marker and MENU tune there; it keeps up
- [ ] FREQ LIST: MENU tunes the VFO
- [ ] MARINE: a channel is heard; `=` ship / coast; UP and DOWN skip to the next valid one
- [ ] ANTENNA: typing a frequency, `*` the factor
- [ ] TIMER: both keep counting while closed; the beep at zero is heard; `#` starts again by itself; PTT leaves it open
- [ ] HAM REF: all four sections scroll to the end
- [ ] SERIAL (an example, on the page): the PC's terminal sees the line MENU sends, and what is typed there counts
  in the app; with the app open, a CHIRP read over the cable still starts (its hello ends the app's session) and the
  radio does not transmit while the cable is in use
- [ ] KEYS (`web/examples`): PTT-A and PTT-B count in the app and do not key the radio; EXIT with PTT held leaves
  nothing transmitting, and PTT does nothing until it is pressed again; after the app leaves, a fresh PTT keys the radio
- [ ] PINS (PC6): an app that claims PC6 as an output drives a meter on pin 34, reads it back, and leaves it an input
  with no pulls after EXIT, after an eviction and after the power switch
- [ ] WIRE (PC6): an app's 24 kHz stream on the soldered wire shows the receiver's audio; it stops on EXIT and does
  not clash with FM or WIRE
- [ ] RF (APP_RF): an app declaring `APP_RF` keys only inside the amateur bands, at the channel's calibrated power,
  and `key off`, RELEASE, EXIT, an eviction, the power switch and a CHIRP session all end in receive; a second request
  while it holds the radio is refused, and so is a request while it holds PC6, the wire or the fast clock; a
  transmission ended by the ceiling, TOT or low battery, and an app that stopped using the session, all leave receive and the
  frequency back (a tick that never returns needs the watchdog, DECISIONS 3)
- [ ] RF sidetone: the beep is heard and CANCEL stops it at once, with no click or held audio; the receive overlay
  refuses every mode but off, and off leaves the squelch as it was
- [ ] CW on MORSE 1.5 with RF revision 2. PTT-A is a dit and PTT-B a dah. Keys 7 and 8 select iambic A/B and swap the
  paddles. Use 4 and 6 for WPM and UP/DOWN to tune. Check the keyed carrier at the displayed TX frequency, local
  sidetone, and the 700 Hz receive beat at the RX frequency before and between marks when starting from an FM VFO.
  Exit and check that ordinary FM audio returns.
- [ ] In standalone WATERFALL, move the marker and press MENU: the main VFO opens at that frequency, also with MORSE
  installed.
- [ ] MORSE with dual watch on: no switching to the other side while sending or hearing; it resumes after 5 s of quiet.
  Paddles plugged in at power-on work.
- \[x\] NRFB, 2026-12-07: the operator confirmed the paddle response fix on CW3 with MORSE 1.5.
- [x] NRFB held-dah bench test at a 144.048 MHz dial setting and 15 WPM on system 02AFBC0C with MORSE 1.10.
  The SDR captured 264 consecutive marks with 320 ms median spacing and no long gaps. The radio keyed 293
  elements over the full hold, handled ten ramp delays past the old cutoff and logged zero PLL or timing faults.
- [x] NRFB prototype bench test, 2026-12-17. With a dummy load, system AA609CDB and local MORSE 1.12,
  the RTL-SDR recorded 59 consecutive dahs at a dial setting of 144.080 MHz and 44 at 145.650 MHz.
  Both runs at 15 WPM had 320 ms median start spacing and zero logged PLL or timing faults.
- [x] NRFB prototype 8B08067B with local MORSE 1.17, 2026-12-18. At 144.050 MHz, 15 WPM into a
  dummy load, the radio confirmed one fifth attempt. The RTL-SDR counted 235 marks for 235 key-downs
  in the same interval. The radio logged no PLL or timing faults.
- [ ] Repeat on the current firmware with the store app. Check 144.050, 144.080 and 145.650 MHz
  into a dummy load. Compare the transmitted marks and gaps at 15 and 40 WPM with the paddle input.
- [ ] Repeat held dits and dahs with the port on NRF and NRFB. Check QSK receive recovery with a weak CW signal.
- [ ] Compare short taps on both paddles in LOCAL and QSK. Hold a paddle through EXIT and check that
  voice PTT waits for the next press.
- [ ] CW without a permit to transmit: a channel outside the amateur bands, a receive-only channel, an erased
  calibration endpoint (`NO CW: CALIB FF`) or low battery each refuses before a mark and the screen says which.
- [ ] While MORSE owns both paddles, send data over the wired cable and check that CW continues. Leave MORSE and
  retry a fresh wired monitor or CHIRP request. A Bluetooth update request should still close MORSE and ask for
  approval with TX off.
- [ ] CW capacity: hold PTT-A at 5 WPM for a minute (60 s ceiling), stop with the TOT, and EXIT mid-mark: each ends
  in receive with the PA off, and EXIT gives the paddles back without a voice PTT
- [ ] RF timings: `prepare` then `key` on a bench radio shows the CW build's 4 ms ramp down, 1 ms dead time and 5 ms
  settle (the requested 10 ms gap; the host test uses a stub clock), and the PA is off; the display and link are not
  deferred because the real-time session is refused (DECISIONS 9.2), so this box only confirms the PA and receive timing
- [ ] PERF: measure the timer's rate at level 1 on a radio (SYSTEM_Ms against a stopwatch; the arithmetic is
  2.5 MHz, bcast.c measures its own), set `PERF_FAST_MEASURED`, then level 1 makes the app's timing faster and level 0
  puts it back; with the level on, it is refused while BT SERIAL is connected, while CHIRP programs, while an update
  runs and while the wire samples; leaving the app, a call, programming taking the radio all restore the clock
  as voice again; the power switch still turns the radio off with the app open
- [ ] DODGE: keys are fast enough to play; MENU plays again
- [ ] REFLEX: green comes at random; the time looks right

- \[x\] POWER TEST (`tests/powertest_app.c`): 1 LATCH, 2 SWITCH, 3 HANG (2026-12-01: POWER STAYED ON, OFF BY SWITCH, STOPPED AT 4.0 S)
- \[x\] POWER TEST: 5 STAY ON: the radio keeps running with the switch off (2026-12-01)
- [ ] POWER TEST: 5 STAY ON: it goes on when it is switched on again; left alone, it is off after 60 s
- [ ] POWER TEST: after it the radio's name, channels and settings are as before
- [ ] Battery empty (6.0 V or less, half a minute): EMPTY: KEY = 5 MIN and beeps; a key: on for five minutes more
- [ ] No key: half a minute later it is dark and silent; a key or PTT shows BATTERY EMPTY and the voltage for five seconds
- [ ] Dark: the power switch turns it off; switched on again with the battery still empty: a minute, then dark again
- [ ] Dark, charger in: it starts by itself some time later (6.40 V for ten seconds); ABOUT does not say RESTARTED; settings as before
- [ ] It never says EMPTY on a battery that is not: transmitting at high power with the battery low, a day's use
- [ ] The voltage it shows against a meter; what it draws while it is dark; the pack's voltage after a night of it
- [ ] POWER TEST: 4 RUNDOWN keeps the lowest voltage and the time, also asleep and over a power-off
- [ ] Wire rate and battery reading (system update, wire needed): P25 listening for a minute plays the voice without gaps; the battery still reads right during and after
- [ ] P25 1.5: a real P25 transmission decodes and the voice is heard on the speaker (tried with a test signal from a UV-K5 only, counted, not listened to)
- [ ] DMR 1.2: a real DMR transmission shows the colour code and caller, and the voice is heard (with a UV-K5 test signal the radio played about half and did not read the caller)

## 6. Computer and phone

- [ ] Web remote by cable: the real picture with colors, keys, long press
- [ ] Web remote by Bluetooth
- [ ] Web remote on an Island build (`!caps` says `picx`): the picture in the theme's true colors, smooth letters and the big frequency whole (119.250, not "1↑9.Z50"), by cable and by Bluetooth; the radio stays as quick while it is watched
- [ ] The same while the built-in ZONES saves or undoes a change to the zone table (it takes the scratch RAM for that), during an app install and during CHIRP: the old picture meanwhile, the true colors again within 2 s after
- [ ] Remote on an Island build whose `!caps` says `picx3`, the web page and the Mac app, by cable and by Bluetooth: a channel name too long for its line scrolls in the picture about as smoothly as on the radio (by cable nearly every step), and by cable no picture is ever half one screen and half another; by Bluetooth only a whole new screen that takes over 1.5 s to come (the first picture does) shows in parts as it comes; a page or Mac app from before (it asks `pic s x2`) sees the picture as before
- [ ] If the radio ever restarts by itself: the start says `CRASH E` with a number and an address after an exception, or `RESTARTED at` and a letter after a hang (the letter says where the main loop was), not only `RESTARTED`
- [ ] Web remote by cable: the screen follows at once; the radio stays quick (games, scan, menu) while it is watched
- [ ] Web remote by Bluetooth: the same
- [ ] Web remote: press a key many times fast: every press counts
- [ ] **PTT-B does not key by itself** while you spam keys in the remote, during an update, or with the cable just plugged in (use a dummy load)
- [ ] PTT-A and PTT-B still key at once, with and without the cable, on the main screen, in SPECTRUM and in WATERFALL
- [ ] PTT-A and PTT-B let go: transmit ends at once
- [ ] Tools tab by cable: every setting shows the value the radio has; change a few of each kind, look in the menu, switch off and on
- [ ] Tools tab by Bluetooth: the same
- [ ] Tools tab: change RX tone while on a channel: it does; CH NAME and SCAN ADD are listed, and work
- [ ] Tools tab: change the squelch and frequency while dual watch is on: the right side changes
- [ ] Tools tab: change something while the radio sleeps: it wakes and takes it
- [ ] Tools tab: APRS and FM settings show up in the apps; a call sign set in the app shows on the page
- [ ] Tools tab: reading all settings doesn't make receive audio stutter badly
- [ ] Tools tab: a radio with a build from before it: the page says to update the system
- [ ] Tools tab: while scanning, in an app or in the menu it says why it can't; delete APRS and its settings are gone
- [ ] Tools tab: read, upload and remove the power-on picture (cable, then Bluetooth); it shows at power-on; pull the cable in the middle, then upload again
- [ ] The site on a phone: the bar at the bottom, the apps list, the remote's screen and keys in one view, the Tools settings
- [ ] On an Android phone by Bluetooth: connect, keys, hold a key, install an app
- [ ] CHIRP read and write by cable, then by Bluetooth
- [ ] Power-on picture from the flash page (the older way, cable only): send, read back, remove
- [ ] Flash stock V0.27 from the page, and your own `.ufw`
- [ ] BT SCAN, BT BEACON, BT INFO after the move to modules
- [ ] Pairing with a phone
- [ ] Rescue mode: ABOUT, `*`: the PC sees the USB device
- [ ] AUDIO LINK (wire needed for analog): Remote page by Bluetooth, Listen: an open squelch on the main screen plays on the phone; closed is silent
- [ ] AUDIO LINK: MODULATION RX-P25 or NXDN48: only the decoded voice plays on the phone, no hiss between calls
- [ ] AUDIO LINK: the app's MENU turns it on and off; EXIT keeps it sending; open SPECTRUM or another app: no clicks, the app still works
- [ ] App cache: open 6 installed apps in turn, then again: the second time each opens at once (no copy); power off and on: still at once
- [ ] App cache: BITCHAT in the background, then open 8 other apps one after another: BITCHAT still gets messages
- [ ] App cache: an app installed before 1.0.19 still opens (or asks for an update); update it from the Apps page: it opens
- [ ] App cache: a system patch while apps are cached in the big slot: they still open after it
- [ ] AUDIO LINK by cable with the DMR app decoding: the voice plays without gaps (before 1.0.20 about a quarter of it came through)
- [ ] DMR app with BLUETOOTH OFF: a call plays on the speaker and the radio doesn't restart; the same with NXDN and P25
- [ ] AUDIO LINK by cable: Listen plays too; the remote's screen still follows while it sends

## 7. Off by default, or another radio

- [ ] FIND HUB: the key from the Tools page goes in with the app open (cable); without it open the page says so
- [ ] FIND HUB: typing a key on the radio; the key is still there after off and on, and after changing settings many times
- [ ] FIND HUB: the radio shows on a BLE scanner app 5 s a minute, with the app closed, asleep too; nothing hangs when Bluetooth goes on and off for hours
- [ ] FIND HUB: receive, dual watch, FM RADIO and the other Bluetooth apps work as before while it is on
- [ ] FIND HUB: a place shows up in GoogleFindMyTools
- [ ] FIND HUB: how much sooner the battery is empty with it on
- [ ] TEXT, between two of ours: a message arrives and shows as delivered; a long one (two parts); SYNC, OK and BAD count
- [ ] TEXT 5RM with a radio that has jakegarrett13-afk's mod, both ways
- [ ] TEXT K5 with a UV-K5 that has UV_K5_playground, both ways
- [ ] TEXT: ready messages, reading, no answer (8 tries, then `!`), EXIT stops it, PTT talks in it, the receiver is as before after EXIT
- [ ] Radio name: after the update the radio has one (MENU, SYSTEM, RADIO NAME), another on a second radio; the same after switching off and on
- [ ] Radio name: changed on the radio and on the web page's Tools tab; kept after switching off; channels, settings and DTMF codes are as before
- [ ] Radio name: BT SERIAL, BT CHIRP and BT BEACON show up under it on a phone
- [ ] TEXT: messages start with the name; 3 leaves it out; TEXT still opens after the update (its place in the flash moved)
- [ ] TEXT 1.4: the list is still there after EXIT and opening it again, and after switching the radio off and on; 0 clears it for good; deleting the app deletes it
- [ ] AES TEXT: installs from the Apps page, under Digital; an older AES TEXT is replaced
- [ ] AES TEXT, into dummy loads only: it opens (the AES block passes its test), two radios with the same password read each other, another password shows nothing
- [ ] AES TEXT, dummy loads: 3 changes the speed on both; which of 150 to 4800 baud get through, and which are the most reliable
- [ ] AES TEXT, dummy load and a meter: LOW and HIGH power
- [ ] AES TEXT, dummy loads: with CARRIER 500 the first message is heard; with none, is it?
- [ ] AES TEXT, dummy loads: three radios: both others answer, names show; 4 gets what a radio missed
- [ ] AES TEXT, dummy loads: two servers joined on one radio, messages from both and from several channels arrive; unread numbers, `*`, the line that says where
- [ ] AES TEXT: the servers are there after switching off and on; leaving one takes it away for good
- [ ] Make an app (web page): HELLO as it is, over the cable: it is in APPS after the restart and works; installed again with a change it replaces the old one
- [ ] Make an app: over Bluetooth; DICE and WATCH; deleted on the Apps page and in the menu; every other app still opens
- [ ] Make an app: an app with an endless loop in `tick`: the radio restarts, the app can be deleted
- [ ] Apps from other people: add a GitHub repository, install one app and then another, both open; Sync after a version was raised, Update
- [ ] Apps from other people: Update for several at once, one MENU press; Delete; a wrong link says what is wrong
- [ ] Extra apps: one installs from the Apps page and opens; EXIT leaves each and the radio receives as before
- [ ] GLASS: a strong station shows in its place; 1-7 change the band, MENU tunes to the peak
- [ ] LEVEL: readings 1 to 4 kept, the difference in dB makes sense with two antennas
- [ ] SAT: a real pass heard from rise to set; the Doppler shown goes from + to -
- [ ] MDC ID: a radio that sends MDC1200 is shown with its number (HEARD goes up without GOOD: bit order or tone is wrong, say so)
- \[x\] TRUNK (the old P25 app, now RX-P25) opened and searched; no 800 MHz signal gets to the chip: every channel reads -132 dBm, the noise at 451 MHz -101 (2026-12-01). Its decoder read a live control channel from an SDR recording
- \[x\] RX PATH (`tests/rxpath_app.c`, made on the page): which path, tuning and gain shows the most DB on a channel that is always there (one NRF radio: tuned to a third, about +2.5 dB on one control channel and +1.2 dB on another, gone 25 kHz away; far from the 14 dB TRUNK needs)
- [ ] RX PATH again with real 20 ms waits (those in the run above were about 3 ms: `SYSTEM_DelayUs` is several times too short at 120 MHz): the same result
- \[x\] RX REG 1.1 (`tests/rxreg_app.c`, made on the page): tuned straight to a channel that is always there above 800 MHz (one NRF radio: +2.6 to +3.8 dB on one control channel with the UHF front end, +3.6 to +4.8 with the narrow filter, less 5 kHz off, 0 with the VHF one; no other setting beats BASE by more than 0.1 dB; EXIT gives back normal receive)
- \[x\] CPU RX 1.1 (`tests/cpurx_app.c`, made on the page): tunes a broadcast station by hand to the FM code's own level; how low the VCO goes (one NRF radio: about 3830 MHz, up to 4400 or more, so straight to 800 MHz is out of reach with N 1; the 5th and 7th harmonics show no more at 869 to 894 MHz than beside it; the 9th shows the broadcast stations)
- \[x\] CPU RX 1.2 (one NRF radio): the VCO goes up to about 4675 MHz; N 4 with the 3rd harmonic locks up to 874 MHz and shows no phone masts at 870 to 874; nothing of a weather station with N 6; no 6 MHz wide television at 482 to 547 or 192 to 217; single peaks in the 500 and 800 MHz bands come back in a second run, but are wider than a 3rd harmonic's signal could be when tuned 300 kHz off
- \[x\] CPU OOK 1.1 (`tests/cpuook_app.c`, made on the page): N stays near 0 with no remote (one NRF radio: yes on the 3rd harmonic; the 5th harmonic and 162.4 to 163.6 MHz straight count pulses with none there, and a hiss learnt on one way spoils the next); a 315 MHz remote held next to the radio shows pulses (no: two minutes on the 3rd harmonic, both sides, 0 and 1 pulses and the same level)
- [ ] `tools/cable_bridge.py`: the radio on a laptop's cable, `radiomon.py` and an app's installation from another PC
- [ ] FM RADIO on a strong and a weak station, 10 minutes with no call: it never leaves by itself (the BK4819 now listens all the time, FM's noise may look like a call); a short call is heard, also on the other side with dual watch
- [ ] PC INSTALL on APPS+SYS: a system update by cable without MENU; deleting still asks
- [ ] PC INSTALL (power on with `=` held, MENU → SYSTEM): set to APPS with the radio's keys it stays over power-off; the cable then puts an app in the external flash without MENU; a system update and deleting still ask
- \[x\] PIN LOOK 1.2 (`tests/pinlook_app.c`): MENU, cable out, quiet, then talk: PC6 does not move while PA1 does (one NRF radio: PC6 512 throughout, PA1 0 then 457)
- \[x\] FLAT AUDIO 1.1 (`tests/flataudio_app.c`): keys 1 2 3 switch the receive filters off, 4 the audio's kind; recorded through a K1-to-TRRS cable, the noise gets wider (one NRF radio)
- \[x\] P25 CPU (`tests/p25cpu_app.c`, `python tests/p25cpu_make.py`, `python tests/p25cpu.py send`): a P25 recording sent over the cable decodes as on the PC; with the float unit about 20 % of the CPU (one NRF radio)
- \[x\] P25 LIVE 1.1 (`tests/p25live_app.c`, `python tests/p25live.py`): with the receive-audio wire to PC6, blocks at 24 000 a second reach the PC: quiet is flat, receiver noise is strong and reaches below 300 Hz (one NRF radio)
- [ ] P25 LIVE `live`: a strong P25 signal decodes on the radio from the wire (tried only on a weak 800 MHz one: nothing, and 14 % of the samples missed)
- [ ] The PC6 guard: after the system update the radio starts and works as before; with the wire, the speaker sounds the same
- [ ] The wire sampler (`WIRE_Start`, Timer 1): RX-P25 decodes for minutes with MISSED near 0; the keys, the screen and the battery reading go on; EXIT, then the radio as before
- [ ] RX-P25 (the wire and a system with `WIRE_Start`): MENU on a P25 control channel in VHF or UHF: NAC, SITE and MSGS count; 2 sweeps and finds it
- [ ] RX-P25: 3 follows a call to its voice channel, shows its talkgroup, comes back when it ends; ENC on an encrypted one
- [ ] RX-P25: `!app p` streams voice frames to the PC during a call
- [ ] RX-P25 1.1: the voice of a clear call on the speaker, no PC; the volume knob sets it; the raw buzz quiet under it; `!app s` gives voice, us, max
- [ ] Sound from an app (`FMRX_PcmStart`): stops when the app ends; FM RADIO and the key beeps as before
- [ ] NXDN48 1.0: MENU on an NXDN control channel shows its site; 1 scans the memory channels; 3 follows a call
- [ ] NXDN48: the voice of a clear call on the speaker, no PC; `!app s` gives voice, us, max (each frame under 20 000 us)
- [ ] MODULATION set to NXDN48 (1.0.11): the main screen shows NXDN48 in the tags; a call on that frequency is heard decoded; the raw buzz stays quiet
- [ ] The same with RX-P25 on a P25 frequency
- [ ] With a mode set: opening an app and leaving it, changing the frequency, sending, switching off and on: the mode comes back by itself, the radio as before
- [ ] MODULATION back to FM: the radio sounds as before (squelch, volume, the filters)
- [ ] Channel settings follow the channel: set MODULATION (e.g. NXDN48), STEP and SQUELCH on a channel, CH SAVE; another channel and back brings them; the VFO keeps its own (VFO on P25, a channel on FM: VFO/MR switches the mode)
- [ ] A channel saved with a mode while DUAL WATCH is on: the bottom line says DW PAUSED: NAME, and the mode plays
- [ ] Channels from CHIRP or stock (no settings of ours): AUTO, no mode, the side's step and squelch; CHIRP still reads and writes them
- [ ] VFO/MR to channels and back: the VFO is where it was tuned, not the channel's frequency (both sides; also after power-on in channel mode)
- [ ] Typing 462.5625 (4625625, MENU) and 446.00625 (44600625) tunes there; 146520 and a pause still works as before
- [ ] POWER: HIGH, LOW, OFF; OFF refuses PTT on that channel, is kept with the channel, and CHIRP reads it as duplex off; the POWER key only switches HIGH/LOW
- [ ] Two radios with BLUETOOTH ON: each shows under its own name on a phone (BT SERIAL open), and each pairs on its own; a phone paired before needs to forget the radio and pair again once
- [ ] Web page installed as an app: Bluetooth stays connected when switching Apps, Remote and Tools
- [ ] BLUETOOTH ON and MODULATION NXDN48 (or RX-P25): the mode starts (before: MODE DID NOT START); a phone on BT SERIAL meanwhile still works
- [ ] A mode with DUAL WATCH on: the DW tag goes while the side has a mode, and the mode plays (before, dual watch kept it off without a word)
- [ ] When a mode can't run, the bottom line says why once (MODE OFF: SCANNING, UPDATE WAITING, MODE APP NOT THERE, ...)
- [ ] RX-P25 1.3 / NXDN48 1.2 as a mode: a call shows `TG ... FROM ...` (or `GRP ...`) on the main screen's bottom once, not on every frame; an encrypted one says ENCRYPTED in yellow
- [ ] NXDN48 1.3: a 10 s call gives far more voice frames than 1.2 did (Sean saw 28 of about 500); `!app s` after it: lich and sacch mostly good, few bad. Between calls the speaker stays quiet (fewer false frames from noise)
- [ ] System 1.0.16 with NXDN 1.4 (was NXDN48): MODULATION lists NXDN48 and NXDN96; each runs as the mode and its name shows on the main screen; a channel saved with NXDN96 comes back as NXDN96, and so does the VFO after a restart
- [ ] NXDN 1.4 as an app: MENU listens until MENU again, the counts change while it listens; UP / DOWN tune (the frequency on the top line), listening goes on there
- [ ] 1.0.18: more than 32 apps installed (small ones), all in the menu after a restart
- [ ] 1.0.18: an app numbered over 39 (installed after 30-39 were taken) on a BUTTON MAP key, kept after power-off
- [ ] 1.0.18: BITCHAT going on in the background stays on while SNAKE, SUB-GHZ or another installed app is open (BITCHAT installed again after the system update: it moves to the big slot)
- [ ] 1.0.18: with APRS installed, the Remote page lists the APRS settings (call sign, SSID, icon, beacon, position) and changes them; without it, none
- [ ] 1.0.18: an update over Bluetooth carries on when the link drops for a moment (walk away and back while it sends)
- [ ] Apps moved to the apps repo (1.0.18): after the system update, MENU -> APPS has only WEATHER and HEARD (and FM RADIO); the Apps page offers SPECTRUM, SIGNAL METER and the other 18 to install, and no install or delete for WEATHER, HEARD, SYSTEM INFO; installed SPECTRUM opens from F+5; APRS on MODULATION; TIMER keeps counting after EXIT; BT CHIRP with CHIRP
- [ ] TX POWER follows the channel: on a channel set OFF, go to another channel and back: still OFF (no transmit); LOW the same; set HIGH again: it transmits on its receive frequency
- [ ] Squelch follows the channel: on a channel, change SQUELCH (menu or the SQL keys); another channel keeps its own; back on the first, it has the new one; VFO/MR back to the VFO brings the VFO's own. The same for STEP and MODULATION
- [ ] P25 1.4 (was RX-P25): UP / DOWN tune while it listens (MENU) or stands still
- [ ] After installing NXDN and P25: delete the old NXDN48 and RX-P25 apps; MODULATION then lists only the new names
- [ ] MODULATION set to APRS on the APRS frequency: the packet sound is off; a station heard shows on the bottom with distance and direction (your position set) or what it sent
- [ ] APRS mode: a message to you shows `MSG FROM ...` with the envelope, is acknowledged on the air, and is unread in the APRS app
- [ ] APRS mode with BEACON set: the beacon goes out on time, with no CTCSS tone or PTT ID on it, and waits while someone else is on the channel
- [ ] APRS mode: open the APRS app: the stations heard meanwhile are on its list; leave it: the mode comes back
- [ ] FSK LOOK (`tests/fsklook_app.c`, driven over the cable): the level on a busy and an empty frequency differ; sync words found on a known 1200 bit/s FSK signal, none on an empty one
- [ ] CPU LAB 1.1 (`tests/cpulab_app.c`, made on the page, driven by `python tests/cpulab.py COM4 map out.json`): the sweep runs from 66 to 1160 MHz; what stands out, with the antenna on and off
- [ ] P25 FM (`p25fm` in UV-5R-Mini-Apps, needs a system with `FMRX_Tap`): it starts, the sound of the FM receiver is there, the keys still answer, EXIT gives back the radio and the key beeps
- [ ] P25 FM on a P25 signal in the FM band (a test transmitter): FRAMES counts; on a control channel above 108 MHz: whether FRAMES ever counts
- [ ] TONECALL: 1750 Hz opens a repeater that wants it (into a dummy load first); refused outside the TX lock
- [ ] CALC, METRONOME, MINES: played with; the metronome is steady
- [ ] Apps page: a 1.0.3 radio is offered 1.0.4; "Update everything" puts it in and the radio starts; then BITCHAT installs (or says what to delete)
- [ ] **The crystal fix (after 1.0.5), first of all:** BT SERIAL shows on this PC's scanner, which never heard the radio; nRF Connect shows its service 6E400001 and stays connected for a minute
- [ ] **The link fix (after the crystal fix):** BT SERIAL with a phone and with Windows: connected for five minutes; after disconnecting, it can be found again without EXIT
- [ ] The link fix: BT SERIAL, 9 REMOTE: the web remote by Bluetooth shows the screen and presses keys; the radio doesn't hang
- [ ] The crystal fix: FM RADIO: a weak station sounds the same or better, and RDS
- [ ] The crystal fix: pairing (press 5) with a phone and with Windows
- [ ] Paired-only builds (the default): BT SERIAL from an unpaired PC is refused ("insufficient authentication"); after 5 and pairing, with the code typed on the PC, it links and installs an app
- [ ] Apps page on a radio flashed elsewhere (a release): "Update everything" says it is building the system the radio runs and sends about 30 KB, not the full cable flash; the radio restarts on the newer system
- [ ] Apps page from a second browser, on a radio the first one flashed with switches off their defaults: the log says the switches it read from the build name, and it sends a small patch, not the whole system
- [ ] A build name carrying a compiler id the site does not publish (`v1.0.21-web-<other>`): the page names the missing id instead of building; with that compiler kept (`mksite.py --toolchain-keep <dir>`) the same radio is rebuilt and patched
- [ ] SLEEP NOW and waking with BT SERIAL's link, with BITCHAT and with BLUETOOTH on: no restart (1.0.5 and before restarted)
- [ ] MENU, BLUETOOTH, BLUETOOTH ON: the phone finds the radio by name, asks for the code the radio's main screen shows, and the remote works
- [ ] The radio off and on: Bluetooth is on again and the page connects without pairing
- [ ] After two minutes: a BLE scanner shows no name, and another address a quarter of an hour later; the paired phone still connects
- [ ] A phone that isn't paired: no remote, and it is dropped after 20 s
- [ ] BLUETOOTH ON and BITCHAT in the background together: both work for half an hour
- [ ] BLUETOOTH ON: how much sooner the battery is empty
- [ ] The page installed on an Android phone: it asks, opens on the remote control, starts without a network
- [ ] Installed app: radio off, or walk away and come back: it connects again by itself; screen of the phone off for ten minutes, then back
- [ ] Remote page refreshed while connected by cable: it connects again by itself; after Disconnect it does not; the cable pulled and put back: it connects again
- [ ] Remote page refreshed while connected by Bluetooth: it connects again by itself, or says that this browser cannot (say which browser)
- [ ] The letters on the remote's keys match what the radio types
- [ ] Charger plugged in on the main screen, radio quiet: within ten seconds the battery in the top bar has a bolt; pulled: it goes
- [ ] The same with the screen dark, with percent or volts shown (green), with Bluetooth on, with the battery nearly full, with another charger
- [ ] Charger in while a station is heard, while an app is open, or before switching on: the bolt comes in three to ten minutes (or not: say so)
- [ ] No bolt without a charger in a day's use: after transmitting, FM radio, flashlight, scanning, sleep
- \[x\] SLEEP NOW, then the charger in: the screen comes on (2026-11-30)
- [ ] It comes on within half a second (a second while it listens), with the bolt; it sleeps again by itself; pulled: it stays asleep, the bolt is gone at the next wake
- [ ] CHG SLEEP OFF (SYSTEM) and SLEEP 1 MIN, charger in: still awake after two minutes; pulled: asleep a minute later (15 s if the charger had woken it)
- [ ] The same with the charger pulled while an app is open: it still goes to sleep later
- [ ] CHG SLEEP is kept over power-off; with it OFF, SLEEP NOW still sleeps while charging
- [ ] Charging with the bolt, then an update (a restart) with the charger left in: the bolt is there again after ten seconds
- [ ] Asleep for a night without a charger: the screen does not come on by itself
- [ ] Screen dark but not asleep, charger in: the light comes on within ten seconds
- [ ] On an iPhone's home screen: opens on the remote control and says that Safari can't reach the radio
- [ ] Top bar: Bluetooth's sign, blue with a link, grey while waiting, gone when off; on the main screen and in apps; F still shows instead while on
- [ ] BT SERIAL, remote control linked, EXIT: the link stays and the remote works on every screen; it opens FM RADIO and comes back after it; five minutes after the PC goes, Bluetooth is off
- [ ] BITCHAT 3.1 (C++): installs over 3.0; public chat, private chat and the background work as before
- [ ] Make an app: COIN (several files) and BALL (C++) build, install, open and close on the radio
- [ ] BITCHAT 3.0: installs on the new system; opens in a second or two; the public chat works as before, with a phone
- [ ] BITCHAT 3.0: 2, MENU on the phone's name, write: the phone shows it as a private message; the radio's line ends in + and then ++ (say iPhone or Android)
- [ ] BITCHAT 3.0: a private message from the phone: shown with *, a higher beep; the phone shows delivered, and read once the chat is on the screen
- [ ] BITCHAT 3.0: 2 in the private chat: THEIRS and OURS are what the phone shows as fingerprints
- [ ] BITCHAT 3.0: the phone app closed for good and opened again: the next private message still arrives, either way
- [ ] BITCHAT 3.0: a private message in the background: envelope, beep; read only after the app is opened
- [ ] BITCHAT 3.0: two radios: a private chat, each reads the other; a third one between them shows nothing of it
- [ ] BITCHAT 3.0: the links hold while keys are agreed on (about a second), nothing restarts
- [ ] BITCHAT 2.5: EXIT, then a message: screen on, three green blinks, a beep, the envelope; opening BITCHAT shows the message and the envelope goes
- [ ] BITCHAT 2.5 in the background: receive, transmit, scan, dual watch and games as before; FM RADIO, BLE SCAN and BT SERIAL work, and it links again after them
- [ ] BITCHAT 2.5: AES TEXT or SUB-GHZ open meanwhile: both work, BITCHAT starts anew after them; 9, EXIT: it ends
- [ ] BITCHAT 2.5: how much sooner the battery is empty with it in the background
- [ ] TEXT 1.2, two radios: the other on its main screen: a message opens TEXT there and arrives; asleep, with dual watch on the other side, with a CTCSS tone; it closes by itself when nothing comes; 4 turns it off
- [ ] AES TEXT 2.1, dummy loads: a message opens AES TEXT on the other radio's main screen; after `*` it arrives
- \[x\] BITCHAT 2.2: a message while the screen is dark: the screen comes on, three fast green blinks (Sean, 2026-11-29)
- [ ] BITCHAT 2.2: a message while the radio sleeps: the screen comes on, three fast green blinks, a beep; a key then works at once
- [ ] BITCHAT 2.3: each person's messages in a colour of their own, on every line of them; what the radio says is grey
- [ ] BITCHAT 2.2: the phone's name stays (not ?199C) after ten minutes linked
- [ ] BITCHAT 2.0: installs after the page says what to delete; opens at once and says LOOKING FOR OTHERS
- [ ] BITCHAT 2.0: one radio and a phone with Bitchat open: they link with nothing to do on either; a message each way; say iPhone or Android, and what the bottom line says
- [ ] BITCHAT 2.0: two radios, no phone: they find each other (how long?), a message each way
- [ ] BITCHAT 2.0: two radios and a phone that only one of them reaches: messages go through
- [ ] BITCHAT 2.0: two phones at once, out of each other's reach: the radio passes messages on
- [ ] BITCHAT 2.0: the radio's name shows on the phone; 3 changes it everywhere; stays linked for five minutes; comes back after going out of reach
- [ ] BITCHAT 2.0: after EXIT the radio receives as before, and BLE SCAN, BT SERIAL and BT BEACON work as before
- \[x\] FM broadcast transmit (`ENABLE_APP_FMTX`), into a dummy load only
- [ ] `ENABLE_DEBUGGING=1` build starts
- \[-\] NRFB radio (stock V0.04): flash from the page with NRFB picked, then the same list from section 1. A user did: it starts, CALIB OK ([issue 1](https://github.com/MegaTheLEGEND/Open-UV5R-Mini/issues/1), 2026-12-03); the rest of the list not reported yet
- [ ] NRFB: the microphone is as loud as on stock V0.04 (the 6-bit gain), and the V0.04-only init registers did not make receive or transmit worse
- [ ] NRFB (test build `nrfb-rxtx`, on Clear, V0.05): receive and transmit set-up as stock V0.04 (REG_4F per band, 47, 43, 52, 51, 25, 24). In SDR Workbench against `nrfb-filters` and against stock on Black: a weak station on 145 and 435 MHz (and one outside the ham bands, such as airband or 400 MHz) is received as well or better; transmit deviation (wide and narrow) is as stock or nearer; a CTCSS tone (88.5 and 131.8 Hz) is sent at the right frequency and a station using it opens the squelch; DCS normal and inverted are both sent and decoded between this radio and a second one; DTMF still decodes; DTMF and call tones transmit (the `REG_24` value for them is unconfirmed); transmit start: with the debug build's register view, `REG_52` reads the tone's value after PTT with CTCSS and 0 with DCS
- [ ] NRFB (test build `nrfb-filters`, on Clear, V0.05; Clear's filter bytes are all 0, so set 0: `54/44 = 9009`, `55/45 = 31A9`, `75/74 = F50B`): receive on a weak station on 145 and 435 MHz is as in `nrfb-init` or better, no new noise or deafness; check the filter registers in the debug build's register view: the six read as above
- [ ] NRFB (test build `nrfb-init`, on Clear, V0.05): the BK4819 start-up values are stock V0.04's. In SDR Workbench against the build before: a weak station on 145 and 435 MHz is received as well or better, and transmit deviation on the SDR is as before or nearer stock; CW and AM FIX (airband) still work
- [ ] NRFB: back to stock V0.04 from the page
- [ ] Receive (1.0.22): a station that gets much weaker mid-transmission but keeps the squelch open is still heard
- [ ] RF chip `0x4829` (Black or Clear; the key test shows `REG_00`): after this build, APRS receive from another radio hears packets; voice receive on a weak station is no worse than before; TEXT with the messaging fix later. On Green (`0x4819`) nothing changes
- [ ] NRFB V0.05: flash from the page with stock V0.05 picked: it starts, CALIB OK, receive and transmit
- [ ] NRFB V0.05: update mode again (PTT-A + `=`), a second flash works, and back to stock V0.05 from the page
- \[x\] ABOUT shows the stock base on NRF V0.27, NRFB V0.04 and NRFB V0.05, including after an Open to Open update: one radio of each (2026-12-14, this change on upstream `91d9bc2`)

## 8. Menu pages (the flicker when a page changes)

- \[x\] NRF (this radio, 2026-12-06, `fee54e6-web-9269a36c-c5e5edf`): a page change paints over the old one; scrolling one row and five; EXIT back to the main screen; the apps as before
- \[x\] NRFB (samuelson's radio, 2026-12-05, as reported in the pull request)
- [ ] Both kinds, a long menu: hold DOWN at the last row and at the first, and MENU on a page: nothing on the panel is left from the page before

## 9. Flasher, either kind

- [ ] `python tools/uv5r_flasher.py --radio nrf` and `--radio nrfb` on a radio of each kind: the kind is named before anything is sent, and a file of the other kind is refused
- [ ] The same for a `.json` patch: an image that is not MM9PDY's to-stock one is refused for its update mode
- [ ] Flash page, step 1: it asks hardware, then firmware version, then NRF or NRFB, one at a time; changing an earlier
      answer takes back the later ones; a pair that does not go together (V0.04 and NRF) is refused; Flash stays off until
      all three are answered
- [ ] Flash page: V1.0 offers V0.27 and V0.26, V1.7 does not offer V0.26
- [ ] ABOUT names the stock version and hardware: HW V1.7 on a V1.7 radio (NRF and NRFB), HW V1.0 on a V1.0 one,
      without the PTT swap changing it
- [ ] A hardware V1.0 radio that came with V0.27: it flashes and PTT-A and PTT-B are right with the swap on; step 4 says PTT-B + =; the
      Stock choice puts it back (note whether A and B are then reversed)
- [ ] Flash page: V1.0 warns that stock V0.27 leaves PTT-A and PTT-B reversed, and can still be flashed
- [ ] Flash page: V1.0 ticks Swap PTT-A and PTT-B under Features, V1.7 unticks it
- [ ] A hardware V1.0 radio with Swap PTT-A and PTT-B built in: the large PTT keys side A and the small one side B, KEY
      TEST and apps agree, and update mode is still entered with the small PTT + =
- [ ] A hardware V1.0 radio that came with V0.26, with a full flash dump and the rescue wires ready: flash from the page
      with V1.0, V0.26, NRF. It starts, ABOUT says NRF V0.26 HW V1.0, CALIB is OK, the voice and beeps sound right,
      receive works, transmit on an allowed band works, PTT-A and PTT-B are on the right sides
- [ ] On that radio: a second cable flash with PTT-B + =, and a wireless update from a browser that did not build the
      first one (the PTT swap stays)
- [ ] On that radio: the Stock choice downloads the V0.26 file and puts stock V0.26 back; it starts, the voice works

## Zones

Needs a zone table in the radio (MM9PDY's MMZ1 format, written over the programming cable).

- [ ] MENU, SCAN, ZONE: lists ALL and each zone with a channel; A and B keep their own
- [ ] UP, DOWN and the channel scan stay in the zone; a channel typed by number still works
- [ ] Delete some channels from the radio while they still belong to the selected zone. UP, DOWN and scan stay responsive and skip the deleted slots.
- [ ] The small line shows the number and the zone name
- [ ] The zones of both sides are still selected after a restart
- [ ] CHIRP upload and download afterwards: channels and the zone table are as before
- [ ] ZONES app (Apps page, system with the zone table; open it from BUTTON MAP): it lists ALL CHANNELS and each zone, MENU puts the selected side in the zone, V/M lists the zone's channels, EXIT leaves. Switch sides on the main screen and do side B
- [ ] ZONES with the side on a VFO: it says so and changes nothing
- [ ] CH ZONES (personal build, CHANNEL menu, on a memory channel): shows IN n OF m; MENU, then UP/DOWN through the zones (NAME IN or NAME OUT), MENU puts the channel in the zone or takes it out; after a restart MENU, RADIO, ZONE and UP/DOWN in the zone follow the change
- [ ] ZONES+ 2.2 (personal, needs the personal build's zone writing): * then ADD A ZONE, a name typed on the keypad, MENU: the zone is listed (gray while empty); CH ZONES can put channels in it; RENAME changes its name
- [ ] ZONES+ 2.2 DELETE: asks first; the zone goes, the later ones move up, and every channel is still in the radio with its settings; UNDO LAST CHANGE puts the zone back with its channels
- [ ] After zones were changed on the radio, Codeplug Studio reads the table back as the radio shows it
- [ ] CHANNELS (UTILITIES): opens on the side's channel; a number typed goes there; V/M goes through the zones; MENU puts the side on it
- [ ] CHANNELS, *: rename, in the scan, its zones, delete (asks), undo; the main screen has the new name after EXIT
- [ ] CHANNELS on a side on VFO: the side goes to channel mode, on the channel picked
- [ ] ZONES, *, Skip in scan on a zone: SKIP on its row; a scan with the side on ALL passes its channels by, but not one that is in another zone too
- [ ] A side in a zone marked Skip in scan still scans that zone; a scan with every zone marked says ALL ZONES SCANNED
- [ ] A scan of all channels stopped on a signal: 0 held says the zone SKIPPED and goes on without it; 1 has it back; 0 pressed skips the channel alone
- [ ] TEXT 1.9 (Mini mode), dummy loads, on a radio with calibration byte `0xF216` in 0-7 or 9-16 (8 and 17-255 give no trim): update to system 1.0.24 or newer. Both TEXT and AES TEXT 2.8 start at -550 Hz from the channel and retune up to +/-1200 Hz on retries. Immediately after opening the app, before a retry retunes it, read REG_38 and REG_39 using a debug build and remote link (`bk 38`, `bk 39` in `radiomon.py`). REG_39 is the high word and REG_38 the low word, in 10 Hz units. Compare with the same app, mode and offset on a radio with trim byte 8, or calculate the expected frequency: the trim is about (byte - 8) x 0.5 ppm, applied after the app offset. A message arrives both ways with a radio whose trim byte is 8, including on a channel at 435 MHz, where the largest trim is about 1.7 kHz. The AES TEXT 2.8 half is for someone licensed to try it, on dummy loads.
- [ ] TEXT 1.7 and AES TEXT 2.6 on two radios: a message gets its = mark (the other radio answers) when the channel is a little noisy; the microphone stays off while it sends, also on an NRFB radio, and works again after

## CPS (Tools, channels)

- [ ] One connection: connect by cable at the top, then Read radio; with nothing connected the page says to connect there, and a file still opens and edits
- [ ] Connected by Bluetooth: the page says the CPS needs the cable, and Read and Write are off
- [ ] While Read or Write runs the remote's polling and Listen are off; after it, also after an error or a cancel, they come back
- [ ] The table: one line a channel (#, name, receive, transmit or offset, tones, power, width, scan, zones); the header stays while only the table scrolls
- [ ] Click, Shift click and Ctrl click select; double click on name, receive or transmit edits that cell; Enter or a double click elsewhere opens the editor beside the table
- [ ] The All filter with all 999 places: the table scrolls without a pause and the page does not grow
- [ ] A cable read: the channel list is the radio's, and Write says the radio already has it, so nothing is written
- [ ] One name changed and written: the page asks first and counts one channel changed; the radio shows the name after a restart
- [ ] A channel deleted and one added, written, then read again: the summary and the second read agree
- [ ] The backup downloaded before the write opens again with File, Open a backup
- [ ] CHIRP's own download afterwards: the channels are as the page has them, and its upload still works
- [ ] Settings, DTMF and VFO: one change each, written, and the radio keeps them after a restart
- [ ] A phone at 375 px: a row shows #, name, receive and a small shift and tone mark; the editor is a sheet over the page; the page does not scroll sideways

## CPS (Bluetooth)

- [x] A write from the web CPS succeeded (Sean, 2026-12-08)
- [x] Test build installed from a phone over Bluetooth; Read radio then works from the main screen, with no app open (Sean, 2026-12-08)
- [ ] Connected by Bluetooth, Read radio: the channels come, and the remote works again afterwards
- [ ] One channel renamed and written over Bluetooth: each block reads back, and the radio shows the name
- [ ] The same with the older system and BT CHIRP open on the radio

## CPS (TX lock warning)

- [ ] Needs the new system. Read the radio, save a channel that transmits outside what the TX lock allows: the editor says the radio will not transmit there, and why. With TX lock UNLOCKED there is no warning

## CPS (Tools, zones)

- [ ] Read a radio that has zones (MM9PDY's table): the Zones tab lists them with their channel counts, and Write says the radio already has it
- [ ] A zone renamed and a channel ticked into it, written: the page counts a zone changed, and the radio's MENU, SCAN, ZONE shows the new name
- [ ] A zone deleted, written: the radio no longer offers it and its channels are still there
- [ ] A radio whose firmware has none: Write says the firmware has no zones and to update the system
- [ ] Sorting the channel list and writing: each channel keeps its zones
- [ ] A phone at 360 px: the zone list and its channel ticks fit, and the page does not scroll sideways

## Scan keys and range

- [ ] A memory scan and a frequency scan stopped on a signal: UP goes on upwards, DOWN downwards (issue 105); the signal stops it again the next time round
- [ ] A frequency scan goes on from where it is through 660 MHz to 840, through 1300 to 18 MHz, both ways, without looping in a part; EXIT stops it where it is (personal build: it came back)

## Scan audit fixes (2026-12-21, personal build)

From the code, the PC tests and the emulator (`tests/scan_next_host.py`, `tests/scan_candidate_host.py`,
`tests/scanskip_app_host.py`, `tests/radio_host.py`, `tests/scanfix_emu.mjs`). None of it has been on a radio.

- [ ] Beside a computer or with the cable in, where the level reads far over the squelch everywhere: a scan is fast again after a second or so, and still stops on a station, on channels and on frequencies (`tests/radio_host.py`)
- [ ] A channel scan with several busy channels in a row, then a weak one that just opens the squelch by hand: the scan stops on the weak one too, lap after lap (the level look's noise average no longer counts signals)
- [ ] A scan list where most channels are busy at a modest level: after a minute of scanning each of them still stops the scan
- [ ] Issue 23 again: a VFO scan on VHF at the default squelch, and a channel scan over VHF and UHF channels mixed, run as fast as before and do not wait on each quiet step
- [ ] A scan started right after the band was changed (VFO on 70 cm after a scan on 2 m): the first weak signal is stopped on
- [ ] `=` (SCAN) tapped and PTT pressed right after it, and a scan started from MENU, SCAN during the end of a transmission (roger beep on): either no scan starts or it stops on signals; it never runs round without stopping on anything
- [ ] BUTTON MAP with `=` PRESS, `=` DOUBLE or LAMP PRESS on SQUELCH +, SQUELCH -, REVERSE or CH TO VFO, pressed while a channel scan runs: the scan stops (SCAN STOPPED), no channel's squelch is changed, and it stays in channel mode; pressed again with no scan it does its work
- [ ] MONITOR on a mapped button while a scan moves: nothing happens; on a scan stopped on a signal it opens the squelch as before
- [ ] VFO scan, 12.5 kHz step, started on a frequency between two steps (146.523 typed) with a signal there, then DOWN: the next frequency looked at is 146.5125, not 146.500
- [ ] VFO scan down across 118 MHz with the 2.5 kHz step (8.33 kHz in the airband): 118.000, then 117.9975, 117.995 and on down, none passed
- [ ] In a zone, key 0 on each SCAN ADD channel the scan stops on: the zone's channels with SCAN ADD off are not scanned in their place
- [ ] Key 0 on every channel of the scan: the bottom line says ALL SKIPPED: UNDONE, and the scan goes on over all of them (it ended with a beep and could not be started again until power-off)
- [ ] SKIPPED (1 UNDOES) is on the bottom line only while the scan runs; stopping the scan takes it away
- [ ] A channel skipped with key 0, the scan stopped, that channel dialed with UP or DOWN: a SKIP tag in the note color where a SCAN ADD OFF channel has its gray SKIP tag; key 1 during a scan, or power-off, takes it away
- [ ] SCAN MODE SEARCH, stopped on a signal that stays on: a new scan start goes one step or channel on and scans from there (it ended at once on the same signal)
- [ ] Squelch 0, a VFO scan and a channel scan, CARRIER, TIME and SEARCH: the scan moves, stops on a real signal and goes on after it. Say how it sounds: noise is heard for a moment on each candidate
- [ ] A channel with its own squelch 0 in a scan list of squelch 3 channels: the channel after it is not passed when it has a signal
- [ ] A strong local signal (another handheld nearby) on a scan channel: stopped on at the first pass, every time
- [ ] Scan speed over about 100 memory channels with nothing on the air: the same as before these changes
- [ ] SCAN ADD switched in the menu over an app that scans (NXDN48's 1), a channel deleted there, CH ZONES changed there: the running scan takes the change at once

After the review of those fixes (same day). The emulator's squelch bit is simply "a signal is there", whatever the
thresholds in the chip are, so the squelch 0 boxes can only be answered on a radio, and on both kinds:

- [ ] NRF, squelch 0, antenna on, nothing on the air: a CARRIER scan keeps moving for a minute (it does not stop on plain noise), and SEARCH does not end by itself. At squelch 0 the chip now holds squelch 1's thresholds
- [ ] NRFB, the same
- [ ] NRF and NRFB, squelch 0, no scan: a signal that opens squelch 1 lights the receive light and holds dual watch on its side as before; plain noise does not hold dual watch on a side
- [ ] Squelch 0, a scan stopped on a signal (CARRIER): it goes on 2 s after the signal ends, and a short crack of noise does not stop a moving scan (three squelch readings in a row are needed to stop it)
- [ ] Low squelch on a noisy VHF band (noise well over the open level, issue 23): the scan is slow for the first ten seconds or so at most (about 300 ms a step while it learns the noise), then as fast as before
- [ ] Scanning under static (a noisy power supply or motor nearby): the scan is about as fast as with the release before these changes, not clearly slower
- [ ] A strong local signal is still stopped on at the first pass with that static around

## Scan display and progress

Matched SDK builds against upstream `216d599` used the same compiler, options and build identifier
for each target. System sizes in bytes exclude installed apps.

| Target | Upstream | This branch | Increase | Free of 311,296 B |
| --- | ---: | ---: | ---: | ---: |
| nrf | 219,684 | 221,060 | +1,376 | 90,236 |
| nrfb-debug | 220,356 | 221,540 | +1,184 | 89,756 |

Ordinary BSS grows by 136 B; RAM2 and other allocated RAM sections are unchanged. Production selection/
progress/cadence tests pass with ASan/UBSan, including zones/fallback, skips/expiry/undo, both directions,
999 slots, VFO and clock wrap. The real renderer passes pixel bounds and full/incremental comparisons
for the three display modes, both sides, single/dual layouts and receive/hold/TX/entry transitions.
Preview screenshots are under `docs/scan-display/`. This upstream-font branch has not been flashed.
A related UI+ version boots on one NRF, but perceived motion and throughput still need hardware review.

Full `make check` passed on Linux. The earlier native macOS run stopped at Clang's ELF section
error in `appdata.c`. No update/core, storage layout, channel ABI or font asset changes.

## Microphone meter (main screen)

- [ ] Holding PTT and speaking: the signal bar under the name (one side) or across the panel (two sides) shows the voice level, green, yellow from two thirds, red from five sixths, instead of filling red; the bottom line shows only "TX 0:42" (moved there from the bottom line 2026-12-16; emulator and PC preview only)
- [ ] The bar follows the voice after MIC GAIN: the same speech reads higher at +15 than at -15. Silence is empty and loud speech reaches red. It reads the chip's voice amplitude (REG_64) on a log scale, 6 dB a segment from 8, which is a guess: if it sits low or high, say where
- [ ] The bar is gone when PTT is released, and there is none on receive
- [ ] BLUETOOTH ON with no phone connected: transmitting makes no ticking in the audio on a second radio (the radio stops advertising while you transmit); a connected phone still ticks, and the radio is found again after PTT is released
- [ ] MENU, TRANSMIT, MIC METER OFF: the signal bar fills red while transmitting, as before, and the quiet pulse in the transmitted audio is gone or not (say which); ON brings the bar back; the setting is still there after a restart; BAT SAVE keeps its value
- [ ] MENU, SYSTEM, MIC GAIN (under VOLUME): -15 to +15 (one chip step, 0.5 dB, each) moves the transmit audio the other station hears (try it on a second radio); 0 is the calibrated gain; the setting is still there after a restart

## Layout 4 (bigger firmware)

- [ ] Full cable update from 1.0.22: the radio starts, settings and channels are as before.
- [ ] Apps installed before the update still open (or the Apps page says which to install again).
- [x] After that, a system update from the Apps page installs (the patch waits in the external flash). NRF, 2026-12-08.
- [x] Power cut during that install (battery out): it carries on at the next power-on. The power switch alone does not stop it. NRF, 2026-12-08.
- [ ] Back to stock from layout 4.
- [ ] The Apps page on a radio still on the old layout shows the cable update notice.

## Theme

The default gray for the side not in use is brighter (issue 72):

- [ ] In daylight the side not in use can be read, and still looks different from the selected side

Optional [UI+ font downloads](assets/fonts/uploadable/README.md), host-checked against the FNT1 browser parser
and C reader; the upload path has not been tried on a radio with these files:

- [ ] Upload UI+ 9x12 for channel names: a 12-character name fits; inspect both sides and the single-VFO view
- [ ] Upload UI+ 6x6 for menus and settings: glyphs remain legible within the existing 6x8 cells
- [ ] Both selections survive restart; Use built-in restores each role independently

System with the theme table (the colors of the radio's own screens) and the THEME app from the Apps page. Tried so far
only through the cable monitor and screenshots on one NRF radio (2026-12-11), not by a person holding it.

- [ ] THEME (MENU, APPS): the ten rows and the preview; 1 presets, MENU picks one, 2 applies it: the status bar, the
      main screen, the menu and the help screen all change at once
- [ ] Each of the six presets: nothing unreadable on the main screen, the menu (selected row), the status bar and a tag
- [ ] After switching the radio off and on the colors are still the ones applied
- [ ] Hold EXIT while switching on: the default colors, and the saved theme is still there the next time without EXIT
- [ ] A white background with white text: REFUSED with the reason; nothing changes
- [ ] 3 puts the defaults back, also after a restart
- [ ] Applying twice within a second: the second says to try again
- [ ] While transmitting or during a cable update an apply is refused
- [ ] The built-in apps (FM RADIO, WEATHER, HEARD) and apps from the Apps page keep their default colors
- [ ] Power the radio off while an apply runs (a few tries): it starts with the old colors or the defaults, never a broken screen
- [ ] THEME, a font slot applied: the channel's name on the main screen is drawn in that font, in the active side's
      color, centered on the big line; both sides and the single-VFO screen
- [ ] A name that is too wide for the installed font: the big built-in font, as before
- [ ] A longer name instead of a shorter one: no pieces of the older name stay on the line
- [ ] After switching the radio off and on the font is still the one applied; a slot blanked through the monitor
      link goes back to the built-in font
- [ ] Tools page, Radio tab, Channel name font: a font file (.otf, .ttf, .woff or .woff2) drawn by itself in the
      preview, the sample line and the 64 characters at the radio's size; Upload puts it in the chosen slot and the
      slots line says its name and size
- [ ] Upload and use: the channel name on the main screen is in it at once, and THEME's FONT screen shows it in use
- [ ] The font is still there after switching the radio off and on
- [ ] Use built-in: the radio's own font is back, and the slot keeps its font
- [ ] Remove from slot: the slot says empty, and the font in use falls back to the built-in one
- [ ] Tools page, Fonts, Saved fonts, From the repository (once a .fnt file is in assets/fonts/uploadable): pick a
      font, the preview and the pixel grid show it; Upload and use puts it on the radio's screen
- [ ] After Upload or Upload and use, the font is in Saved fonts under its name, also after reloading the page; picking
      it shows it again; Forget removes it from the list and leaves the radio's slot alone
- [ ] Read from slot also puts the font in Saved fonts, under its name
- [ ] Read from slot: the preview and the pixel grid show the font that was uploaded, with its name; an empty slot
      gives a message
- [ ] Download .fnt after a read: a file is saved; opening it with the Font box shows the same font; Upload puts it in
      the other slot and it draws the same on the radio
- [ ] Edit a character (click or drag sets pixels, Shift clears them), then Upload: the radio draws the edited shape
- [ ] A file over 5 MB: refused, with the size in the message
- [ ] A font whose letters are too thin at the chosen threshold: raising the threshold or ticking Bold makes them
      readable; one whose letters do not fit 14 pixels is that font's limit, and the message says so
- [ ] A name too long for the font (a long channel name): the main screen uses the built-in font, as before
- [ ] THEME on a system of revision 1 (one from before the fonts): the colors still work, and 4 shows NEEDS A NEWER
      SYSTEM
- [ ] Tools page, Use for: Menus and settings (or Both) only offers a cell 6 to 8 high and 4 to 6 wide, with the line
      that says why; the second preview shows two menu rows in the radio's 6 x 8 cells
- [ ] THEME, 4, then 6 (MENUS): BUILT-IN and the two slots, a slot bigger than 6 x 8 shown as TOO BIG and stepped
      over, MENU applies it; 4 goes back to NAME
- [ ] A 6 x 8 font applied to the menus: every menu page, the settings, the status bar and the big frequency on the
      main screen are drawn in it at once
- [ ] The same slot used for the channel name and the menus at once: both are in it
- [ ] A font too big for the menus offered through the monitor link ('font use 2 sys'): refused with 6 x 8 at most, and
      the menus keep their font
- [ ] Use built-in with Menus and settings: the built-in font is back on every screen, and the channel name's font
      stays
- [ ] Use built-in with Both: both are back, the second write waits out the one-second gap
- [ ] An older system (no third field in 'font get'): the Use for choices for the menus are not offered

## Apps opening apps

- [ ] RELAY (`web/examples/launch.c`, built on the make page): MENU reopens it with HOP 1, FROM RELAY; EXIT goes to the radio screen
- [ ] An RF app asking RF_POWER_LOW with the channel on HIGH transmits at low power, and the channel is HIGH again after
- [ ] MEMORY 999 (`web/examples/memory.c`): MENU saves channel 999 and it shows in channel mode; MENU again removes it
- [ ] An app with APP_SHORTCUTS (RICKROLL): BUTTON MAP lists "RICKROLL PLAY"; set it on MENU HOLD, hold MENU: the app opens and transmits at once. The plain "RICKROLL" choice only opens it. Both are kept after a restart.
- [x] WATCH MODE SINGLE VFO: one side; A/B switches sides; the signal meter at the top right follows a signal; PTT, frequency entry and channel mode look right; kept after a restart.
- [x] WATCH MODE SINGLE WATCH and DUAL WATCH: as DUAL WATCH off and on before. F then 8 and a BUTTON MAP key step through the three.
- [ ] Key help (hold the flashlight key) on the main screen, the menu and some apps: a table of keys and actions; UP/DOWN scroll it, EXIT goes back. Buttons set in BUTTON MAP are listed at the top on the main screen, and at the end in the app they open.
- [ ] RADIO_TxPitch (RICKROLL, on a second radio): the melody and the second voice are heard, notes change cleanly, EXIT ends the transmission, voice PTT works normally afterwards. A DTMF key during it does not leave it silent.
- [ ] MENU, SYSTEM, AWAKE LED (under CHG SLEEP), off by default. Off: only the sleeping radio shows a LED, a red flash every 5 s. On: the green LED also flashes briefly every 5 s while the radio is awake and listening; it does not flash during a transmission or while a signal is open. The setting is still there after a restart. (Sean on one NRF radio, 2026-12-09: "that works"; which parts of this box were tried was not said.)

## Timed temporary skip

- [ ] SCAN → SKIP TIME: SESSION, 5 MIN, 10 MIN, 15 MIN; selection survives power-off
- [ ] The scan icon in the top bar is two arrows in a circle: lavender while scanning, green while stopped on a signal
- \[x\] Broadcast FM (WFM) playing: the signal bar shows the FM receiver's level in light blue (-100 empty, -20 full) and the bottom line shows the reading at the right ("FM -40"); the bar matched the reading on one NRFB (2026-12-15; strong stations read -40 and -30)
- \[x\] FM RADIO 2.1: the level meter fills on a station (2.0 left it empty: the FM receiver's level is negative); seen on one NRFB, 2026-12-15
- [ ] Broadcast FM (WFM): a weak station and a frequency with no station, to check the bottom of the range (-100)
- [ ] Personal build: memory channels in 87.5-108 MHz open in WFM and play, also going from one such channel to the next (UP/DOWN); a 2 m channel after one is on its own width (`tests/wfm_channel_emu.mjs`)
- [ ] Personal build: * (or MENU, CHANNEL, BANDWIDTH) on a memory channel is that channel's from then on: W on a broadcast channel stays W after leaving it and coming back, also from a 2 m channel; N on a 2 m channel stays N; * round to WFM again makes it WFM again. Codeplug Studio or the web CPS writing the channel puts a broadcast one back to WFM
- [ ] Personal build: WATCH MODE SCOPE VIEW on broadcast FM: the panel shows the sound as SCOPE SHOWS says (WAVE moving with it, BARS jumping with it), not the spectrum; quiet between songs shows low; on a 2 m channel the spectrum as before (tried only with a stand-in FM receiver in the emulator)
- [ ] WATCH MODE SINGLE VFO: the screen always shows side A; A/B swaps the two sides' channels (A shows the other one, the bottom line names the one now on B), each keeping its squelch, zone and mode; PTT-A sends on the channel shown, PTT-B on the one on the bottom line; switching to SINGLE VFO with B selected moves B's channel to A; both survive a power-off
- [x] While scanning: UP goes on up, DOWN turns it down; stopped on a signal, UP or DOWN goes on from it that way, and the signal stops the scan again next time round (not skipped); 0 still skips it. In VFO and in channels (confirmed on one NRFB radio, 2026-12-16)
- [ ] While scanning holds on a signal, keypad 0 skips it; keypad 1 restores every skip
- [ ] SYSTEM → BUTTON MAP → = PRESS / = DOUBLE → TEMP SKIP: each gesture skips once without stopping scan
- [ ] Each timed channel returns after its own duration, including across stop/restart and sleep
- [ ] SESSION survives scan stop/restart and clears on power-off; skips do not alter SCAN ADD or zones
- [ ] Locked keys, transmitting, menu use and an actively sweeping scanner do not skip a random channel
- [ ] A full shared pool reports SKIP LIST FULL and keeps the existing exclusions
- [ ] Scan speed with timed skips is unchanged in an on-radio comparison

- [x] Dual watch with squelch 0 on the side in use: the audio stays open and does not cut about once a second (issue 89);
      dual watch comes back when the squelch is raised
- [x] Dual watch with squelch 0 on the other side: the radio stays on the side in use, no jumping
- [x] Channels: set the squelch on one channel, scroll to others, on A and on B: each shows its own, and a channel
      never given one shows the VFO's

- [ ] MENU, SYSTEM, BRIGHTNESS: 50, 25 and 10 % dim the screen without flicker, also while the CPU is busy (SPECTRUM, scanning, Bluetooth); 100 % is as before; kept after a restart
- [-] The backlight timeout, and the power switch: the screen dims to dark over about 3/4 s from each BRIGHTNESS level, with no flash at the start or end; a key during the timeout's fade brings the light back (NRF, 2026-12-16, v1.0.25-46-ge9de230: the fade works; each level and a key during the fade not reported)
- [ ] BRIGHTNESS 50, 25 and 10 %: PB7 shows a steady PWM (no blinking) on a scope or meter; at 100 % and off PB7 is steady high/low and the PWM is disconnected
- [x] Switch the radio off, then on again while the screen is still dimming: it restarts at once instead of finishing the fade (and then powering off); a switch left off still dims and powers off as before (NRF, 2026-12-17: tried by Sean, works; also `tests/poweroff_emu.mjs` in the emulator)
- [ ] BRIGHTNESS dimmed: no whine in the speaker, receive unchanged, LAMP and LEDs as before, BACKLIGHT timeout still works
- [ ] BRIGHTNESS dimmed: still dimmed after the FM radio or Bluetooth is started, and after sleep
- [-] An app using `light->level`: the flashlight and the green LED dim at 10, 25 and 50 without flicker, 100 is full and 0 is off (lower number is dimmer, not brighter); the red LED is on or off (NRF, 2026-12-16: the flashlight and green LED dim; each level and flicker not reported)
- [ ] After the app closes, the flashlight key, the green squelch LED and the screen BRIGHTNESS work as before
- [ ] The radio stays on while an app dims the green LED (its PWM channel's other pin is the power latch, PB10)
- [ ] On the Apps and full-flash pages, follow a companion-app link in a card description or warning. It should first warn that you are leaving the site, showing the address. Continue opens it in a new tab, Cancel
      stays, and neither selects an app.

## Shorter silent FM scan checks

Matched SDK builds against upstream `216d599` used the same compiler, options and build identifier
for each target. System sizes in bytes exclude installed apps.

| Target | Upstream | This branch | Increase | Free of 311,296 B |
| --- | ---: | ---: | ---: | ---: |
| nrf | 219,684 | 219,716 | +32 | 91,580 |
| nrfb-debug | 220,356 | 220,372 | +16 | 90,924 |

All allocated static RAM sections are unchanged. Candidate scheduler/timer tests pass with ASan/UBSan
for FAST_SCAN on/off. Skip tests pass; all three radio_host variants pass with ASan/UBSan using a local
macOS adapter that changes only ELF section names in generated test copies. A related NRF fork carrying
this change was flashed and the user reported roughly seven seconds for approximately 100 memories;
that is informal, not a controlled sensitivity/scan-time comparison. Weak/fading FM and CTCSS/DCS
acquisition still need hardware validation, as does NRFB reception.

Full `make check` passed on Linux. The earlier native macOS run stopped at Clang's ELF section
error in `appdata.c`. No update/core, storage layout, channel ABI or font asset changes.

## Broadcast FM level

The FM receiver's level is negative and dBm-like on a radio (strong stations read -40 and -30 on one NRFB,
2026-12-15). Both meters now span -100 (empty) to -20 (full); a positive reading keeps the old 0-60 scale.

- [ ] Broadcast FM (WFM) on the main screen: the signal meter fills on a station, more on a strong one than a weak one, and is empty on a frequency with no station
- \[x\] FM RADIO 2.1: the level meter fills on a station (2.0 left it empty: the FM receiver's level is negative); seen on one NRFB, 2026-12-15
- [ ] FM RADIO 2.1: a weak station and a frequency with no station, to check the bottom of the range (-100)

## Scan range

- [ ] MENU, SCAN: SCAN FROM and SCAN TO read ALL. Set 144 and 148: a VFO scan stays between them, and from outside it comes in at the near end.
- [ ] SCAN FROM down to ALL (or typing 000) is the whole receive range again. Check the same over the Bluetooth link and the web Tools tab.
- [ ] A radio that had stock's 400 to 470 range reads ALL. A range of 400 to 470 cannot be set, as that pair counts as ALL.

## Pairing code stays on screen

- [ ] Pair a phone by passkey and let the phone drop the request before typing the code: the six digits stay for 30 s (issue 134). A completed pairing clears them at once.

## Larger app storage records

- [ ] Save and reload a 4076-byte record after power-off on NRF and NRFB.
- [ ] Measure 256-byte versus 4076-byte save latency while idle and receiving.
- [ ] Check audio continuity, keypad response and Bluetooth during a large save.
- [ ] Check the previous full record survives an interrupted replacement.
- [ ] Open an existing app using revision 1 storage and confirm its saved settings.

## Tones while transmitting (issue 96)

The sound heard locally now comes from the MCU's DAC, as the key beeps do, and the tone mode no longer restarts the
transmitter. Try with a second radio listening. Emulator: `node tests/tone_emu.mjs`. Tried on one NRF radio by Sean (2026-12-17, v1.0.25-74, PR 120 on main): the roger, the DTMF sidetone and PTT ID on a channel work; what a second radio heard was not reported, so those boxes are partly ticked.

- [-] ROGER ON: at PTT release the second radio hears 1000 Hz then 850 Hz (100 ms each), and this radio plays the same beep, with no pop alone
- [ ] ROGER ON with TAIL ELIM ON: the roger is heard first, then the squelch tail; a CTCSS receiver does not hear a squelch burst
- [-] PTT ID BOTH (menu, on a channel whose own PTT-ID is OFF): the up code after PTT and the down code at release; the second radio decodes both
- [ ] SIDETONE ID: the PTT-ID codes are heard on this radio, with no click between codes; SIDETONE OFF: silent here, still sent
- [-] SIDETONE KEYS: a digit held while transmitting is heard here and decoded on the second radio; = held sends 1750 Hz
- [ ] PTT pressed again during the roger or the down code: the new transmission starts cleanly
- [ ] With the FM radio playing (it has the DAC), the tones still go out; heard locally through the radio chip as before

## Update window (web pages)

- [ ] Apps page, Update all (or one app): a window in the middle of the page says what it is doing (building, press MENU, sending), shows a bar with a percentage, and says not to leave the page; it cannot be closed with Esc until the work ends, then it has a Close button
- [ ] Build and flash page, Flash: the same window appears during the cable flash, the bar and the percentage move, and it ends with the result
- [ ] Tools, CPS, Write to radio (after the confirmation): the window appears while the channels are written and ends with the "Written" line
- [ ] Power-on picture, Upload picture / No picture: the window appears while it is written; Read from radio does not show it
- [ ] Every progress bar on the pages is thicker and has its percentage beside it (also on a phone)

## BT_Raw advertising address (gBtRaw.addr, PR 125)

An app's connectable advert can use a static random address (`addr` = 1) or the controller's public address (`addr` = 2) instead of the rotating private one, for centrals that drop private addresses.

- [-] A BT_Raw app (APRS KISS 1.91) with `addr` = 2 is found by a Garmin MARQ Aviator Gen 2 (Connect IQ 6.0.4), which connects and runs KISS over BLE (NRF, SA0RUN, per the pull request; not tried by the maintainer)
- [ ] `addr` = 1 (static random): the same app is found by a phone (nRF Connect) and by the watch, and its address differs from the serial link's
- [ ] `addr` = 0 (default): as before, BITCHAT beside the remote still connects, and the advert is still not found by the Garmin watch

## First key on a dark screen (personal build)

`node tests/darkkey_emu.mjs` checks this in the emulator. None of it has been tried on a radio.

- [ ] BACKLIGHT 5S, the screen dark: a number key, UP, DOWN, MENU, EXIT, A/B, V/M, `*`, `#`, `=` and the flashlight key
      each light the screen and do nothing else (no digit typed, no step, no menu, no flashlight). The same key pressed
      again acts
- [ ] Dark, a key held: MENU held does not open its BUTTON MAP action, `#` held does not scan, `*` held does not lock,
      `=` held does not open the squelch, UP held does not step. After it is let go the keys work
- [ ] Dark, `=` twice quickly: the second `=` is a single press (SCAN), not `=` DOUBLE. Dark, `#` then 0: FM RADIO does
      not open
- [ ] Dark, PTT: it transmits at the first press, and the screen is lit
- [ ] BACKLIGHT 5S, PTT held more than 5 s (the screen goes dark while transmitting), then a digit, `*` or `#` with PTT
      still held: its DTMF tone is sent at the first press. The same with `=`: the 1750 Hz burst
- [ ] After a transmission longer than the BACKLIGHT time the screen is dark: the first key only lights it
- [ ] AUTO LOCK on, BACKLIGHT 5S: a key 12 s after the last one lights the screen, and a key 5 s after that acts. The
      keys do not lock between the two
- [ ] BACKLIGHT 5S, a scan moving for more than 5 s (dark): the first key lights the screen and the scan goes on, the
      second stops it. With the screen lit, one key stops it
- [ ] A lit screen: every key acts at the first press. A key pressed while the backlight dims out acts too
- [ ] BEEP on: no key beep for the press that only lights the screen
- [ ] BACKLIGHT ALWAYS: no key is ever lost, except asleep. In the last 10 s before the sleep (the blinking) a key
      stops the sleep and acts
- [ ] BACKLIGHT 5S, SLEEP 1 MIN, in the sleep warning's blinking (the screen was dark before it): a key stops the
      sleep, lights the screen and does nothing else, whether it is pressed in a blink or between two
- [ ] In the sleep warning, SLEEP set to OFF from the PC (or a change being saved): the blinking stops and the
      backlight is as it was before it, steadily on or off, not as the last blink left it
- [ ] Asleep: a key wakes the radio and does nothing else, as before
- [ ] LIGHT ON RX off, a station heard on the dark screen: the first key lights it only. LIGHT ON RX ON: the station
      lights the screen and the first key acts
- [ ] Keys locked, dark: the first key lights the screen with no LOCKED: HOLD * note, the next shows it. `*` held on
      the dark screen does not unlock
- [ ] FM RADIO open, dark: UP, a number, MENU and EXIT light the screen and the station, the page and the app stay as
      they were. EXIT again closes it
- [ ] An app that keeps the backlight on itself past the BACKLIGHT time: its keys act at the first press
      (`node tests/lights_emu.mjs`)
- [ ] An app that reads the keys itself (KEYS from the Make page, a game): it sees neither the press nor the let-go of
      the key that lit the screen
- [ ] The remote (web page) with the radio's screen dark: a key clicked there acts at once
- [ ] The volume knob is as before, lit or dark

## BACKLIGHT times

- [ ] MENU -> BACKLIGHT offers ALWAYS, 5S to 20S as before, then 30S, 1M, 2M and 5M; each keeps the screen lit that long after the last key or signal
- [ ] A longer time is kept over power-off; CHIRP shows it as Always On and leaves it as it is unless it is changed there; the web CPS shows it by name

## Both sides (dual view)

- [ ] A/B and a PTT of the hidden side switch the screen without it going blank first (one side and two); nothing of the other side is left anywhere
- [ ] The selected side's panel has a faint blue background, a blue A/B badge and white text; A/B moves it and leaves nothing behind; readable in sunlight
- [ ] The main screen's top bar is in THEME's bar color as it is (a blue picked there shows as that blue, on app screens too) with the radio's name first at the left (MENU -> SYSTEM -> RADIO NAME) and F, DW and the icons together at the right; with many of them on the name is cut at a whole word, never the icons; F blinking with a message and Bluetooth does not make the name flicker; app screens keep their own bar
- [ ] The scan icon is lavender while scanning and green while the scan has stopped on a signal
- [ ] Squelch 0 (always open) shows its SQ tag in yellow on the selected side
- [ ] One side too: the number tag in the header ("005", "VFO"), the zone after it; a receive-only channel has the red TX tag as on two sides
- [ ] The channel number in its own tag ("005", "VFO"), then the frequency (name shown large), the name (frequency shown large) or the zone; broadcast FM shows the station name without a tag
- [ ] While a signal is heard, the bottom line shows its side, the time and the strength ("A 0:42 S9+10 -79") for the whole reception; notices and DTMF still take its place
- [ ] ID on a side that will send a PTT-ID; with a long tone the tags squeeze (squelch as its digit)
- [ ] SKIP on a channel out of the scan list, where the tag row has room
- [ ] Every name is large: up to 10 characters as it is, longer ones without their spaces from the left ("FAMILYCH 1"), then cut; stepping through channels leaves nothing at either end

## WATCH MODE SINGLE VFO, the full-screen view

- [ ] A named channel: CH-nnn by the badge, the name large (three times up to 7 letters, twice up to 10, two lines beyond)
- [ ] VFO: "146.52" large and "000" small after it, a receive-only frequency too (its TX row's name in red and empty, no icon on the big line)
- [ ] RX and TX rows with their tones, STEP, and OFS with a repeater shift; a split tone shows the two tones in their rows
- [ ] The signal bar (under the name; no small meter in the header) and S-units / dBm follow a signal; TX HIGH or TX LOW while sending
- [ ] Nothing heard: the noise floor as a gray number at the bottom line's right ("-121"), steady rather than jumping; it rises with nearby interference (the bar itself is empty then, see "Signal bar: empty while idle")
- [ ] SKIP on a channel taken out of the scan list (SCAN ADD off), gone within a second of turning it back on
- [ ] ID when a PTT-ID will be sent (menu PTT ID or the channel's), not on a receive-only channel
- [ ] No "SAVED" after key presses (settings still kept after a restart); a failed save still shows SAVE FAIL
- [ ] The bottom line shows the other side in gray ("B CH-003 PMR3"); the TX timer, DTMF and notices still take its place
- [ ] Frequency entry, A/B and a name in an installed font look right; nothing is left behind when the view changes

## WATCH MODE SCOPE VIEW (in place of SINGLE WATCH)

Personal build (local branch personal/scope-view). Screen previews (`tests/ui_preview.py`, scope_*) and the emulator
(`tests/scope_emu.mjs`). On a radio (NRFB, 2026-12-20) a modest repeater did not open the squelch in SCOPE VIEW until
MONITOR was held; the sweep's timing was changed for that and has not been on a radio since.

- [ ] F then 8 (or a BUTTON MAP key set to WATCH MODE) steps SCOPE VIEW, SINGLE VFO, DUAL WATCH; SCOPE VIEW is kept after a restart
- [ ] SCOPE VIEW: side A as on SINGLE VFO; under the tags a line ("TX 146.07000" on a repeater, else "STEP 12.5K") and the panel; A/B exchanges the sides' channels as on SINGLE VFO
- [x] Which BK4819 level follows the received voice: REG_6F moved with it, REG_64 did not (one NRFB radio, 2026-12-17, with a test line since removed)
- [ ] SINGLE VFO and SCOPE VIEW: no speaker icon at the top right; idle, how long ago something was heard as before; empty while receiving or sending
- [ ] MENU's first page has DISPLAY/SOUND before SYSTEM (BEEP and END BEEP moved there too): BACKLIGHT, BRIGHTNESS, SHOW A, SHOW B, BATTERY, SCOPE SHOWS, BEEP, END BEEP; EXIT goes back to the first page on its row; numbers typed in the menu still reach every item
- [ ] SCOPE SHOWS WAVE (MENU -> DISPLAY/SOUND): while a station is heard the voice goes by from right to left (REG_6F), flat in its pauses
- [ ] SCOPE SHOWS BARS: the same level as bars that jump in place, tallest in the middle, falling back in the pauses
- [ ] WAVE while sending: the bars follow your voice (the microphone's level, REG_64)
- [ ] SCOPE VIEW's spectrum (whatever SCOPE SHOWS says): about a second after the channel goes quiet, bars build up over about a second; a known nearby station stands up in yellow, the frequency's own column in blue; the span is at the right ("525K" at 12.5K)
- [ ] SPECTRUM: a sweep about every 1.3 s, a third of the columns across the whole width each 0.45 s (2026-12-20; before, a sweep every half second in 8-column pieces); the peak dots fall smoothly between; the height follows the strongest lately (a weak station nearby stands up, the noise stays low); a station that stands out shows as "PK 146.57000 S7" in yellow in the STEP row's place, STEP back when it goes
- [ ] SPECTRUM and the scan map: the floor row stays put (it bobbed a pixel as the quietest column changed); it moves only when the noise moves 2 dB (spectrum) or 3 dB (map)
- [ ] SPECTRUM: your own frequency (the middle) is a dotted blue line up to the top, its level solid
- [ ] The tone on the VFO (FREQ COPY, then 0 while it says SEEKING; TONE SCAN's menu row and F then * are gone): the same screen with 1 FREQ done (the VFO's frequency large); with no signal WAITING FOR A SIGNAL; a station with a tone: LISTENING and SEEK..., then the tone large in yellow, 2 TONE green, 3 SAVE blue, NOW RX .. TX .. under it, and a short beep; nothing is saved until MENU
- [ ] The tone on the VFO: MENU saves the tone by TONE SAVE (RX+TX, RX, TX) and goes to the main screen; UP/DOWN look again; EXIT leaves with the RX and TX tones as they were (before, a key left the RX tone cleared)
- [ ] The tone on the VFO: found on a second signal after the first one ended (before, the radio's TONE SEEN look turned the chip's scan off between signals); the same with TONE SEEN OFF
- [ ] The tone on the VFO with DCS (normal and inverted) and a CTCSS repeater; PTT during it ends it with the tones as they were
- [ ] SPECTRUM: a gray dot over each column where it was highest lately, falling about a pixel every half second; a short call nearby stays shown for a few seconds
- [ ] SPECTRUM keeps going after 10 s idle with BAT SAVE on (battery save waits while the spectrum is shown); the noise floor shows as a low uneven line
- [ ] SPECTRUM: a call on the channel is still heard from its start, CTCSS and DCS channels too (the sweep stops for any carrier); key beeps are not cut short
- [ ] SCOPE VIEW, a modest repeater with no receive tone (channel 005, 443.375 MHz, on the radio that showed it): it opens by itself on 10 transmissions of 10, with no MONITOR, also at SQUELCH 1; no slower to open than SINGLE VFO by ear (before 2026-12-20 only MONITOR opened it: the sweep left the frequency every 100 ms and set the receiver up again each time. Now 400 ms untouched between bursts, and no burst while the frequency's own level is 3 dB over what it has been, for up to 1 s; `tests/scope_emu.mjs` with the emulator's `SQDELAY`)
- [ ] SCOPE VIEW on an NRFB radio, a quiet frequency, the spectrum sweeping for a minute: no RX RELOCKED note on the bottom line (the tick after a burst is as long as the burst, and its catch-up steps read the lock bit too soon after the calibration; since 2026-12-20 that tick's length is not counted, by the lock watch or as time listened. Not shown by the emulator: a burst takes no time on its clock)
- [ ] SCOPE VIEW: a strong signal (weather) still opens at once; a channel with a CTCSS or DCS receive tone opens as on SINGLE VFO; an AM airband channel and a USB one open as before (these still take the whole receive set-up after a burst)
- [ ] SCOPE VIEW with a steady carrier on the frequency that is under the squelch's level: the spectrum stops for about a second once, then sweeps as before; in a noisy place (BLUETOOTH on, a charger near) it keeps sweeping, with no long stops
- [ ] SCOPE VIEW: keys and PTT feel no slower (a burst is about 50 ms now, it was about 30); no RX UNLOCKED or RX RELOCKED note comes and goes while the spectrum runs
- [ ] SCOPE VIEW: the RX row (frequency and tone) over the STEP row ("OFS -0.600" at its right on a repeater) as SINGLE VFO has them, no WAVE/BARS/SCAN/span text, the panel under them lower than before
- [ ] SCOPE VIEW while scanning (VFO and channels): the panel shows the levels the scan read across the scan, where it is at the right edge as a blue line as wide as the others, solid to the top and bright up to its level, with a small white arrow under it (one row clear of the bars, its base in the line under the panel), what it read before trailing off to the left; on a stop WAVE and BARS show the voice; the scan is no slower than in SINGLE VFO
- [ ] SCOPE VIEW scanning down (DOWN, or a channel scan started downward): where the scan is stays at the right edge and what it read just before is next to it, as scanning up (before, the picture ran the wrong way)
- [ ] SPECTRUM: your own frequency (the middle) is a blue line as wide as the others, solid half-bright to the top, its level bright (no dots), with a small white arrow under it, one row clear of the bars
- [ ] While scanning (VFO or channels, one side or two): a SCAN tag at the right of the selected side's header, lavender, green while stopped on a signal; no scan icon in the top bar
- [ ] One side shown (SINGLE VFO, SCOPE VIEW): the bottom line names the other side as its panel header does: its badge and its number tag (003, or VFO), then its channel's name or its frequency (before: B CH-003); A selected shows the B badge, B selected the A badge; the noise floor still at the right
- [ ] Two sides, a signal on one: the bottom line starts with that side's badge in green, then the time and the signal (before: the letter)
- [ ] SCOPE VIEW with a BACKLIGHT time: once the light goes off the spectrum stops and battery save runs as on SINGLE VFO; a key lights it and the spectrum comes back within a second
- [ ] SCOPE VIEW: the header shows the channel number, then TX and the transmit frequency (a repeater's input, 146.07000 for 146.67000 -600); the time since heard (12M) still fits at the right; while scanning the trailing zeros go to make room for SCAN (TX 146.070); RX ONLY or broadcast FM: TX in red, no frequency
- [ ] SCOPE VIEW is always automatic: the spectrum while quiet, the WAVE or BARS (SCOPE SHOWS, only these two now) while heard or sending and 0.5 s after (the spectrum back with its last picture); a radio saved with BARS keeps BARS, any other old choice becomes WAVE

## FREQ COPY built in, as stock (TONE SCAN is its 0 now)

Personal build. `node tests/fcopy_emu.mjs` (the built image, the counter from the emulator's COUNT line) and
`node tests/tscan_emu.mjs`; not yet on a radio. The FREQ COPY app can be deleted from the radio: F then 4 opens the
built-in one.

- [ ] F then 4, or MENU -> SCAN -> FREQ COPY (where TONE SCAN was): SEEKING with a bar sweeping to and fro, a bright head and a fading tail, about 0.8 s a pass; the VFO's band in the tag (UHF, VHF or 350); # or A/B steps the band and starts again (# is not F here)
- [ ] A radio keyed up close on that band: the frequency large within about a second, on its channel (146.52000, 462.56250), a short beep, then the tone (or NONE after 2 s of signal), and its audio heard while it is keyed
- [ ] A radio on the other band is not found until # picks its band (as stock)
- [ ] The frequency agrees with the other radio's on a radio whose CALIB trim is not 8 (compare with stock's copy)
- [ ] MENU: SAVE TO the VFO (VFO mode) or the first empty channel (channel mode); UP/DOWN or three digits pick; a channel in use shows IN USE and NOW and its name, MENU asks REPLACE IT?, MENU again saves
- [ ] Saved to the VFO with dual watch on: after EXIT side A shows the copied frequency and tone (it is not put back)
- [ ] UP/DOWN or * copies again; EXIT steps back, then leaves with the VFO as it was; PTT during it ends it
- [ ] BUTTON MAP on a radio whose keys were never set (after a settings reset): = PRESS SCAN, = DOUBLE FREQ COPY, = HOLD MONITOR, LAMP PRESS LAMP, A/B HOLD WATCH MODE, V/M HOLD NONE, MENU HOLD HEARD; a radio with keys saved keeps its own
- [ ] BUTTON MAP's list has no ZONE + (2026-12-18); a key that was saved with it shows NONE and does nothing; ZONES+ can be put on any key as an app
- [ ] BUTTON MAP lists FREQ COPY; a key set to it opens the built-in FREQ COPY (EXIT back to the main screen); a key that had the old FREQ COPY app keeps the app
- [ ] While SEEKING, 0 goes to the tone on the VFO (keys 0 UP CLOSE, EXIT BACK); 0 there comes back to SEEKING; EXIT from either leaves FREQ COPY; F then * does nothing

## ROGER sounds (personal build)

- [ ] MENU -> ROGER: OFF, STOCK, CHIRP 1, CHIRP 2; STOCK is the 1000 then 850 Hz as before
- [ ] CHIRP 1 (three short 1760 Hz bursts) and CHIRP 2 (911 and 1800 Hz in turn, five notes) heard on another radio at the end of a transmission, and locally; whether either sounds like the Nextel chirp, and whether the 30 ms bursts come through or need to be longer
- [ ] With TAIL TONE (STE) on, the tail tone still follows the chirp; the transmission does not end before the chirp does

## 8.33 kHz airband step

PC tests (`tests/radio_host.py`) and the screen preview only; not yet on a radio.

- [ ] VFO on 118.000 in AM, MENU -> STEP shows 8.33K as its first choice there (2.50K elsewhere); with it, UP goes 118.005, 118.010, 118.015, 118.030 and DOWN back, with the RX row and the bottom line showing the same names
- [ ] Typing 1 1 8 0 1 0 tunes 118.010 and a known 8.33 kHz ATC frequency is heard as well as on another airband radio
- [ ] A VFO scan on 118-137 MHz with step 8.33K stops on an active 8.33 kHz channel and shows its name
- [ ] A channel saved on 8.33K keeps the step after a restart; stock and CHIRP see step 2.5 kHz there (as stock wrote on airband)

## Priority channel, reply side, end beep, tone seen

`tests/prio_emu.mjs` (priority and reply side in the emulator), `tests/radio_host.py` (tone seen) and the screen
preview; not yet on a radio.

- [ ] MENU -> SCAN -> PRIORITY on a channel, the radio on another: a signal on the priority channel is heard within about a second, shown on the selected side (its number and name), bottom line "P 0:05" ("PRI 0:05" on one side); two seconds after it ends the side is back as it was
- [ ] While a signal is heard elsewhere, the priority channel is still checked every 3 s: say how the short gap in that audio sounds
- [ ] PTT-A while the priority channel is shown sends on it; afterwards the radio stays there 2 s, then goes back
- [ ] PRIORITY OFF: no more gaps; the setting is kept after a restart
- [ ] REPLY SIDE 5S with dual watch: after a signal on B, PTT-A sends on B within 5 s, on A after; UNTIL KEY: on B until any key is pressed; PTT-B always on B
- [ ] END BEEP ON: a short beep here when a signal ends (not for a burst under half a second, not while scanning); a second radio hears nothing of it
- [ ] END BEEP BEEP, TWO-TONE (high then low) and CHIRP (a quick rise) each sound as named; a new signal cuts it short; the choice is kept over power-off
- [ ] TONE SEEN: a repeater or radio sending CTCSS (and one sending DCS), received on a VFO with no RX tone: its tone shows in green in the RX row (one side) or as a green tag (two sides) within about half a second; it does not cut or pop the audio; a channel with an RX tone still opens on it as before

## Menu: more rows

The screen preview (`tests/ui_preview.py`) and the emulator tests; not yet on a radio.

- [ ] A section of settings shows eight rows, the value under them large; a name being typed shows its cursor under the letter
- [ ] The first page and APPS show nine rows and nothing under them; ABOUT has the version at its right, each app its version
- [ ] Deleting an app: DELETE? and MENU YES EXIT NO under the list, then back to the list of nine
- [ ] CHANNELS and FREQ LIST (apps that draw with the menu screen) look as before: seven rows, the frequency under them

## Menu sections and values on each row (personal build)

The emulator (every page photographed, `keys_emu`, `text_emu`, `chset_emu`, `zones_emu`); not yet on a radio.

- [ ] The first page: CHANNEL, RADIO, SCAN, TRANSMIT, APPS, BLUETOOTH, DISPLAY/SOUND, POWER, SYSTEM, ABOUT, each with its numbers at the right; under them what the selected one holds (FREQ, TONES, POWER), for APPS and BLUETOOTH how many apps; the list scrolls to ABOUT
- [ ] CHANNEL in order: FREQUENCY, CH NAME, MODULATION, BANDWIDTH, STEP, SQUELCH, RX TONE, TX TONE, SHIFT, OFFSET, TX POWER, SCAN ADD, CH ZONES, SAVE CH, DEL CH
- [ ] RADIO: A/B, MEMORY, WATCH MODE (SINGLE, SCOPE or DUAL at the right), ZONE, PRIORITY, REPLY SIDE, TONE SEEN. SCAN: SCAN, SCAN MODE, SKIP TIME, FREQ COPY, TONE SAVE
- [ ] TRANSMIT has MIC GAIN and MIC METER under BUSY LOCK; DISPLAY/SOUND has AWAKE LED; POWER: BAT SAVE, SLEEP, CHG SLEEP, SLEEP NOW; SYSTEM: RADIO NAME, AUTO LOCK, LOCK PTT, MENU EXIT, BUTTON MAP, TASK MANAGER, and the hidden items after them when switched on with = held
- [ ] Every setting shows its value in gray at the right of its row; the frequency as 145.520; one too long for the row (a 12-letter RADIO NAME) shows only under the rule. Actions (SCAN, FREQ COPY, SAVE CH, DEL CH, SLEEP NOW, BUTTON MAP, TASK MANAGER) show none
- [ ] Changing a value: the row's value goes while it is changed (it is under the rule), and comes back with the new one after MENU or EXIT; no flicker when moving up and down
- [ ] A number typed in the menu still goes to its item, and BUTTON MAP's EXIT goes back to SYSTEM on its row

## Signal bar: empty while idle (personal build, 2026-12-20)

In SINGLE VFO, its large-name view and SCOPE VIEW the bar showed the noise floor in gray while nothing was received, 5
or 6 segments on a quiet band. It is empty now, as the factory firmware's.

- [ ] SINGLE VFO, squelch closed on a quiet channel: every segment of the bar is unlit; the same in SCOPE VIEW and on a VFO
- [ ] A station comes in: the bar shows its level in color with the white peak segment; when it ends the bar is empty again within a moment, with no gray segments left
- [ ] MONITOR held on an empty channel: the bar shows the noise level; let go, it is empty
- [ ] The gray number at the bottom line's right ("-121") is still there while idle
- [ ] DUAL WATCH: as before, no bar on an idle side

## Signal bar: its label (personal build, 2026-12-20)

SINGLE VFO, its large-name view and SCOPE VIEW name what the bar shows, in gray at its left. The bar is 33 segments
from x 29 (42 from x 2 before). DUAL WATCH has no label: its bar is 3 rows high between the big line and the tags,
and the header's S reading, RX or TX already says what it is.

- [ ] Idle and receiving: RSSI, level with the RX and TX rows' names at the left edge, a small gap before the bar; the bar still ends at the screen's right edge
- [ ] PTT with MIC METER on: the label changes to MIC and the bar follows the voice; let go, RSSI again with nothing left of the other word
- [ ] PTT with MIC METER off: TX and the bar all red
- [ ] A broadcast FM frequency playing in the VFO: FM, and the bar in FM's colors
- [ ] MONITOR held: RSSI, the bar at the noise level
- [ ] A/B, a channel step and a theme from an app: the label is redrawn with the rest, in the theme's gray
- [ ] The colors still cut at S9 (yellow) and S9+20 (red) on the shorter bar: a signal the bottom line reads as S9 lights the first yellow segment

## LIGHT ON RX (personal build, 2026-12-20)

MENU, DISPLAY/SOUND, LIGHT ON RX (under BRIGHTNESS): ON (the default, as the factory firmware: a reception lights the
screen and the keys and wakes a sleeping radio) or LIGHT ON RX off (a screen that is dark when the reception starts stays
dark until a key or PTT; the sound and the green LED are as always). In the emulator: `node tests/rxlight_emu.mjs`.

- [ ] ON, BACKLIGHT 5S: the screen goes dark, a station comes in: the screen and the keys light, as before
- [ ] LIGHT ON RX off, BACKLIGHT 5S, the screen dark: a station comes in: it is heard at once at full volume, the green LED is on, the screen and the keys stay dark for the whole reception and after it
- [ ] LIGHT ON RX off: a key during that reception lights the screen, and it then stays lit until 5 s after the station ends; the key also does its job
- [ ] LIGHT ON RX off: the screen is lit when the station comes in: it stays lit through the reception, however long, and goes dark 5 s after it
- [ ] LIGHT ON RX off, the radio asleep (SLEEP 1 MIN, or SLEEP NOW): a station comes in: heard, the green LED on in place of the red flash, the screen stays off. Its first syllable may be cut as before (the receiver's listen windows)
- [ ] After it the red flash comes back, the screen is still off, and an answer within 15 s is heard from its start (the receiver stays on that long); then battery save as before
- [ ] A key during or after that reception wakes the radio as always: the screen is whole and shows the present state, and that key does nothing else
- [ ] PTT in the dark (backlight timed out, or asleep): the screen lights and the radio sends, as before
- [ ] LIGHT ON RX off with END BEEP on: the beep is heard after a reception in the dark, asleep too
- [ ] LIGHT ON RX off, the last 10 s before the sleep (the backlight blinks): a station comes in: the screen stays lit if it was lit before the blinking, and goes dark if the backlight had already timed out
- [ ] LIGHT ON RX off with DUAL WATCH, a PRIORITY CH and a scan that stops on a station: the same rule, dark stays dark and lit stays lit
- [ ] LIGHT ON RX off, asleep with FM RADIO playing and CALL BREAK-IN ALL APPS: a call is heard with the screen off, and FM RADIO plays again 5 s after it, the screen still off
- [ ] An app's news (BITCHAT, TEXT), the timer's end, the charger and a call code that opens an app (DTMF) still light and wake the screen with LIGHT ON RX off
- [ ] The setting is still there after a restart; SCOPE SHOWS, CALL BREAK-IN, WATCH MODE and END BEEP's sound are unchanged by it (one stored byte)
- [ ] The row reads LIGHT ON RX with ON or LIGHT ON RX off large under the list

## Keys while a station is heard (personal build, 2026-12-20)

Reported on a radio: in the menu, the reception cut out at every UP or DOWN, with BEEP OFF too. No key asks for that.
A key makes one slow tick (the screen is drawn), and the receiver's 10 ms steps owed for it ran back to back on one
reading of the chip: one closed squelch bit counted as 30 ms of quiet (audio muted) or as 150 ms (squelch closed), and
on NRFB two low lock bits as a failed lock (a new calibration). Now only the last owed step reads the chip. The cause
is from the code and `tests/radio_host.py`; it has not been confirmed on a radio.

What the change does not cover. The old mute needed the level under the squelch's open level as well as the closed
bit, so it explains a cut on a weak or middling station; on a strong one the old code could cut only after a tick of
150 ms or more. A cut at nearly every press on a strong station means the chip reads closed or weak around every
redraw, and why it would is not known (the reading comes right after the screen's SPI burst). If the squelch bit stays
closed with the level low for 30 ms after a redraw, the audio is still muted. So the first check below is the one that
tells the two apart, and it comes before anything else is said about the fix.

- [ ] First, dual watch OFF and no PRIORITY CH, BEEP OFF, a station heard, in the menu: hold MONITOR (or set squelch 0) and press UP and DOWN. Write down which it is:
  - it still gaps with MONITOR held: the squelch counts are not the cause (nothing mutes on them then). Say so; the screen's own noise, the amp or the supply is the next thing to look at
  - clean with MONITOR held and clean without: the change did it
  - clean with MONITOR held, still gaps without: the chip reads closed for longer than one reading after a redraw. Note how strong the station is (the bar), then read the squelch bit and the RSSI right after a menu draw in the debug build (`ENABLE_DEBUGGING=1`). A likely next step is not counting the first reading after a tick longer than about 30 ms, as 39c4b1b does for the spectrum's burst
- [ ] A station heard (a weak or middling one, and a strong one), BEEP OFF: MENU, then UP and DOWN through the rows, into a page and out, EXIT: the audio has no gaps and the green LED stays on
- [ ] The same with BEEP ON: the beep is heard over the station and the station is not cut
- [ ] The same on VHF and on UHF near 444 MHz
- [ ] Dual watch on and the station on the other side, or a station held on the PRIORITY CH: a key (MENU, a digit, UP, DOWN, the lamp key, a key in an ordinary app) leaves it and goes back to the active side, as before. This is meant (keys act on the active side) and is not this fault. After MENU it stays gone for the whole menu visit: dual watch and the priority channel do not look from the menu. Keys in SNAKE, TIMER, HAM REF and the quiet apps keep the call
- [ ] After leaving the menu the bottom line shows no RX RELOCKED that was not there before (NRFB)
- [ ] A station heard, then the help page, ABOUT, an app opened and left, a setting changed and saved: no gap either
- [ ] UP or DOWN on the main screen still changes the frequency at once (that one is meant to leave the station)
- [ ] Nothing received: key beeps, the error beep (a wrong key, 400 Hz), TIMER's beep and END BEEP sound as before and are as long as before

Second report on a radio, same day: switching views (WATCH MODE: SCOPE VIEW, SINGLE VFO, DUAL WATCH) while a station
is heard clicks it out for a split second. That one a key did ask for: every step of a menu row ended in a full
receiver set-up (the chip's receive off and on with a new calibration, the squelch counted from nothing, the amp and
the green LED off until three open readings, about 30 ms). WATCH MODE does not change what is received, and neither do
the tuning step, the transmit tone, shift, offset and power, SCAN MODE, TONE SAVE and PRIORITY CH. Those
rows now leave the receiver alone; so do F 6 (which set it up twice), F 1, a squelch key at 0 or 9, and WATCH MODE to
one side with B selected (A gets what the receiver is tuned to already). In the emulator:
`node tests/viewkeep_emu.mjs`. Not tried on a radio.

- [ ] A station heard on the selected side, BEEP OFF: F then 8 three times (SINGLE VFO, DUAL WATCH, SCOPE VIEW): no click, no gap, the green LED stays on. The same from the WATCH MODE row in the menu, UP and DOWN through its three values
- [ ] The same with a tone squelch channel (CTCSS or DCS): the station is not dropped for the tone's 30 ms either
- [ ] DUAL WATCH with B selected and the station on B, F then 8: SCOPE VIEW shows B's channel as A and the station is heard through it
- [ ] If a click is still there at a view switch, hold MONITOR and switch again: still there means it is not the receiver (the whole screen is drawn at a view switch, the longest SPI burst there is); say so
- [ ] A station heard: F 6 (POWER HIGH / LOW), F 1 (STEP), a side button set to POWER, F UP at squelch 9 and F DOWN at squelch 0, and in the menu TX TONE, SHIFT, OFFSET (UP, DOWN and typed), TX POWER, STEP, SCAN MODE, PRIORITY CH: no gap
- [ ] These still take effect at once, with nothing received: TX POWER and F 6 (the next transmission has the new power), TX TONE, SHIFT and OFFSET (the next transmission is on the new frequency with the new tone), STEP (UP and DOWN move by it)
- [ ] These still set the receiver up, and a station heard is cut for a moment as before: SQUELCH, BANDWIDTH and W/N, MODULATION, RX TONE, VOLUME, FREQUENCY, MEMORY (VFO/MR), A/B, a ZONE that moves to another channel
- [ ] Letting go of MONITOR (or F 9 off) with a station heard still mutes it for about 30 ms, until the squelch has counted it open again. Known, not changed
- [ ] DUAL WATCH switched on with a station heard on the selected side: the other side is not looked at until the station ends, then both sides are watched; PRIORITY CH set in the menu is looked at from the main screen as before
- [ ] From a computer (the settings page): WATCH MODE, STEP, TX TONE and OFFSET set while a station is heard do not cut it, and are in effect
- [ ] A station ends: the squelch tail is still cut short, and the squelch still closes as quickly as before
- [ ] A CTCSS or DCS channel: opens and closes as before; keys in the menu during a call do not drop it
- [ ] FM RADIO playing, a call breaks in (CALL BREAK-IN ALL APPS), keys pressed during the call with BEEP ON: no key beep and no gap; with nothing received the key beep is there as before
- [ ] Roger beep, RPT TAIL's mute and the time-out beep are as long as before

## CALL BREAK-IN (personal build; named APP CALLS until 2026-12-20)

MENU, RADIO, CALL BREAK-IN: ALL APPS (as before: a call on a channel takes the receiver from an open app until it
ends), NOT FM APP (the FM RADIO app plays on, other apps still give way), NEVER (no app gives way). They were ALL,
NOT FM and OFF; what is stored and what each does are the same. It is only about open apps: on the main screen and
in the menu a channel is heard whatever it says. Emulator: `node tests/call_emu.mjs`.

- [ ] NOT FM APP: FM RADIO keeps playing while channel A receives; SPECTRUM or SDR still give way to the call
- [ ] NEVER: no app gives way; ALL APPS: as before
- [ ] The choice is kept over power-off, and a radio that had NOT FM or OFF shows NOT FM APP or NEVER
- [ ] The row reads CALL BREAK-IN whole in the RADIO page; its choice shows large under the list when the row is selected (not at the row's right: the name leaves no room, as WATCH MODE's)

## FM RADIO look, views and RDS (personal build)

Panels and tags as on the main screen. FM RADIO's panel shows SCOPE SHOWS' choice (BARS or WAVE, the main screen's
own, fed with the FM sound); A/B shows the RDS page and back. The station name changes only as a whole word, so a station that sends the song a word at a time
in the name shows one word after another. PC: `python tests/ui_preview.py` (`build/ui/app_fm*.png`, `app_rds.png`),
`python tests/rds_host.py --dynamic-ps`.

- [ ] The panel follows SCOPE SHOWS (BARS or WAVE); A/B shows the RDS page and back
- [ ] BARS and WAVE move with the sound as they do on the main screen, loud or quiet station alike
- [ ] A station that scrolls the song in its name shows whole words, never two mixed
- [ ] A station with radio text shows it under the name, and on the RDS page
- [ ] The bottom line: = SEEK and A/B RDS; no volume keys or tag, the knob sets it
- [ ] RDS fills in on the FM view with BARS or WAVE moving, as fast as on the RDS page; tags do not flash

## Programming's buffer in the scratch RAM (personal build)

CHIRP's 4 KB sector buffer, also used for the power-on picture and the fonts from the web page, is now borrowed from the
16 KB scratch RAM instead of being kept all the time. An app that has the scratch RAM (SDR, SUBGHZ, AES TEXT, NEARBY) is
closed first. About 4 KB of RAM is free again.

- [ ] CHIRP: download, change a channel, upload; the channel is right after a restart
- [ ] CHIRP with SDR open: SDR closes when CHIRP connects, the upload works, SDR opens again afterwards
- [ ] A power-on picture and a font sent from the web page arrive whole
- [ ] FM RADIO: A/B to the RDS page and back draws each screen whole, with nothing left over from the other
- [ ] FM RADIO on a weak station: the type tag (COUNTRY, NEWS...) stays on the station's own and does not cycle
- [ ] The RDS page on a weak station: TP, TA and MUSIC/SPEECH stay as the station sends them and do not cycle
- [ ] The RDS page's bottom line: G the longest wait for a read in ms, S times sync was lost, D samples dropped; on a good
      station S and D stay at 0 and G well under 108 (the ring, 1024 samples, is 108 ms)

## Key help look (personal build)

Every help screen (main screen, MENU, FREQ COPY, apps): keys in badges, headings in a band, how to press ("HOLD, OR F
THEN KEY:", "SHORT PRESS:", "AFTER F:", the HOLD/X2/F of a key) in WARN as a note, what keys do starting after the
widest key of the section, UP/DN MORE and EXIT BACK as badges. PC: `python tests/help_host.py`, `python
tests/ui_preview.py` (`build/ui/help_*.png`), `node tests/help_emu.mjs`.

- [ ] The main screen's help: YOUR BUTTONS and WHILE SCANNING in a band, HOLD, OR F THEN KEY and SHORT PRESS as notes
- [ ] An app's help: its rows and the system's (# F ON/OFF, LAMP LIGHT) line up
- [ ] Scrolling with UP/DN and leaving with EXIT as before

## The theme everywhere (personal build)

The apps built in (WEATHER, HEARD, TASKS) ask the system for the colors THEME set (ui/theme.h, THEME_LIVE); THEME 1.4
and ZONES+ 2.3 (UV-5R-Mini-Apps, my-apps) do the same. The scan tag and the call bars are made from the theme. FM
RADIO's station name is in the NAME font, and its radio text too when the font is at most 6 x 9.

- [ ] With NEON (or any theme but the default): WEATHER, HEARD and TASKS in its colors
- [ ] THEME 1.4 and ZONES+ 2.3 in its colors (THEME's own frames change once APPLY is done)
- [ ] The SCAN tag while scanning, and the bars of a call in the status bar, in the theme's colors
- [ ] With a NAME font: FM RADIO's station name, on the FM view and the RDS page, in that font
- [ ] WEATHER 1.2 in FM RADIO's look: 1-7, UP/DN and * move the WX tag, the frequency and the channel tags; the
      signal bar and dBm move with the station

## Key badges and panels on every screen (personal build)

The keys on a screen's bottom line are FM RADIO's badges (src/ui/keyline.h): the key help, ABOUT, the install and
delete screens, SYSTEM INFO and TASKS. Menu item numbers are badges, and HEARD shows the side and the channel number as
badges, as on the main screen. The info page (SYSTEM INFO, TASKS' RUNNING) has its rows on a panel.

- [ ] The key help: UP/DN MORE at the left when it scrolls, EXIT BACK at the right
- [ ] ABOUT: EXIT BACK at the right; any other key still goes back
- [ ] An app installed or deleted from the page: MENU INSTALL (or DELETE) and EXIT LATER (or KEEP) as badges, UP/DN
      MORE above them when the notes scroll
- [ ] The menu: each item's number in a badge (a hidden item's in yellow)
- [ ] HEARD 1.1: the side and the channel number (VFO for a frequency) as badges, the name or frequency after them;
      the frequency large under the list with how long and how long ago; the pick stays on its row when a new one comes
- [ ] SYSTEM INFO 1.3: the rows on a panel, EXIT BACK as a badge
- [ ] FM RADIO 2.3: only after a crash at the FM start, "FM CRASHED LAST TIME", the step and the address in place of
      the RDS panel
- [ ] FM RADIO 2.4, the RDS page's last line: G (longest wait in ms), S (sync lost) and D (samples dropped) are for
      the last 5 seconds; after G, a letter for where the radio was when RDS fell 50 ms behind: K a key, T the app's
      tick, D drawing, S saving, B Bluetooth, P programming or the remote, O the rest. Note the letter that comes with
      G107
- [ ] RDS keeps sync through short fades: S stays at 0 or 1 where it lost sync often before (sync is lost only when
      more than 35 of 50 blocks are bad, as gr-rds); the name and text keep coming
- [ ] FM RADIO 2.5: a station whose name is blank or not heard yet, with RDS coming in, shows its call sign large in
      the name's place, not NO RDS YET; NO RDS YET only with no RDS at all
- [ ] FM screen, BARS and WAVE: no red or amber dashes stay along the bottom of the panel after loud sound
- [ ] FM RADIO 2.6: on a station whose name changes (the song a word at a time, or a line sliding along), after three
      changes the radio text scrolls large in the name's place and the name's words show on the line under it; a
      station with a name that stays shows the name large as before; tuning starts over
- [ ] The wave and the bars (main screen SCOPE VIEW, FM RADIO, while sending): scaled to how the sound has been, so
      they move with it also on compressed broadcast FM; about two thirds green, a quarter yellow and a tenth red, on
      any station (a steady tone stays green). BARS jump in place, each its own height and color, up at once and down smoothly;
      on FM RADIO no half-drawn frames
- [ ] FM RADIO shows BARS whatever SCOPE SHOWS is set to for the main screen
- [ ] FM RADIO 2.7: the signal bar under the frequency moves 10 times a second, rises at once and falls back
      smoothly, and a white peak segment stays a second before it falls
- [ ] FM RADIO 2.8: the signal bar under the frequency is 4 rows high (was 2), nothing touches it, and the bars panel
      under it is whole
- [ ] FM RADIO 2.8, A/B: the bars, then DIAL (the bars' panel is a tuning scale with a red needle in the middle;
      the rest of the screen stays, without a flash), then the RDS page, then the bars. The bottom line says A/B DIAL
      on the bars and A/B RDS on the dial
- [ ] DIAL as a slide-rule dial: the needle (a red pointer 5 wide at the top, its shaft ending over the numbers, a
      short mark under them) stands still in the middle and the scale moves under it, 1 pixel for each 100 kHz of
      UP/DOWN, a typed frequency and = SEEK. It never covers a digit, and RDS fills in as on the bars view
- [ ] DIAL, the scale: a tick each MHz, long and bright at the even ones with a number under it, shorter and dimmer
      at the odd ones, a short dim one each half MHz. The numbers near the needle are the brightest, and scale and
      numbers get darker toward both ends of the panel
- [ ] DIAL, UP/DOWN held and = SEEK: the scale moves without flicker or tearing, and the keys and the sound stay as
      quick as on the bars view (the panel is sent whole each step, about 3 ms)
- [ ] DIAL at the band's ends (type 640, then 1080): the scale stops at 64 and at 108, the glass ends 1 MHz past
      the last tick (so the end number and the tuning eye are whole on it) and the panel beyond it is dark; UP from
      108.0 goes to 64.0 with the dark part on the other side
- [ ] DIAL, the tuning eye: on a strong stereo station a green glow stands behind the needle; on a mono station it is
      yellow, weaker with a weaker signal, and off between stations. It changes without the rest of the panel
      flashing, and RDS still decodes on a station whose level moves around
- [ ] DIAL with another THEME (colors) and with a SYSTEM FONT set: the glass, the ticks and the eye follow the
      theme's colors, the numbers are in the system font and stay under their ticks
- [ ] EXIT on DIAL or the RDS page goes to the bars, a second EXIT leaves; EXIT with digits typed on DIAL drops the
      digits first
- [ ] DIAL, a call comes in (CALL BREAK-IN ALL APPS): after the call FM RADIO is on DIAL again; the same after sleep. Left on
      DIAL and opened again it is on DIAL; after power off and on, or left from the RDS page, it opens on the bars
- [ ] FM RADIO 2.8 needs the whole build (system and app): FM RADIO installed from the Apps page (built without the
      dial) on this system still shows the bars, A/B there goes to its RDS page, and nothing is drawn off the panel
- [ ] FM RADIO 2.9, RDS page on a strong station: within about three minutes each of PTYN, TIME and AF shows a value
      or NOT SENT (AF after about 20 s, PTYN after about a minute, TIME after a little over three, from this build
      on); RECEIVING shows while one is coming in. Note which stations send which
- [ ] RDS page, a station that sends the time, weak enough for BAD 10% or more, watched for ten minutes after
      tuning, several times: TIME never says NOT SENT (two missed time signals gave it before; now the time
      signal's group heard with a bit put right keeps it away)
- [ ] RDS page, a station whose TIME row stays at RECEIVING for three minutes (its time signal carries no valid
      time): the row turns to NOT SENT at its third time signal. Note the station if one is found
- [ ] RDS page just after a channel save from the menu over FM RADIO (RDS looks for sync again then): no wrong
      time and no AF that is not the network's comes up at that moment
- [ ] RDS page, a station that sends the time: it shows within a second of the full minute, is right against a
      clock (if the station's is), and goes on a minute at a time; a weak station's time, once shown, goes on too
- [ ] RDS page, AF: only frequencies that are real stations of the same network, never the station's own, and no
      frequency that comes and stays from a weak station
- [ ] RDS page, a strong station for ten minutes: S stays 0 with D 0 (the bit timing slipped about every 100 s
      before, losing sync for a second or two). PC: `python tests/rds_fields_host.py`
- [ ] FM RADIO 2.9 from this build on a system before it (or 2.8 on this system): the RDS page works as before, the
      three rows empty until heard
- [ ] FM RADIO 2.10, the look of the one-side view: the frequency in a display window as "101.50" large with a small
      "000" after it (" 88.10" below 100 MHz, no MHZ), the station's name large under it in the same window, NO RDS
      in gray without one; then the signal bar, the bars or the dial, the tags, the radio text on a strip, the keys.
      Nothing touches a frame, and the rows keep 2 pixels from the left edge
- [ ] FM RADIO 2.10, UP/DOWN, a typed frequency, = SEEK and A/B between bars and dial: only what changes is drawn,
      nothing flashes, no trace of the old digits; a message or typed digits on the bottom line leave nothing of the
      key badges, and the badges come back whole
- [ ] FM RADIO 2.10 in a debug build or at the start: the three diagnostic lines stand where the bars and the tags
      are, and the bars and the tags come back when they go
- [ ] RDS page 2.10: the name in a display window; under it the call sign and the type as tags with the PI at the
      right; the radio text on 3 lines, broken at spaces; PTYN, TIME and AF; SYNC and PILOT (green when there) with
      TP (yellow TA during an announcement) and MUSIC or SPEECH at the right; the last line BAD n% and G, S, D
- [ ] RDS page 2.10, just tuned: the rows and the radio text show "..." in gray until something comes, NO NAME in
      the window, a gray NO PI tag; then RECEIVING, a value, or NOT SENT. A station with only its own frequency in
      its AF list: NO OTHER
- [ ] RDS page 2.10, TIME in the evening (after 19:00 at -5 h): the date is today's, not tomorrow's (it was the UTC
      date before)
- [ ] RDS page 2.10, AF on a network station with many: as many as fit and "+n" for the rest, nothing cut
- [ ] FM RADIO 2.12, RDS page, a station with a long radio text (artist and title to the 64th character): all of it
      is on the 3 lines, cut every 21 characters and not at spaces; a shorter text is still broken at spaces. PC:
      `python tests/rt_wrap_host.py`
- [ ] RDS page and FM screen from this build on: the large name has the same space above and below it in its
      window (NO NAME and NO RDS too), and the radio text and PTYN, TIME, AF have 2 rows of their panel above the
      first line and below the last
- [ ] FM RADIO 2.9 or 2.8 on this system (installed from the Apps page): the FM screen has the new look, and its RDS
      page the new layout with MUSIC or SPEECH at the right, no BAD figure
- [ ] FM RADIO 2.11, MENU with a station playing: the radio's menu comes up and the station plays on without a gap
      or click; the menu's pages and rows work as from the main screen; the app draws nothing over it
- [ ] The same, EXIT from the menu's first page (or its time-out, MENU EXIT): FM RADIO again in the view it was in
      (bars, dial or RDS page), on the same station, the sound never having stopped; RDS text that came meanwhile is
      there
- [ ] FM RADIO 2.11, digits typed ("99") and MENU: tunes to 99.0 as before, no menu. MENU while = SEEK runs: the
      search stops where it is and the menu comes
- [ ] The menu over FM RADIO, a setting of the two-way radio changed (SQUELCH to 0, BANDWIDTH, FREQUENCY, a tone):
      no noise from the two-way receiver under the station, the value is kept, and it is in effect after EXIT out of
      FM RADIO
- [ ] The menu over FM RADIO, SAVE CH and DEL CH: the row answers CHANNEL SAVED or CHANNEL DELETED and the menu stays
- [ ] The menu over FM RADIO, another app opened (APPS, TASKS, ABOUT then 1), SCAN, or FREQ COPY: the station stops
      first, then the app or scan runs as from the main screen; EXIT from that app comes to the menu, and EXIT from
      there to the main screen. FM RADIO's own row in APPS goes back to it with the station still playing
- [ ] The menu over FM RADIO, a call on the selected side (CALL BREAK-IN ALL APPS): the menu goes, the call is heard and shown
      over FM RADIO's bar, and FM RADIO plays again 5 s after it. With CALL BREAK-IN NOT FM APP the station plays through it
- [ ] The menu over FM RADIO, PTT: the station stops and the radio transmits from the main screen, as PTT inside
      FM RADIO
- [ ] The menu over FM RADIO left alone until the radio sleeps, and SLEEP NOW from it: the station plays on with the
      screen off, a key wakes it where it was; switched off from there, the next power-on is normal and FM RADIO's
      station was saved
- [ ] The menu over FM RADIO, the flashlight key held: the menu's key help, EXIT back to the menu. FM RADIO's own
      help lists MENU SYSTEM MENU
- [ ] With a WFM frequency on the selected side: the key help over any open app, and the menu over FM RADIO, do not
      start broadcast FM under the app (it started there before)
- [ ] FM RADIO 2.11 on a system before this build: MENU with a station playing leaves the app for the main screen
- [ ] FM RADIO playing (on its screen, and with the menu over it), then CHIRP or the web page's read or write on the
      cable: after it the main screen shows, the station has stopped, the two-way receiver works (a call opens the
      squelch) and PTT transmits; FM RADIO opens again from its key. After a write, FM RADIO's station is the one
      written
- [ ] The menu over FM RADIO with a row being set (W/N showing its list), then a call: the call shows over FM RADIO;
      with FM RADIO opened from its APPS row, EXIT from it afterwards shows the menu's first page, typed item
      numbers work and the menu times out
- [ ] The web page's Tools tab with the menu over FM RADIO: FM RADIO STATION and FM RADIO VOLUME answer "an app is
      open" (they were taken and then put back by the app); SQUELCH and the other menu rows are still set
- [ ] Main screen signal bar (one side and two): rises at once, falls back smoothly, a white peak segment for a
      second; receiving in the S zones (yellow from S9, red from S9+20); WFM read 10 times a second, green, yellow from
      7/10, red from 9/10
- [ ] One side with SCOPE VIEW: the bottom line's B badge and channel number stay still while the noise floor at the
      right changes; two sides: the badge stays still while the receive time counts
- [ ] WATCH MODE SINGLE VFO: the name (or a VFO's frequency) large and a channel's frequency twice the font, in one
      display window, a VFO's step there in gray; the badges, the tags with the tone, the TX row and the bottom line
      as before; readable at arm's length
- [ ] WATCH MODE in the order SCOPE VIEW, SINGLE VFO, DUAL WATCH (the key and the menu); the view a radio had is kept
- [ ] SCOPE VIEW with a station marked on the spectrum (the PK row): when a signal opens (the wave) or a scan starts
      (the scan map), the row reads "STEP 12.5K" with nothing of the PK frequency left between STEP and its value
- [ ] AM (the airband, or MODULATION AM): the tag is W on a wide channel and N only on a narrow one, the same as
      BANDWIDTH says, and short * changes both; USB still shows N
- [ ] Key help on the main screen: the row for 7 reads "VOX (F ONLY)"; F then 7 switches VOX, 7 held does nothing
- [ ] A receive-only side (TX POWER OFF): F then 6, 6 held, and a BUTTON MAP key set to POWER say "TX OFF" with the
      low beep; TX POWER still says OFF, and after setting it back the level is the one it had before
- [ ] A receive-only side (TX POWER OFF) with BEEP ON: F then 6 gives the low beep alone, not the ordinary key beep
- [ ] Scanning: the SCAN tag blue (the theme's accent) with dark text, green while stopped on a signal
- [ ] One side: the bottom line going from the other side's badge to "RX 0:42" leaves no line of the badge behind
- [ ] NRFB receive lock: a channel that used to go deaf (the bar flat until tuned away and back) hears; "RX RELOCKED"
      on the bottom line when a new calibration fixed it, "RX NO LOCK: RETUNE" when six did not; neither shows on
      ordinary tuning
- [ ] UPDATE screen (an app or the system from the page): asking on panels with tags, the notes scroll with UP/DOWN,
      MENU INSTALL and EXIT NO fit the bottom line; waiting; receiving with a large percentage and a bar; OK, DELETED
      or FAILED large with the reason under it and EXIT BACK; nothing of one view stays on the next
- [ ] Main screen spectrum: each column in its level's color (green, yellow, red for a strong one), the strongest with
      a white cap, the own frequency's column blue; the scan map colored the same way
- [ ] BAT SAVE on (personal build, 1 ms for the chip's supplies at each wake): a weak station still opens the squelch
      from sleep as soon as before, and PTT pressed while the radio saves transmits at once, on frequency
- [ ] RF chip `0x4829` (Black or Clear): `REG_73` reads `0x6681` on the main screen (debug build, `bk 73`), as stock,
      and `0x4682` while TEXT, AES TEXT, BITCHAT or APRS receive is open, `0x6681` again after EXIT; FM and airband
      voice sound as before or better on a weak or slightly off-frequency station; TEXT and APRS packets from a
      `0x4819` radio still arrive. On Green (`0x4819`) nothing changes
- [ ] NRFB: an airband station heard from the spectrum's listen (and FREQ COPY's) sounds the same as on the main
      screen; the spectrum's levels after the listen are as before it; on NRF nothing changes
- [ ] TEXT and a TEXT call on an NRFB with MIC GAIN high: nothing of the room is heard under the data on a second
      radio; voice transmit after it has the microphone as before
- [ ] APRS beacon, and a DTMF key sent while FM RADIO plays (the BK4819's own sidetone): heard locally, and on a second
      radio the carrier does not break when the tone starts or ends
- [ ] BT BEACON or FIND HUB running: no ticking in the transmitted audio; the beacon is seen again by a phone within a
      few seconds of letting PTT go
- [ ] VOX ON, a quiet room, PTT: the roger, the squelch tail and the PTT ID end code are all sent after PTT is let go
      (they were cut off)
- [ ] VOX ON and TX TIMEOUT 15 S with a steady sound at the mic: the transmission ends at 15 s and does not start
      again until the sound has stopped for the VOX DELAY; then VOX works as before
- [ ] VOX ON: a loud station in the speaker, the monitor's noise and a key beep do not key the radio, during them or
      just after; speaking after the station has ended keys it as before; squelch 0 with no signal still lets VOX key
- [ ] VOX ON and TX TIMEOUT 15 S, speaking on through the time-out with the usual gaps between words: nothing is
      keyed again right after the time-out beep; only after a silence as long as the VOX DELAY does VOX start again
- [ ] VOX ON in a room with a steady noise just too low to start VOX (a fan): after a key beep or a received call,
      speaking still keys the radio (the wait for quiet used the lower level VOX holds a transmission with, and VOX
      stayed off until the room went silent)

## Display windows (personal build)

The big name or frequency on the main screen, and the menu's value under the list, are in a display window: darker than
the panels, with a rim in the accent's tint and rounded corners (src/ui/screen_main.c display_frame, src/ui/screen_menu.c
win_frame). The menu's RESET? and DELETE? prompts show MENU YES and EXIT NO as key badges in it.

- [ ] Two sides: each side's name or frequency in its window; switching sides, receiving, typing a frequency and
      scanning leave no stray pixels at the window's edges
- [ ] One side (WATCH MODE single): the big name or frequency in its window
- [ ] A menu page: the value (and a name being typed, with its cursor) in the window
- [ ] Deleting an app from the APPS menu: DELETE? with the key badges; MENU deletes, EXIT keeps
- [ ] With another theme (NEON): the windows in its colors

## First report from a radio (personal build ceb7b19, NRFB, 2026-12-20)

The user ran the ceb7b19 image and answered "all" to these five. They are short checks; the detailed lines elsewhere
in this file stay unticked until each is tried as written.

- [x] MENU and EXIT register every time, also right after switching BLUETOOTH
- [x] Channel 005 (RX 443.375, TX +5 MHz) after a transmission: it still hears, or a lock note appeared (which of the two was not said)
- [x] A saved or edited memory channel is there after a power cycle
- [x] The radio's screen shows correctly on the web page (the picture now in the low RAM)
- [x] Receive and transmit audio sound the same as before

## RAM freed (personal build, 2026-12-20)

The main RAM region went from 97 % to 79 % used. Three things moved; none has been tried on a radio.

The DAC handle is 512 bytes, not 1,024:

- [ ] Key beeps, FM RADIO sound, and an app's voice or tone sound (ROGER, a call tone) are as before

The channel and zone sector buffer is the RDS sample ring while a sector is rewritten:

- [ ] With FM RADIO playing and RDS shown: save a memory channel, overwrite it, delete it. The station name stays and the text goes on; note how much D rises at each save
- [ ] At each of those saves the RDS page's sync mark goes out for a moment and is back within about a tenth of a second (block sync is looked for again at once after the gap); S does not rise, only D. PC: `python tests/rds_lend_host.py`
- [ ] The same with a channel put in a zone and taken out, a BUTTON MAP entry changed, and the radio's name changed
- [ ] FM sound has no gap or click at those saves
- [ ] Switch off and on: the channels, zones, BUTTON MAP and name are as saved; a CHIRP or CPS read-back matches what was written
- [ ] The same saves with FM RADIO off work as before

The remote's picture is in the low RAM at 0x12800 (not used by anything else as far as the linked images and the stock start-up show):

- [ ] Web remote by cable for half an hour: the picture stays right, the radio does not restart
- [ ] Web remote by Bluetooth: the same
- [ ] With the remote watching: FM RADIO, a scan, SDR and other apps opened and left, a CHIRP read and write, an app installed from the page, sleep and wake
- [ ] With the remote watching: a patch or app update from the page goes through
- [ ] Start a full cable update (PTT-A + `=`) after a session with the remote: it works as before
- [ ] Optional, on a debug build of the firmware before this change: `!rb 12800 100` and on to 0x13FFF at power-on and again after FM, Bluetooth, an app, a save and sleep. The same bytes each time mean nothing else writes there

## Key beep cut short (personal build, 2026-12-21)

Reported from the NRFB radio with BEEP on: "the beep tone on the button presses is not complete, it kind of mute pops
instead". The speaker amp was held by the main loop's clock, and the tone went into the DAC once a pass of the loop. A
key that draws a screen makes its pass long: after MENU or EXIT the amp went off with almost none of the 40 ms tone
played, and after a shorter draw it cut the tone. Now the amp stays on until the tone and 30 ms of silence behind it
have gone into the DAC, and the tone and that silence go on into the DAC while the screen is drawn, so the amp goes
off about 30 ms after the tone in a long draw too. If the DAC takes nothing for 300 ms the beep is ended. The LCD
driver's hook is compiled into the system only (`#if !CORE_BUILD`): the core image is byte for byte the one before
this change, so no cable update is needed for it. PC: `python tests/beep_host.py` (in `make check`; it fails on the
code before this change). Not tried on a radio.

- [ ] BEEP on, SINGLE VFO view: MENU, EXIT, UP and DOWN each sound like a whole beep, the same as a number key
- [ ] BEEP on, DUAL WATCH view: MENU, EXIT, UP and DOWN each sound like a whole beep
- [ ] BEEP on, SCOPE VIEW: MENU, EXIT, UP and DOWN each sound like a whole beep, with no hiss or noise in it (the
      spectrum's burst now waits for the beep)
- [ ] BEEP on, in the menu: UP, DOWN, MENU on a row and EXIT each sound like a whole beep
- [ ] A key that BUTTON MAP gives an action (the flashlight key's press, a hold of A/B or V/M): one beep of the usual
      length, with no click in it
- [ ] No pop at the end of a beep, and no hiss left on after it
- [ ] MENU and EXIT (the long draws): no click, buzz or repeat of the tone after the beep while the screen is still
      being drawn, and the beep ends as early as a number key's
- [ ] The beep is not later after the key than before, and a held UP or DOWN beeps at each step as before
- [ ] As before: a DTMF key sent with the tones heard locally, the roger heard locally, a PTT ID's codes with no pop
      between them, the CW sidetone (it ends at once when the key is let go), END BEEP, and an app's sound
- [ ] VOX ON: a key beep still does not key the radio

## BUTTON MAP rows showed each other's app (personal build, 2026-12-21)

Reported from a radio: moving through the rows of BUTTON MAP switched the values shown at the right of the rows. Every
key with an app on it showed the same app, and which one changed with the selected row: the selected row's app, or,
with a built-in action selected (SCAN, MONITOR), the app of the lowest such row. The large value under the line was
right, the keys did what they were set to, and nothing stored was wrong. The cause: an app's name (and shortcut) for
this list was written into one buffer for all rows, and the rows are drawn after all of them are filled, so they all
showed what was written last. It took two keys on different apps to see it, and it was there since each row got its
value at the right (2026-12-18). Each row now keeps its own copy. The other sections were checked for the same fault
and have none. In the emulator: `node tests/bmap_emu.mjs` (stand-in apps named SDR, ZONES+ and THEME+; every row of
every section is read at every step; it fails on the code before this change). Not tried on a radio.

- [ ] MENU → SYSTEM → BUTTON MAP with two or more keys on different apps (say = DOUBLE SDR, LAMP PRESS THEME+, V/M HOLD ZONES+, MENU HOLD HEARD): each row shows its own app at the right
- [ ] DOWN through all seven rows and past the last to the first, then UP the same way: no row's value changes at any step
- [ ] A row with a built-in action selected (= PRESS SCAN, = HOLD MONITOR): the app rows still show their own apps
- [ ] MENU on one row, UP and DOWN through its choices: only the large value under the line changes, the other rows keep theirs; EXIT, and the row shows the value it was left on (a choice is taken at each step, EXIT does not bring the old one back; set the key back after)
- [ ] A key on an app's shortcut (ZONES+ NEXT ZONE or the like): too long for its row, so the row shows the name alone and the value is under the line when selected, as before
- [ ] EXIT to SYSTEM and MENU on BUTTON MAP again: the same values; each key still does what its row says
- [ ] The other sections (CHANNEL, RADIO, SCAN, TRANSMIT, DISP/SOUND, POWER, SYSTEM): values at the right of the rows as before, MODULATION too with a mode app installed

## SCREEN STYLE ISLAND (Island edition, 2026-12-22)

The main screen and the menu in another layout ([docs/ISLAND.md](docs/ISLAND.md)). Tested on the PC
(`python tests/island_preview.py`) and in the emulator (`node tests/island_emu.mjs`). Not tried on a radio.

- [ ] The radio starts in ISLAND; the text is readable indoors and in the sun
- [ ] The S-meter and the time move without flicker while receiving, and the audio has no clicks from the drawing
- [ ] PTT into a dummy load: the frequency and the rim turn red at once, and back when it is let go
- [ ] Dual watch, a call on the other side: the footer turns green with its name
- [ ] SCOPE VIEW and a scan: as fast as in the personal build
- [ ] The small letters in the apps (WEATHER, FM RADIO, SDR, ZONES+) are readable; opening an app and its updates are not slower than in the personal build
- [ ] Settings, BATTERY: the percentage and voltage agree with SYSTEM INFO; on the charger it says Charging after a while, and Low near empty
- [ ] A switch (TRANSMIT, BUSY LOCK): MENU turns it over, and it is kept over power-off
- [ ] A channel with SHOW A as NAME, FREQ and NUMBER: the one chosen is large, the other small beside the number; SHOW B the same
- [ ] SCOPE VIEW: the window is seen with nothing received; the spectrum, the voice's wave and the scan's map stay inside it
- [ ] DUAL WATCH: both cards; the side heard turns green, with its level; the other side's text is readable
- [ ] MENU: the list; every key in docs/ISLAND.md does what it says; EXIT goes back one step each time
- [ ] FM RADIO from UTILITIES, MENU in it, EXIT: back to FM RADIO
- [ ] UTILITIES: every app but HEARD, each with its version; EXIT held on an added app asks, MENU deletes it; EXIT from an app goes back to UTILITIES
- [ ] One VFO: SHOW A and SHOW B on NAME, FREQ and NUMBER: the card and the footer each show what is chosen; a call shows its time beside the badges, its tone on the step's row and its dBm under it
- [ ] The menu's icons are clear on the radio's screen, every app has one (four squares: one it does not know)
- [ ] MENU starts on CHANNEL; the number at the right of a row is the key that opens it; the list scrolls without flicker or delay
- [ ] A signal: the bar is named RSSI, in colors, moves at once and has a white peak
- [ ] Transmitting: On air and the time in red; the frequency in red is the one sent on (a repeater channel: with its shift), and the receive one is back after
- [ ] Receiving: the frequency is green, small over the name or large
- [ ] Nothing heard: the bar is named dBm and shows the noise in gray; it is steady and the name does not flicker
- [ ] FM RADIO, its RDS page, WEATHER and FREQ COPY: black background, badges with their text in the middle
- [ ] HEARD, ZONES+ 2.5 and THEME+ 1.5: rows as large as the menu's; a call heard over them shows in the bar
- [ ] A radio that was set to CLASSIC before: it starts with this look, all other settings as they were; there is no SCREEN STYLE in Display
- [ ] THEME: another theme changes the ISLAND colors too

## Names scroll (Island edition, 2026-12-22)

A channel name too long for its line scrolls at its full size, large (SHOW A: NAME) and beside the badges (FREQ).

- [ ] A 12-letter name with SHOW A NAME: waits, scrolls smoothly, starts again; the other lines do not flicker
- [ ] The same with SHOW A FREQ beside the number, and on both sides in DUAL WATCH
- [ ] A short name stands still; a channel step starts the new name from its beginning
- [ ] Scanning channels is as fast as before, the names not moving; SCOPE VIEW's spectrum still sweeps while a name scrolls
- [ ] Keys, PTT and received sound are as before while a name scrolls

## SCOPE VIEW's panel as the footer (Island edition, 2026-12-22)

- [ ] The panel is as wide and as high as the footer, with the same outline; receiving and sending it is in the green or red outline, one line at the foot and sides
- [ ] WAVE and BARS: quiet parts green, louder yellow, the loudest red; the same while sending
- [ ] The spectrum: columns green, yellow and red by level, the frequency's own blue, the strongest with a white cap

## Times stand still (Island edition, 2026-12-22)

- [ ] Receiving and sending, on one side and on two: the minutes and the colon stay where they are as the seconds count
- [ ] "Heard 42s" and the dBm reading change without the text beside them moving

## Badges and meters (Island edition, 2026-12-22)

- [ ] FM RADIO: STEREO, the call sign and the type in even badges, all three when they fit; the signal bar is twice as high; seeking and the dial are as quick as before
- [ ] FREQ COPY: the steps, band, tone and keys in the same badges; the bar sweeps smoothly while seeking and shows the level when found
- [ ] The RDS page, WEATHER, TASK MANAGER, ABOUT, UPDATE, the key help and the yellow F: the same badges, no text cut or touching another
- [ ] FM RADIO, FREQ COPY, TONE SCAN, WEATHER and SDR 1.10: MHz beside the frequency, over its small digits; it does not blink while seeking or tuning
- [ ] A long channel name scrolls evenly; in SCOPE VIEW it scrolls through once without a stop, then stands still and the spectrum goes on; FM RADIO's radio text scrolls by pixels, and RDS keeps up
- [ ] The key help, ABOUT and SYSTEM INFO: the keys look like buttons, the page's own keys are in a frame at the bottom, UP and DOWN go through the whole help
- [ ] The footer: the other side's letter and channel number as badges, and in green while it is heard
- [ ] SCOPE VIEW: a gray line over the panel and no box; the green (receiving) or red (on air) frame goes around the whole card with the panel
- [ ] The keys at the bottom are buttons in UTILITIES, the settings, BATTERY, ZONES, THEME, WEATHER, FM RADIO, TASKS, FREQ COPY and the install question; UTILITIES is 4 in the menu and SETTINGS 5
- [ ] ZONES 2.7 and THEME 1.7 are in the firmware: both open from UTILITIES and from a key of BUTTON MAP, which is still set after a restart; a zone added, renamed and deleted; colors applied. The apps ZONES+ and THEME+ can be deleted (EXIT held)
- [ ] SDR 1.9, ZONES+ 2.6 and THEME+ 1.6: the same badges; they also install on the personal build and look as before there

## Settings rows as large as the menu's (Island edition, 2026-12-22)

- [ ] Every section: the names are as large as in the menu, the tile's number is easy to read, no name or value is cut in a letter
- [ ] A long value (WATCH MODE: DUAL WATCH) shows its first word in the row and the whole of it under the rows when chosen

## Beeps and tones without clicks (2026-12-22)

- [ ] Key beep, errors, END BEEP (BEEP, TWO-TONE, CHIRP), ROGER heard locally (STOCK, CHIRP 1, CHIRP 2), PTT-ID and a DTMF key held in TX with SIDETONE on: no tick where a note starts, changes or ends, no buzz on the high notes (1300-1800 Hz); the pitches and lengths sound as before (the PC model of them: `python tests/beep_host.py`)
- [ ] A key that gives an error (eight 0s typed, UP past the band edge) plays the 400 Hz alone, without a short 1000 Hz first; an ordinary key beep still comes at once after MENU, EXIT, a key in an app (HEARD, FM RADIO) and an app opened from the launcher, not after its screen is drawn
- [ ] After a PTT-ID (SIDETONE on) or a DTMF key held in TX: the roger and the next key beep start as softly as any other, no thump
- [ ] If a beep ever comes from the BK4819 (only when the DAC did not open): no pop at its start or end, nor when a channel key retunes while it plays
- [ ] END BEEP set to BEEP, TWO-TONE and CHIRP in turn, a second radio sending to this one on your own simplex channel (the second radio into a dummy load): each sound is even, CHIRP's four notes the same length every time and no tick between them, also with the menu or another screen being drawn when the signal ends; a new signal right after it fades the sound out
- [ ] A key pressed during END BEEP: the key beep alone from there, no END BEEP notes after it
- [ ] Key beeps over a long draw (MENU, EXIT, an app opened from the launcher): whole, at once, as before (the LCD's hook is now app.c's `lcd_after`)
- [ ] ROGER CHIRP 1, this radio into a dummy load on your own simplex channel, a second radio listening: 3 chirps with 2 gaps on 10 of 10 PTT releases, also released on a busy screen (MENU open, SCOPE VIEW, an app); CHIRP 2 five notes, STOCK 1000 then 850 Hz, each even; the squelch tail after the roger as before (`python tests/toneseq_host.py`)
- [ ] TAIL ELIM ON with CTCSS and DCS: the roger is heard whole, then the tail; the transmission ends about 400 ms after the roger
- [ ] Tones on the air in and out over 3 ms (ROGER STOCK, CHIRP 1, CHIRP 2, PTT-ID, a DTMF key held in TX): this radio into a dummy load on your own simplex channel, a second radio listening on it: no click where a tone starts, stops or pauses (CHIRP 1's gaps, the gaps between PTT-ID codes); the pitches, lengths and loudness as before (`python tests/txfade_host.py`, `node tests/tone_emu.mjs`)
- [ ] The same with an SDR's waterfall on your own simplex channel (dummy load, the SDR close by), the old build against this one: no wideband ticks at the tone edges with this one
- [ ] PTT-ID and DTMF keys sent this way still decode on a second radio (its DTMF decoder, or a phone app), every code, on your own simplex channel
- [ ] CTCSS and DCS on your own simplex channel, the second radio with the same tone set: its squelch holds through the whole roger, no drop at the roger's edges
- [ ] The tail after the roger with the mic left out until the end (it used to come back for the last 400 ms): with CTCSS and with DCS, TAIL ELIM ON and OFF, the second radio closes cleanly at the end with no noise burst and no mic sound (talk or blow into the mic as you let go of PTT: none of it after the roger); the next PTT has the mic at once
- [ ] Beeps over broadcast FM (FM RADIO playing a station, BEEP on): every key beep is heard over the station at volume 3 and at volume 15, the station dips under it and comes back up smoothly, with no pumping when UP or DOWN is held to tune, no FM dropout or crackle while it beeps, and the station sounds as before between beeps (`python tests/fmmix_host.py`)
- [ ] Over a station at volume 3: a warning (an error beep, a wrong key or UP past the band's edge) is clearly louder than a key beep; at volume 15 neither is distorted or clipped
- [ ] Over a station, a warning as it happens: a low battery (or a TEXT received, or TIMER's end) is heard over the station; with FM RADIO playing, VOX does not start from the beep
- [ ] EXIT from FM RADIO during a key beep or just after one: no click, and the key beeps on the main screen sound as before (the DAC back to the beeps alone)
- [ ] END BEEP TWO-TONE and CHIRP stopped by a new signal (a second radio, into a dummy load, keyed on your own simplex channel just as the END BEEP starts, then again a little later each time): the sound fades out with no click wherever it is cut, also near a note change (`python tests/beep_host.py`)
- [ ] Over a station at volume 3: a key that gives an error (eight 0s typed, UP past the band's edge), and an error with a key pressed during it: the two meet with no click, the station's dip smooth (`python tests/fmmix_host.py`)
- [ ] END BEEP after FM RADIO: with END BEEP CHIRP set and BEEP off, let a second radio's signal on your own simplex channel end, open and close FM RADIO during the CHIRP, then press a key with BEEP on: the key beep alone, no CHIRP note before it
- [ ] With FM RADIO playing and VOX on: a key beep or a warning, then VOX still starts from your voice right after it (the beep's hold ends)
- [ ] ROGER STOCK, CHIRP 1 and 2 with APRS receive armed (an APRS app installed, its receive on), this radio into a dummy load on your own simplex channel, a second radio listening: each roger as without APRS, no low thump at its tone edges

## The flashlight follows BUTTON MAP, EXIT held is the key help (Island, 2026-12-23)

The flashlight key lit the lamp in the menu and in every app, whatever LAMP PRESS was set to. Now only a button set to LAMP
does. The key help moved from LAMP held to EXIT held, and LAMP HOLD is a row of BUTTON MAP (LAMP until changed).

- [ ] LAMP PRESS on SCAN: LAMP pressed scans on the main screen, and does not light the lamp in the menu, SDR or ZONES
- [ ] LAMP HOLD on LAMP: LAMP held gives light, strobe, off on every screen, and with the keys locked
- [ ] EXIT held: the key help on the main screen, in the menu and in SDR; a short EXIT still goes back at once
- [ ] EXIT held on an app in UTILITIES still asks DELETE?
- [ ] The strobe on, an app opened and left: the lamp is off and stays off, and the next press lights it
- [ ] LAMP HOLD changed, the radio off and on: kept, and the seven other buttons too
- [ ] 5 held on the main screen opens SDR
- [ ] With the new defaults: `=` opens FREQ COPY, `=` twice scans, `=` while scanning stops the scan and opens nothing

## DUAL WATCH in every view, F lock, brighter small text (Island, 2026-12-23)

WATCH MODE is now two settings in RADIO: VIEW (SCOPE VIEW, SINGLE VFO, SPLIT VIEW) and DUAL WATCH (on, off).

- [ ] The first start after the update: the view and the dual watch it had
- [ ] DUAL WATCH on in SCOPE VIEW and SINGLE VFO: a call on B is heard, the footer goes green with its level, PTT-A sends on A and PTT-B on B
- [ ] SCOPE VIEW with DUAL WATCH on: the spectrum still moves, a weak station on A and one on B both open the squelch
- [ ] SPLIT VIEW with DUAL WATCH off: only the side in use is heard, "Listening on A" at the bottom; on: the DW badge
- [ ] A button on DUAL WATCH turns it on and off; VIEW on A/B HOLD goes through the three views
- [ ] `#` held: F stays lit, F keys work one after the other; `#` or EXIT ends it; `#` tapped is still for one key
- [ ] The small text (step, tone, MHz, heard) can be read from the side, in every theme

## SQUELCH (Island, 2026-12-23)

- [ ] SQUELCH 1 to 9 on one weak station: it opens at the low levels and not at the high ones; 0 is always open
- [ ] The same on airband (under 130 MHz), where a radio with its own calibration had level 9 whatever was set
- [ ] SQUELCH changed in CHIRP or the CPS and written: both VFOs have it; a channel with its own keeps its own

## FM RADIO's title scrolls (Island, 2026-12-23)

- [ ] A station with a song in its radio text: the title scrolls to its end and round, and does not jump back
- [ ] The next song: the title changes and starts at its beginning
- [ ] A station that passes the song by in its name, a word at a time: the whole line scrolls

## SDR in the firmware (Island, 2026-12-23)

- [ ] UTILITIES has SDR once, also with the SDR app still installed
- [ ] 5 held, and a button that was set to the SDR app, open it
- [ ] The band, the view and the skipped frequencies are as the app had them, and are kept over a restart
- [ ] An update in place from the build before: the first one leaves SDR out, the second puts it in

## FM RADIO's screens in the app (Island, 2026-12-23)

- [ ] FM RADIO: BARS, DIAL and the RDS page look and move as before, also with a NAME font and another theme

## The main screen as data (Island, 2026-12-23)

`!live` (src/app/live.h) for an interface of the Mac app's own. The encryption calls and the apps' own transmit control are left
out of this edition (features.mk ENABLE_CRYPT, ENABLE_APP_RF): BITCHAT and MORSE of the apps repo do not work.

- [ ] The Remote as before with this build, by cable and Bluetooth
- [ ] PTT, the roger beep, the 1750 Hz tone and Morse heard on the main screen as before

## Web flasher: DTR and RTS (issue 167)

- [ ] A CP2102 K1 cable: with no answer after half the wait, the flasher turns DTR and RTS on and the radio answers (its reporter
      found the radio answers only with them on). The page names PTT-B for V1.0.
- [ ] A cable that works today (CH340, FTDI, PL2303) still answers at the first ping, with DTR and RTS off
