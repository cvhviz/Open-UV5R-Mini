# The Island edition

The look of this edition's main screen and menu, in `src/ui/island.c`. It is the only one: the personal build's look
(CLASSIC below) is not in the firmware. The THEME app's colors apply to it.

The layout follows that of WaveX Mini. No code, icon or font of it is used, and this project is not connected with it.

## Main screen

| VFO | Channel | Receiving | Transmitting |
| --- | --- | --- | --- |
| <img src="island/isl_vfo.png" width="160" alt="vfo"> | <img src="island/isl_channel.png" width="160" alt="channel"> | <img src="island/isl_rx.png" width="160" alt="rx"> | <img src="island/isl_tx.png" width="160" alt="tx"> |

| SHOW A: NAME | SHOW A: FREQ | SHOW A: NUMBER | Typing | SCOPE VIEW |
| --- | --- | --- | --- | --- |
| <img src="island/isl_channel.png" width="160" alt="channel"> | <img src="island/isl_channel_freq.png" width="160" alt="channel_freq"> | <img src="island/isl_channel_num.png" width="160" alt="channel_num"> | <img src="island/isl_entry.png" width="160" alt="entry"> | <img src="island/isl_scope.png" width="160" alt="scope"> |

| Part | What it shows |
| --- | --- |
| Status bar | Lock, warning and lamp signs, the radio's name, F, a message or Bluetooth, battery |
| Card, top | A or B, and VFO or the channel's number, in two badges; then small what is not large under it: the frequency (with MHz where it fits) or the name, and how long ago it was heard if there is room |
| Card, middle | The name, the frequency or the number, as SHOW A and SHOW B say (DISPLAY/SOUND); mode, power (NO TX: receive only) and squelch, and beside them the time of a call, SKIP and ID, how long ago a channel was heard ("5m"), or the zone if it fits |
| Card, bottom | The step, and the receive tone (green: the one heard). Then the shift and the transmit tone, or Simplex, and the noise in dBm; a signal: its S-level and dBm; transmitting: On air and for how long, in red as the frequency, which is then the one sent on. Receiving, the frequency is green. At the foot the signal bar or the scope. The bar is RSSI while a signal is heard: its level as read now, with the peak in white. With nothing heard it is dBm: the noise, in gray. Transmitting, one bar for the microphone |
| Footer | The other side: its name, frequency or number, as SHOW A or SHOW B says, and how long ago it was heard if there is room. Green with the S-level while it is heard. A message ("NO TONE MATCH"), DTMF heard or a scan takes its place while it lasts |

In SCOPE VIEW a long name scrolls through once and stands still, and the spectrum waits for it. The other side in the footer has its letter and number as badges too.
A name keeps its size. One too long for its line waits 1.5 s, scrolls through and starts again; this is so for the large
name and for the one beside the badges (SHOW A or SHOW B: FREQ). It stays at its start while a scan runs and while the
backlight is off. The large letters are capitals only: a name with small letters is large in the next size down.

| Too long, large | Scrolling | Beside the badges | Scrolling |
| --- | --- | --- | --- |
| <img src="island/isl_name_long.png" width="160" alt="name_long"> | <img src="island/isl_name_roll.png" width="160" alt="name_roll"> | <img src="island/isl_channel_freq_long.png" width="160" alt="channel_freq_long"> | <img src="island/isl_channel_freq_roll.png" width="160" alt="channel_freq_roll"> |

SCOPE VIEW's panel is a box as the footer's; while the card has a colored rim it has that color
and shares the rim's foot and sides. Its columns have their level's color: green, yellow
from two thirds of the height, red from five sixths, in the spectrum, WAVE and BARS. In the spectrum the frequency's own
column is blue up to the top and the strongest has a white cap; while scanning the blue one is where the scan is. A row of dots stays in it when nothing is received.

The background is black. The card has a rim only while it is active: green while receiving, red while transmitting.
In SPLIT VIEW each side has a card. The side the keys act on has a blue rim, a side heard a green one and a
line for its level. Under the cards: the signal heard, a message, or how long ago each side was heard.

| Dual watch | Names and frequencies | A side heard | Transmitting |
| --- | --- | --- | --- |
| <img src="island/isl_dual.png" width="160" alt="dual"> | <img src="island/isl_dual_names.png" width="160" alt="dual_names"> | <img src="island/isl_dual_rx.png" width="160" alt="dual_rx"> | <img src="island/isl_dual_tx.png" width="160" alt="dual_tx"> |

## Menu

| The menu | Utilities | The settings | Setting a value | A switch | The battery |
| --- | --- | --- | --- | --- | --- |
| <img src="island/isl_menu0.png" width="160" alt="isl_menu0"> | <img src="island/isl_util0.png" width="160" alt="isl_util0"> | <img src="island/isl_settings.png" width="160" alt="isl_settings"> | <img src="island/isl_edit.png" width="160" alt="isl_edit"> | <img src="island/isl_switch.png" width="160" alt="isl_switch"> | <img src="island/isl_battery.png" width="160" alt="isl_battery"> |

MENU opens a list: CHANNEL, HEARD, RADIO, UTILITIES, the settings, SCAN and BLUETOOTH. It starts on CHANNEL, and each
row shows the key that opens it. UTILITIES has the apps with their versions: FM RADIO, WEATHER, ZONES, SDR and THEME,
those that are in the radio, then the others. EXIT held on an app there deletes it, after a question; on one that is part
of the firmware (FM RADIO, WEATHER, ZONES, SDR, THEME) it says PART OF THE FIRMWARE and deletes nothing. An app's icon is
found by a word of its name; one that is not known has four squares. The settings list the other sections only: TRANSMIT,
DISPLAY/SOUND, POWER, SYSTEM and ABOUT, and BATTERY: a ring with the charge, the voltage, and Good, Fair (below 40 %),
Low or Charging. Whether it charges is worked out from the voltage, as no pin tells it. Item numbers are those of the personal build up to TRANSMIT and one lower after the apps (HEARD is not counted), and a number typed in the settings opens any item.

A section's rows are as large as the menu's, with the item's number on a tile. A value with no room beside its name
shows its first words there ("Dual" of "Dual Watch"), or nothing; the whole of it is under the rows when the row is
chosen. SCOPE SHOWS is "Scope" in the list.

| Key | In the menu and UTILITIES |
| --- | --- |
| UP, DOWN | The row before or after, and round |
| MENU | Opens the chosen one |
| 1 to 9 | Opens the row with that number |
| # | The settings (in the menu) |
| 0, * | Five rows down, five rows up |
| EXIT | One step back |

In a section the keys are those of the personal build, except that MENU turns a switch (an item that is only ON or OFF) over at once. EXIT goes back to where the section was opened from.
The chosen item's value is under the rows, and while it is changed it is there between arrows.

## Apps

| WEATHER | HEARD | FM RADIO | FREQ COPY |
| --- | --- | --- | --- |
| <img src="island/app_weather.png" width="160" alt="app_weather"> | <img src="island/app_heard.png" width="160" alt="app_heard"> | <img src="island/app_fm_change.png" width="160" alt="app_fm_change"> | <img src="island/app_fcopy.png" width="160" alt="app_fcopy"> |

Lists that an app draws with the system's menu (`UI_MenuDraw`: HEARD, ZONES, THEME) have the rows of
the settings here. Everything else an app draws keeps its layout. Its letters are the ISLAND ones, also in apps installed later: the
system draws the text for them (`ISL_PrintString`). A system font chosen in THEME goes before it. ABOUT, the key help,
FREQ COPY and TONE SCAN are the same. The badges are the main screen's, smaller; SDR 1.9, ZONES and THEME use
them too. ZONES, THEME and SDR are in the firmware here (`src/app/zones.c`, `src/app/theme.c`, `src/app/sdr.c`); the personal
build has them as the apps ZONES+, THEME+ and SDR, which are not needed on this one. An SDR app that is still in the radio is
not listed any more: the built-in one takes its place, its settings and its keys. In other apps a badge's text is centered in its box: `ISL_PrintString` knows the box filled last.

## For developers

- A screen is a set of bands. A band is put together one row at a time in a line buffer and is sent to the LCD only when
  its contents changed, so nothing is cleared first and there is no flicker.
- `src/ui/island_text.c` sets text for all other screens in the cells of 6 x 8 pixels that they are laid out in.
- `tools/mkisland.py` makes the letters and icons (`src/ui/island_gfx.c`). It needs the Barlow fonts installed.
- `make STYLE=classic` builds an image with the personal build's screens. The emulator tests that read those need it.
- `UI_Tag` (`src/ui/island.h`) draws the badge of every screen: 11 high, the letters in the middle by their own widths.
  `ISL_KeyRow` draws the bottom line's keys as buttons, for every screen and list (`UI_KeyLine`, `keys` in revision 5).
  Apps get the badge as `tag` and `tag_w` of the theme's feature table, revision 4, and draw their own badge on a system without it.
- Tests: `python tests/island_preview.py` (the screens on the PC, `--screenshots` refreshes the pictures here) and
  `node tests/island_emu.mjs` (the built image in the emulator).

## Pages that are read

The key help (EXIT held), ABOUT and SYSTEM INFO:

- A key is a white button with a darker lower edge, one for each key (`ISL_Key`). HOLD and X2 are flat yellow badges before it, F before another key is a yellow button.
- What the keys of the page itself do is in a frame at the bottom, with blue buttons (`ISL_KeyBar`), apart from what the page says.
- Words are set by their own widths (`ISL_Text`). In SYSTEM INFO the values end at the right edge; OK is green, MISSING red.
