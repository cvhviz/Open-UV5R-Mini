# Using Bandit

## Hold EXIT

**Hold EXIT on any screen and the radio lists what its keys do there.** UP and DOWN scroll the list, EXIT goes back. It is the
same in every app, and it works with the keys locked. Only on an app's row under Utilities does holding EXIT ask to delete the app
instead.

| Hold EXIT on the main screen | Held digits | Further down | After F |
| --- | --- | --- | --- |
| <img src="keys/help-buttons.png" width="180" alt="The help page: your buttons"> | <img src="keys/help-hold.png" width="180" alt="The help page: what a held digit does"> | <img src="keys/help-more.png" width="180" alt="The help page: squelch and short presses"> | <img src="keys/help-after-f.png" width="180" alt="The help page: keys after F"> |

A yellow badge says how to press: HOLD for half a second, X2 twice, F the `#` key first. "F then 1" is `#`, let go, then 1.

## Main screen

| Key | Press | Hold it, or F then the key |
| --- | --- | --- |
| 0 to 9 | Type a frequency, or a channel's number in channel mode | See the next rows |
| 1 | | Next tuning step |
| 2 | | The other side, as A/B |
| 3 | | VFO or channels, as V/M |
| 4 | | FREQ COPY |
| 5 | | SDR |
| 6 | | Power, low or high |
| 7 | | VOX on or off (F then 7 only) |
| 8 | | The next view |
| 9 | | Monitor on or off |
| 0 | | FM Radio |
| UP, DOWN | Next channel, or one step | F then UP or DOWN: squelch |
| `*` | Wide or narrow. The decimal point while you type | Hold for 1 second: key lock |
| `#` | F, for the next key | F lock: F stays on until `#` or EXIT |
| MENU | The menu | Hold: Heard |
| EXIT | Drops what you typed | Hold: this help |
| A/B | The other side | Hold: the next view. F then A/B: reverse |
| V/M | VFO or channels | Hold: Banks. F then V/M: the channel into the VFO |

| Button | As it comes |
| --- | --- |
| `=` | FREQ COPY |
| `=` twice | Scan |
| `=` held | Monitor, while you hold it. The 1750 Hz tone while you transmit |
| LAMP | The flashlight: on, strobe, off |

These, and holding A/B, V/M or MENU, can be set to something else: MENU, Settings, System, Button Map. Bandit Control has the same list in its settings.

**PTT.** With one side on the screen, PTT-A sends on that side and PTT-B on the other. With both sides on the screen, PTT-A sends on
A and PTT-B on B.

**A dark screen.** The first key only lights it, and the next one acts. PTT always sends at once.

## While it scans

| Key | |
| --- | --- |
| UP, DOWN | Go on that way, also from a signal it stopped on |
| 0 | Skip what it stopped on. Held: skip its whole bank |
| 1 | Undo the skips |
| Any other key but LAMP and `#` | Stop |

## The menu

| The menu | Hold EXIT in it |
| --- | --- |
| <img src="keys/menu.png" width="180" alt="The menu"> | <img src="keys/help-menu.png" width="180" alt="The help page of the menu"> |

| Key | |
| --- | --- |
| UP, DOWN | Move |
| 1 to 9 | Open the row with that number |
| MENU | Open, or set |
| EXIT | One step back |

Channel has what belongs to the frequency or channel: tones, shift, power, saving it. Utilities has the apps: FM Radio,
Banks, SDR, Theme and Channels, and the Bandit Apps installed. Settings has the rest: Transmit, Display/Sound, Power, Battery, System and About.

## Apps

| FM Radio | |
| --- | --- |
| UP, DOWN | Tune |
| 0 to 9 | Type a frequency |
| `=` | Seek on or off |
| A/B | The next view: bars, dial, RDS |
| MENU | The menu |
| EXIT | Back, or leave |

| WX ALERT (a Bandit App since 1.25, in Weather's place) | |
| --- | --- |
| 1 to 7 | The channel |
| UP, DOWN | The next one |
| `*` | The strongest |
| MENU | The alerts heard; `0` there clears them |
| 0 | Listen after EXIT, on or off |
| EXIT | Back, or leave |

| SDR | It only receives |
| --- | --- |
| UP, DOWN | The cursor, or tune |
| 4, 6 | Move along the band, or fine tune |
| 2, 8 | Zoom in, zoom out |
| 5 | Center on the cursor |
| 7, 9 | The signal before, the next signal |
| MENU | Listen, and stop listening |
| A/B | The next view: the band, a list, one level |
| 0 | FM, AM and the other modes |
| 3 | Listen to signals by itself |
| `*` | Set the squelch by itself |
| V/M | Save it as a channel |
| `=` | Type a frequency |
| F then 4 or 6 | The band before, the next band |
| F then 3 | Skip a frequency, or not any more |
| EXIT | Leave, with the VFO as it was |

| FREQ COPY | Hold another radio close and press its PTT |
| --- | --- |
| `#` | Which band it looks in: UHF, VHF, 350 |
| MENU | Save it, to the VFO or a channel |
| `*`, UP, DOWN | Copy again |
| 0 | The tone on the VFO's frequency |
| EXIT | Back |

| Banks | |
| --- | --- |
| 0 to 9 | Use that bank. 0 is all channels |
| UP, DOWN, MENU | Move, and use it |
| V/M | Its channels |
| `*` | Add, rename, skip, delete, undo |

| Channels | |
| --- | --- |
| UP, DOWN, 0 to 9 | Move, or go to a number |
| MENU | Use it |
| V/M | Its banks, or all channels |
| `*` | Name, scan, banks, delete, undo |

| Heard | Who was heard, the newest first |
| --- | --- |
| UP, DOWN, MENU | Move, and tune there |
| 0 | Clear the list |

## PTT-A and PTT-B the wrong way round

Radios of hardware V1.0 have the two buttons wired the other way round. Bandit puts that right by itself since 1.18. If yours still
sends on the wrong side: MENU, Settings, System, Swap PTT.

<img src="keys/swap-ptt.png" width="180" alt="Swap PTT in the System settings">

## Putting firmware on it

Update mode, for an install over the cable: switch the radio off, hold PTT-A and `=`, and switch it on. Let go when it says UPDATE. On
hardware V1.0 it is PTT-B and `=`. An update of a radio that runs already needs none of this: it asks on its own screen, and MENU
says yes.

Everything in more detail: [Keys and apps](PERSONAL-BUILD.md#keys-and-apps).
