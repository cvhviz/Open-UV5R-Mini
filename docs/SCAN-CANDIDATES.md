# Shorter checks for silent FM scan candidates

An RSSI hit is a reason to check a channel, not proof that usable audio is present. The fast scanner
already separates quick level probes from full candidate checks. A candidate whose hardware squelch
never opens used to consume 300 ms even when it remained silent.

FM candidates start with a 120 ms check. Any observed hardware carrier promotes that check to the
300 ms budget without restarting its elapsed timer; that promotion survives a fading carrier.
A real carrier with an RX tone retains the additional 400 ms tone allowance. Audio opening
wins over timeout. AM, USB and broadcast FM retain 300 ms. Probe settling, the level gate and frequency
steps are unchanged. There is no per-channel history, flash write or new setting.

Changes of 2026-12-21 (scan audit):

| What | Before | Now |
| --- | --- | --- |
| A hit at least 12 dB over the squelch's open level (`HIT_SURE`) and at least 4 dB over the band's noise average (`RADIO_ProbeSure`) | 120 ms like any FM hit | Up to the whole 300 ms, since the chip's squelch bit may show late. At 120 ms, with no carrier seen, the level is looked at once more (`SCAN_SureDue`, `RADIO_ProbeStill`): under the open level it was a crack of static and the candidate is left there. Where the noise itself stands that far over the open level (issue 23) such looks stop being sure once the average has learned it, about two looks for each dB. Any other hit keeps 120 ms |
| A candidate on which a carrier was seen | Left when the time was up | Also not left before three squelch readings were taken, counted from the one that saw the carrier (`SCAN_READS` in `src/radio/scan.c`). The receiver opens on three readings in a row and a tick takes one reading, so two ticks of 150 ms used up the 300 ms with two readings |
| A hit left without the receiver opening | Counted in the noise average like every look | Reported as noise (`RADIO_ProbeMiss`): it raises the band's noise average by one step. Also when the chip's squelch bit showed on it for a tick or two. Only a carrier on a channel with a receive tone stays out of the average: that is a signal shut out by its tone |
| Squelch 0 | Tuned in full at each hop with a 60 ms listen, and the scan took the always open audio for a signal | The level look as for squelch 1, then the same check; the chip's own squelch says whether a signal is there, with squelch 1's thresholds in `REG_78` (`squelch_levels`) and three readings in a row to stop a moving scan. Not seen on a radio: see `testing.md` |
| A build without the fast sweep (`FAST_SCAN=0`) | 60 ms a hop | The same |

Change of 2026-12-22 (Island edition): noise far over the open level on every frequency. A radio beside a computer
read about -83 dBm all over VHF at squelch 1 and scanned about 7 steps a second. Four hits in a row left as noise,
within 12 dB of each other, now set the band's noise average to the lowest of them (`HIT_RUN`, `HIT_SPREAD`), and the
rule "12 dB over the open level is always a hit" holds only while the average is under the open level. A signal less
than 4 dB over such noise is passed by the scan.

With that change the same radio passed about 14 channels a second and still stopped about 290 ms on many empty ones
(read over the cable). Where the noise average is at or over the open level, a hit now also needs two more readings, 2 ms
apart, that stand 4 dB over the average. A hit gets the 300 ms only when it is 12 dB over the open level or the noise
average, whichever is higher, and `RADIO_ProbeStill` compares with the noise in the same way. Where the noise is under
the open level nothing changed.

This follows the quick-probe/longer-confirmation approach used by
[UV-K1/K5 V3 firmware](https://github.com/armel/uv-k1-k5v3-firmware-custom/blob/f8dc1c4e4a01508ddcb2b92ed6f4860a06a205e6/App/app/chFrScanner.c#L1013-L1017).
That project's optional faster channel scan uses 90 ms and
[notes missed signals around 60 ms or below](https://github.com/armel/uv-k1-k5v3-firmware-custom/blob/f8dc1c4e4a01508ddcb2b92ed6f4860a06a205e6/App/app/chFrScanner.c#L1169-L1173).
Our 120 ms leaves a larger initial window while retaining longer confirmation for carriers.
This is a design comparison, not proof of equivalent sensitivity or a recovered Icom scan algorithm.
No code from another firmware is included.

The rejected-candidate budget is 180 ms shorter (60%). In an NRF fork carrying the 120 ms change, one user
reported approximately seven seconds for roughly 100 memories and said it seemed faster. That is an
informal full-pass observation, not a controlled before/after test or evidence that weak signals cannot
be missed.

Known limits:

- A weak signal (under 12 dB over the open level) whose squelch bit first shows later than 120 ms after the full
  tune is still passed on every lap. In the emulator the boundary is between 125 and 130 ms. How long a real
  BK4819 takes at threshold level has not been measured; the 120 ms window for weak hits was left as it is until
  it has been.
- The level gate itself (a look must read within 2 dB under the open level) and the look's filter width are
  unchanged.
- A tone channel is left about 700 ms after the carrier was seen if the tone has not been detected.
- Weak/fading FM, correct/wrong CTCSS/DCS, antenna conditions and NRFB reception need hardware comparison before
  treating this timing as validated for all conditions. The change affects dwell, not frequency/channel resolution.

`python tests/scan_candidate_host.py --sanitize` executes the production app scheduler and scan timer
with controlled receiver events: mode eligibility, carrier at the short deadline, fading, tone/audio
arrival, full wrong-tone budget, resume modes, skip/restart, a strong hit, slow ticks, squelch 0, a start and a
sweep under a transmission, SEARCH started on an open squelch, and FAST_SCAN on/off. `python tests/radio_host.py`
has the level look and its noise average. Target sizes and platform limitations are recorded in `testing.md`.
