<p><img src="docs/bandit/logo.svg" width="100%" alt="Bandit"></p>

Open firmware for the Baofeng UV-5R Mini, with its own screens, menus and receive sound.

**Built on [Open UV-5R Mini](https://github.com/MegaTheLEGEND/Open-UV5R-Mini) by MegaTheLEGEND and contributors.**
Bandit is a separate version of it, not the official firmware.

| VFO | Receiving | Transmitting | Spectrum |
| --- | --- | --- | --- |
| <img src="docs/island/isl_vfo.png" width="180" alt="VFO"> | <img src="docs/island/isl_rx.png" width="180" alt="Receiving"> | <img src="docs/island/isl_tx.png" width="180" alt="Transmitting"> | <img src="docs/island/isl_scope.png" width="180" alt="Spectrum"> |

| Dual watch | Menu | Settings | FM Radio |
| --- | --- | --- | --- |
| <img src="docs/island/isl_dual_rx.png" width="180" alt="Dual watch"> | <img src="docs/island/isl_menu0.png" width="180" alt="Menu"> | <img src="docs/island/isl_list.png" width="180" alt="Settings"> | <img src="docs/island/app_fm_change.png" width="180" alt="FM Radio"> |

The pictures are drawn on a PC by the firmware's own screen code, with made-up names and levels.

> [!WARNING]
> This is a personal build. There is no support.
> No build is known to be safe to flash: a radio can stop working and may have to be opened to recover it. You flash it
> at your own risk, and you are responsible for what you transmit.

## Instructions

**Hold EXIT on the radio.** On any screen it lists what the keys do there.

| Hold EXIT | Scroll with UP and DOWN |
| --- | --- |
| <img src="docs/keys/help-buttons.png" width="180" alt="The help page on the radio: your buttons"> | <img src="docs/keys/help-hold.png" width="180" alt="The help page on the radio: what a held digit does"> |

All of it on one page, with the menu, FM Radio, SDR and the update mode: **[Using Bandit](docs/KEYS.md)**.

## What is different

- One card for the frequency or channel, a footer for the other side, and the menu as one list with icons
- The spectrum, the voice as a wave or bars, or a signal meter on the main screen
- Signal colors from red, weak, to green, strong
- Banks for channels, a priority channel, and a list of what was heard
- FM Radio with a dial and a full RDS page, SDR and Frequency Copy built in. The weather radio is the WX ALERT app since Bandit 1.25: the seven NOAA channels and their alerts, from [Bandit Apps](https://github.com/cvhviz/UV-5R-Mini-Apps/tree/bandit-catalog)
- A reworked squelch and battery saver
- Receive sound over the cable or Bluetooth for a program on a computer

The full comparison is in [docs/PERSONAL-BUILD.md](docs/PERSONAL-BUILD.md), the screens and keys in
[docs/ISLAND.md](docs/ISLAND.md).

## Bandit Control, the Mac app

Tune the radio, listen to it, record it and read what was said, by cable or Bluetooth. It also updates a radio by cable. It is a
finished app under [Releases](https://github.com/cvhviz/Open-UV5R-Mini/releases), for macOS 26 and later. Its source is not here.

## Radios

| Kind | State |
| --- | --- |
| NRFB, hardware V1.7 | Bandit 1.25, this source, runs on one radio, updated over the cable by the [web installer](https://www.cvhvisuals.com/bandit-install.html) |
| NRF, hardware V1.7 | Tested on the PC only. No Bandit has ever run on one |
| NRF, hardware V1.0 | The same file since Bandit 1.18. Tested on the PC only. No Bandit has ever run on one |

Which kind a radio is: [Which radio](docs/OFFICIAL-README.md#which-radio).

The finished files, one for each kind, are under [Releases](https://github.com/cvhviz/Open-UV5R-Mini/releases). They update a radio that
already runs Open UV-5R Mini or Bandit. Neither is for the other kind.

## The Open UV-5R Mini website

The website builds and installs the official firmware, not Bandit. Its remote cannot show Bandit's screen, because Bandit
does not send the picture of it.

## Building

`make nrfb` or `make`, with the tools in [docs/BUILDING.md](docs/BUILDING.md). JieLi's libraries have to be fetched once with
`tools/sdk/fm_libs.sh`; without them the build leaves out FM Radio and Bluetooth. Read [docs/TESTING.md](docs/TESTING.md)
before a build goes near a radio. Baofeng's stock firmware is not in this repository.
A finished `.ufw` file holds Baofeng's loader, so it is not for passing on.

## Credit and license

The base is the work of [MegaTheLEGEND and the Open UV-5R Mini contributors](https://github.com/MegaTheLEGEND/Open-UV5R-Mini);
their README is kept in [docs/OFFICIAL-README.md](docs/OFFICIAL-README.md). The layout of the main screen follows that of
[WaveX Mini](https://wavexradio.com/uv5rmini/try). None of its code, icons or fonts are used, and Bandit is not connected with
it or with Baofeng.

[MIT with the Commons Clause](LICENSE.md): you may use, change and share this with credit and a link to the original
repository. You may not sell it. Third-party parts keep their own licenses ([docs/THIRD-PARTY.md](docs/THIRD-PARTY.md)).
