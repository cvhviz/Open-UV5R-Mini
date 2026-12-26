#!/usr/bin/env python3
"""Beeps over broadcast FM: the FM interrupt mixes a key beep or a warning into the station, the station ducked under
it, and leaves the station's samples as they were when no beep plays (tests/fmmix_host.c).

    python tests/fmmix_host.py [--sanitize]

Cuts out of src/platform/jl_sdk/fmrx.c the key beeps (from their heading to FMRX_Beeping, as tests/beep_host.py does)
into build/fmmix-host/beep.inc, and the FM interrupt's own sample loop (fm_sample_output_handler's locals, and its
resample, volume, mix and clamp) into fmblock.inc, and runs them over made-up station audio.

Also checks in the source that the mix comes before the one clamp, that fm_mix is in the FM RAM code, that fm_beep
writes the note with interrupts held, that FMRX_Close clears the mix, and that only FMRX_Beep's sounds take it.
"""
from pathlib import Path
import os
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/fmmix-host'
OUT.mkdir(parents=True, exist_ok=True)
fmrx = (ROOT / 'src/platform/jl_sdk/fmrx.c').read_text()
radio = (ROOT / 'src/radio/radio.c').read_text()
app = (ROOT / 'src/app/app.c').read_text()


def function(name, src):
    match = re.search(r'^.*\b' + name + r'\([^\n]*\)\s*(?:/\*.*\*/)?\n\{', src, re.M)
    assert match, name
    return src[match.start():src.index('\n}', match.end()) + 2] + '\n'


# the key beeps, as beep_host.py cuts them; no RAM section on the host (Mach-O wants another form)
start = fmrx.index('key beeps */\n') + len('key beeps */\n')
end = fmrx.index('bool FMRX_Beeping(void)')
beep = fmrx[start:fmrx.index('\n', end) + 1]
beep = beep.replace('__attribute__((section(".ramfunc.fm"), noinline))', '__attribute__((noinline))')
(OUT / 'beep.inc').write_text(beep)

# the interrupt's sample loop: its locals, then from the frame count to the peak
handler = function('fm_sample_output_handler', fmrx)
body = handler[handler.index('{\n') + 2:]
locals_ = body[:body.index('\n\n')]
assert 'int32_t vol = (int32_t)s_vol * (int32_t)s_vol;' in locals_, locals_
loop = body[body.index('\ts_st.frames += frames;\n'):body.index('\ts_st.peak = peak;\n') + len('\ts_st.peak = peak;\n')]
# the station's sound for Listen, before the volume: its own part of the file
lis = fmrx[fmrx.index('static void (*volatile s_lis)'):fmrx.index('/* Called by JieLi\'s FM interrupt with the demodulated audio:')]
lis = lis.replace('__attribute__((section(".ramfunc.fm")))', '')
assert loop.index('lis_put(y);') < loop.index('y = y * vol / 160;') and 'if (s_lis)\n\t\t\t\tlis_put(y);' in loop
opens = function('FMRX_Open', fmrx)   # Listen lets go of the converter before the receiver is started
assert opens.index('AUDIO_Release();') < opens.index('FMRX_Close();') < opens.index('fm_inside_on();')
(OUT / 'fmblock.inc').write_text(lis + 'static void fm_block(int16_t *buf, int len)\n{\n' + locals_ + '\n' + loop + '}\n')

# the mix: after the volume, before the one clamp; nothing else when no beep plays
assert 'y = y * vol / 160;\n\t\t\tif (s_fmix)\n\t\t\t\ty = fm_mix(y);\n\t\t\tif (y > 32767)' in loop
assert loop.count('32767') == 2 and loop.count('fm_mix') == 1
# in the interrupt's RAM code, as the handler; the generator inline in it (no call into the flash)
assert re.search(r'^__attribute__\(\(section\("\.ramfunc\.fm"\), noinline\)\) static int32_t fm_mix\(int32_t y\)\n\{',
                 fmrx, re.M)
mix = function('fm_mix', fmrx)
assert 'beep_sample(true)' in mix and 'beep_sin(' not in mix
sample = function('beep_sample', fmrx)
assert 'static inline __attribute__((always_inline)) int16_t beep_sample(bool isr)' in sample
assert 'static inline __attribute__((always_inline)) int32_t beep_sin_at(uint32_t ph)' in fmrx
assert '(isr ? beep_sin_at(ph) : beep_sin(ph))' in sample
assert 'b[i] = beep_sample(false);' in function('beep_fill', fmrx)
# the note written with interrupts held: IRQ_Save before the first write, IRQ_Restore after the last
fmb = function('fm_beep', fmrx)
held = fmb[fmb.index('was = IRQ_Save();'):fmb.index('IRQ_Restore(was);')]
for w in ('s_bseq = 0;', 'lvl = fm_level_on(lvl);', 'beep_note(hz, 0, ms);', 's_blvl =', 's_dhold = DUCK_HOLD;',
          's_fmix = true;'):
    assert w in held, w
assert held.index('fm_level_on(') < held.index('beep_note(')   # it reads the note still playing
# a stop, a cancel over FM and the stall guard's clear write the interrupt's state held too
end_ = function('beep_soft_end', fmrx)
assert end_.index('IRQ_Save();') < end_.index('s_bleft = s_bedge;') < end_.index('IRQ_Restore(was);')
assert 'beep_soft_end();' in function('FMRX_BeepCancel', fmrx)
watch = function('fm_watch', fmrx)
assert watch.index('IRQ_Save();') < watch.index('fm_mix_clear();') < watch.index('IRQ_Restore(was);')
assert fmb.count('IRQ_Save') == 1 and fmb.count('IRQ_Restore') == 1
assert held.count('FM_BARRIER();') == 2 and 'IRQ_Save();\n\tFM_BARRIER();' in fmb and 'FM_BARRIER();\n\tIRQ_Restore(was);' in fmb
assert '#define FM_BARRIER() __asm__ volatile("" ::: "memory")' in fmrx
# FMRX_Close clears it; only FMRX_Beep starts it (END BEEP and the sent tones still need the BK4819)
assert 'fm_mix_clear();' in function('FMRX_Close', fmrx)
assert fmrx.count('fm_beep(') == 2 and 'return fm_beep(hz, ms);' in function('FMRX_Beep', fmrx)
assert 'if (fm_station())\n\t\treturn true;' in function('FMRX_BeepSeq', fmrx)   # END BEEP: not as one beep
assert 'if (s_open && !s_beep)\n\t\treturn false;' in function('beep_start', fmrx)
assert 'return beep_start(n->hz, 0, n->ms, n, count);' in function('FMRX_BeepSeq', fmrx)
assert 'return beep_start(hz1, hz2, ms, 0, 0);' in function('FMRX_Tone2', fmrx)
# radio.c asks the DAC first, before the parked BK4819; the key beep is known by its pitch and length
b = function('beep', radio)
assert b.index('gRadioBeepHook(hz, ms)') < b.index('s_parked')
assert 'void RADIO_KeyBeep(void) { beep(RADIO_KEY_BEEP_HZ, RADIO_KEY_BEEP_MS,' in radio
assert 'return FMRX_Beep(hz, ms);' in function('beep_hook', app)
# the VOX guard sees a beep over FM too
assert 'sound = sound || FMRX_Beeping();' in app

flags = ['-fsanitize=address,undefined'] if '--sanitize' in sys.argv else []
exe = OUT / ('fmmix_host' + ('.exe' if os.name == 'nt' else ''))
subprocess.run([os.environ.get('CC', 'gcc'), '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                '-Wno-unused-function', *flags, '-I', str(OUT), str(ROOT / 'tests/fmmix_host.c'), '-o', str(exe),
                '-lm'], check=True)
sys.exit(subprocess.run([str(exe)]).returncode)
