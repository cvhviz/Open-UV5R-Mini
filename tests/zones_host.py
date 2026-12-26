#!/usr/bin/env python3
"""The zone table reader (src/store/zones.c) on the PC, against tables made here.

    python tests/zones_host.py
"""
import ctypes
import os
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FLASH = bytearray(b'\xFF' * 0x10000)


def crc16(b, crc=0):
    for x in b:
        crc ^= x << 8
        for _ in range(8):
            crc = (crc << 1 ^ 0x1021 if crc & 0x8000 else crc << 1) & 0xFFFF
    return crc


def table(zones):
    """zones: [(name, [channels, 0-based])]"""
    FLASH[0xC000:0xD000] = b'\xFF' * 0x1000
    head = bytearray(64)
    head[:6] = b'MMZ1' + bytes([1, len(zones)])
    struct.pack_into('<H', head, 8, 999)
    names = bits = b''
    for i, (name, members) in enumerate(zones):
        rec = name.encode().ljust(12, b'\0') + struct.pack('<HH', len(members), 0)
        m = bytearray(128)
        for n in members:
            m[n >> 3] |= 1 << (n & 7)
        FLASH[0xC200 + 16 * i:0xC210 + 16 * i] = rec
        FLASH[0xC400 + 128 * i:0xC480 + 128 * i] = m
        names += rec
        bits += bytes(m)
    struct.pack_into('<H', head, 62, crc16(head[:62] + names + bits))
    FLASH[0xC000:0xC040] = head


def channels(filled):
    FLASH[0:999 * 32] = b'\xFF' * (999 * 32)
    for n in filled:
        FLASH[32 * n:32 * n + 4] = bytes.fromhex('00502514')      # 145.25000 MHz


def main():
    out = os.path.join(ROOT, 'build', 'host')
    os.makedirs(out, exist_ok=True)
    dll = os.path.join(out, 'zones.dll')
    subprocess.run(['gcc', '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-fPIC', '-shared', '-DCHANNELS_HOST_TEST',
                    '-DSETTINGS_ENABLE_SAVE=0', '-I', os.path.join(ROOT, 'src')]
                   + [os.path.join(ROOT, 'src', p) for p in ('store/zones.c', 'store/channels.c', 'radio/tones.c')]
                   + ['-o', dll], check=True)
    lib = ctypes.CDLL(dll)
    read = ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint8), ctypes.c_uint32)
    lib.zones_host_read.argtypes = [read]
    reads = 0

    def read_flash(a, buf, n):
        nonlocal reads
        reads += 1
        ctypes.memmove(buf, bytes(FLASH[a:a + n]), n)

    cb = read(read_flash)
    lib.zones_host_read(cb)
    bad = 0

    def check(what, got, want):
        nonlocal bad
        bad += got != want
        print('%-40s %s %s' % (what, 'ok ' if got == want else 'BAD', '' if got == want else (got, want)))

    def name(z):
        b = ctypes.create_string_buffer(13)
        lib.ZONES_Name(z, b)
        return b.value

    channels([0, 5, 9, 500, 998])
    check('blank flash: no zones', lib.ZONES_Check(), 0)
    table([('HOME', [5, 500, 7]), ('TWELVE CHARS', [998]), ('EMPTY', [7])])
    check('three zones', lib.ZONES_Check(), 3)
    check('names', [name(0), name(1)], [b'HOME', b'TWELVE CHARS'])
    check('membership', [bool(lib.ZONES_Has(0, n) & 1) for n in (5, 9, 500)], [True, False, True])
    check('up through a zone, wrapping', [lib.ZONES_Next(0, n, 1) for n in (-1, 5, 500)], [5, 500, 5])
    check('down through a zone, wrapping', [lib.ZONES_Next(0, n, -1) for n in (500, 5)], [5, 500])
    check('from a channel outside the zone', [lib.ZONES_Next(0, 9, 1), lib.ZONES_Next(0, 9, -1)], [500, 5])
    check('one member: stays on it', [lib.ZONES_Next(1, 998, 1), lib.ZONES_Next(1, 998, -1)], [998, 998])
    check('no filled member: -1', [lib.ZONES_Next(2, 0, 1), lib.ZONES_Next(2, -1, -1)], [-1, -1])
    FLASH[0xC400] ^= 1
    check('a changed bitmap fails the CRC', lib.ZONES_Check(), 0)
    table([('HOME', [5])])
    FLASH[0xC200] = 0
    check('an empty name is refused', lib.ZONES_Check(), 0)
    table([('Z%d' % i, [i]) for i in range(24)])
    check('24 zones', lib.ZONES_Check(), 24)
    table([])
    check('a table with no zones', lib.ZONES_Check(), 0)

    channels([0])
    table([('DELETED', range(1, 999))])
    check('zone with deleted members is valid', lib.ZONES_Check(), 1)
    reads = 0
    check('zone with only deleted members', lib.ZONES_Next(0, -1, 1), -1)
    check(f'zone lookup read budget ({reads:,} reads)', reads <= 2 * 999, True)

    # writing (ZONES_Write, ZONES_Member): built again with saving in, the erase and program the test's
    dll2 = os.path.join(out, 'zones_w.dll')
    subprocess.run(['gcc', '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-fPIC', '-shared', '-DCHANNELS_HOST_TEST',
                    '-DSETTINGS_ENABLE_SAVE=1', '-I', os.path.join(ROOT, 'src')]
                   + [os.path.join(ROOT, 'src', p) for p in ('store/zones.c', 'store/channels.c', 'radio/tones.c')]
                   + ['-o', dll2], check=True)
    w = ctypes.CDLL(dll2)
    erase_t = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_uint32)
    prog_t = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint8), ctypes.c_uint32)
    w.zones_host_read.argtypes = [read]
    w.zones_host_write.argtypes = [erase_t, prog_t]
    w.ZONES_Write.argtypes = [ctypes.c_char_p]
    w.ZONES_Write.restype = ctypes.c_bool
    w.ZONES_Member.restype = ctypes.c_bool
    w.STORE_Sector.restype = ctypes.c_void_p
    cut = [None]                                       # programs left before the power goes, or None
    writes = []

    def erase(a):
        if not 0xC000 <= a < 0xD000:
            return -1
        FLASH[a:a + 0x1000] = b'\xFF' * 0x1000
        writes.append(('erase', a))
        return 0

    def prog(a, buf, n):
        if cut[0] is not None:
            if cut[0] == 0:
                return -1
            cut[0] -= 1
        if not 0xC000 <= a < 0xD000:
            return -1
        data = ctypes.string_at(buf, n)
        FLASH[a:a + n] = bytes(x & y for x, y in zip(FLASH[a:a + n], data))
        writes.append(('prog', a, n))
        return 0

    cb_r, cb_e, cb_p = read(read_flash), erase_t(erase), prog_t(prog)
    w.zones_host_read(cb_r)
    w.zones_host_write(cb_e, cb_p)

    def wname(z):
        b = ctypes.create_string_buffer(13)
        w.ZONES_Name(z, b)
        return b.value

    def image(zones):
        sec = bytearray(4096)
        sec[5] = len(zones)
        for i, (name, members) in enumerate(zones):
            sec[0x200 + 16 * i:0x200 + 16 * i + 12] = name.encode().ljust(12, b'\0')
            for n in members:
                sec[0x400 + 128 * i + (n >> 3)] |= 1 << (n & 7)
        return bytes(sec)

    channels([0, 5, 9, 500, 998])
    FLASH[0xC000:0xD000] = b'\xFF' * 0x1000
    writes.clear()
    check('a new table from blank flash', w.ZONES_Write(image([('HOME', [5]), ('NEW', [])])), True)
    check('it reads as two zones', w.ZONES_Check(), 2)
    check('the header written last', writes[-1], ('prog', 0xC000, 64))
    check('an empty zone is kept', [wname(1), w.ZONES_Next(1, -1, 1)], [b'NEW', -1])
    check('member count filled in', struct.unpack_from('<H', FLASH, 0xC20C)[0], 1)
    check('channel 9 into NEW', w.ZONES_Member(1, 9, True), True)
    check('NEW has it, HOME is as it was', [bool(w.ZONES_Has(1, 9) & 1), bool(w.ZONES_Has(0, 5) & 1),
                                            bool(w.ZONES_Has(0, 9) & 1)], [True, True, False])
    check('and its count', struct.unpack_from('<H', FLASH, 0xC21C)[0], 1)
    check('channel 5 out of HOME', w.ZONES_Member(0, 5, False), True)
    check('HOME has no member, still two zones', [bool(w.ZONES_Has(0, 5) & 1), w.ZONES_Check()], [False, 2])
    check('putting in what is in: no write', (writes.clear(), w.ZONES_Member(1, 9, True), writes)[1:], (True, []))
    check('zone past the count refused', w.ZONES_Member(2, 9, True), False)
    check('channel 999 refused', w.ZONES_Member(0, 999, True), False)
    before = bytes(FLASH[0xC000:0xD000])
    bad_name = bytearray(image([('OK', [1]), ('', [2])]))
    check('an empty name refuses the write', w.ZONES_Write(bytes(bad_name)), False)
    bad_name[0x210:0x213] = b'A\0B'
    check('a name not zero padded is refused', w.ZONES_Write(bytes(bad_name)), False)
    bad_name[0x210:0x213] = b'\x01BC'
    check('a name not printable is refused', w.ZONES_Write(bytes(bad_name)), False)
    check('the flash left as it was', bytes(FLASH[0xC000:0xD000]) == before, True)
    tail = bytearray(image([('T', [998])]))
    tail[0x400 + 124] |= 0x80
    tail[0x400 + 127] = 0xFF
    check('bits from 999 on are cleared, not refused', [w.ZONES_Write(bytes(tail)), w.ZONES_Check()], [True, 1])
    # the skip mark: bit 0 of the byte after the member count (ZONES_Skips, ZONES_LeftOut)
    w.ZONES_Skips.restype = ctypes.c_uint32
    w.ZONES_LeftOut.restype = ctypes.c_bool

    def left(skips, zones=3):
        b = ctypes.create_string_buffer(128)
        some = w.ZONES_LeftOut(zones, ctypes.c_uint32(skips), b)
        got = [n for n in range(1024) if b.raw[n >> 3] >> (n & 7) & 1]
        return got if some == bool(got) else (some, got)
    marked = bytearray(image([('A', [0, 5]), ('B', [5, 9]), ('C', [500, 998])]))
    marked[0x200 + 14] = 0xFF
    marked[0x210 + 14] = 0xFE
    marked[0x220 + 15] = 0xFF
    check('a table with a mark is written', [w.ZONES_Write(bytes(marked)), w.ZONES_Check()], [True, 3])
    check('only its bit is kept', [FLASH[0xC20E], FLASH[0xC21E], FLASH[0xC22F]], [1, 0, 0])
    check('the marked zones', [w.ZONES_Skips(3), w.ZONES_Skips(0)], [1, 0])
    check('a channel put in keeps it', [w.ZONES_Member(0, 9, True), w.ZONES_Skips(3)], [True, 1])
    check('and out again', [w.ZONES_Member(0, 9, False), w.ZONES_Skips(3)], [True, 1])
    check('left out: only in the skipped zone', left(1), [0])
    check('two of them: what is in both too', left(3), [0, 5, 9])
    check('all of them', left(7), [0, 5, 9, 500, 998])
    check('none', left(0), [])
    check('a skipped zone past the count', left(8), [])
    sec = bytearray(FLASH[0xC000:0xD000])
    sec[0x200:0x210], sec[0x220:0x230] = sec[0x220:0x230], sec[0x200:0x210]
    sec[0x400:0x480], sec[0x500:0x580] = sec[0x500:0x580], sec[0x400:0x480]
    check('moved: the mark goes along', [w.ZONES_Write(bytes(sec)), w.ZONES_Skips(3), left(w.ZONES_Skips(3))], [True, 4, [0]])
    table([('OLD', [1]), ('TABLE', [2])])
    check('a table from before: no marks', [w.ZONES_Check(), w.ZONES_Skips(2)], [2, 0])
    big = image([('Z%d' % i, [i]) for i in range(24)])
    check('24 zones', [w.ZONES_Write(big), w.ZONES_Check()], [True, 24])
    check('25 refused', w.ZONES_Write(b'\0' * 5 + b'\x19' + b'\0' * 4090), False)
    # a zone deleted: the later ones move down, and the channels are not touched
    chans = bytes(FLASH[0:999 * 32])
    dele = bytearray(image([('A', [0]), ('B', [5]), ('C', [500])]))
    w.ZONES_Write(bytes(dele))
    dele[0x210:0x230] = dele[0x220:0x240]
    dele[0x480:0x500] = dele[0x500:0x580]
    dele[5] = 2
    check('a zone deleted', [w.ZONES_Write(bytes(dele)), w.ZONES_Check(), wname(1)], [True, 2, b'C'])
    check('its members are channels still', [bytes(FLASH[0:999 * 32]) == chans, bool(w.ZONES_Has(1, 500) & 1)],
          [True, True])
    # the power goes partway through: the header is the last write, so the radio sees no table, never a wrong one
    for left in (0, 1):                                # before the body; after the body, before the header
        w.ZONES_Write(image([('A', [0]), ('B', [5])]))
        cut[0] = left
        w.ZONES_Write(image([('A', [0, 5, 9])]))
        cut[0] = None
        check('cut after %d of 2 writes: no table, not a wrong one' % left, w.ZONES_Check(), 0)

    # The sector buffer (STORE_Sector) is the RDS ring on the radio, closed to the FM interrupt until STORE_SectorDone:
    # every way out of ZONES_Member and STORE_Put must give it back. gStoreSectorOut counts takes less returns.
    out_n = ctypes.c_int.in_dll(w, 'gStoreSectorOut')
    w.STORE_Put.argtypes = [ctypes.c_uint32, ctypes.c_char_p]
    check('given back after all of the above', out_n.value, 0)
    w.ZONES_Write(image([('A', [0]), ('B', [5])]))
    check('ZONES_Member: written', [w.ZONES_Member(1, 9, True), out_n.value], [True, 0])
    check('ZONES_Member: nothing to write', [w.ZONES_Member(1, 9, True), out_n.value], [True, 0])
    check('ZONES_Member: refused', [w.ZONES_Member(7, 9, True), w.ZONES_Member(0, 999, True), out_n.value],
          [False, False, 0])
    for left in (0, 1):
        w.ZONES_Write(image([('A', [0]), ('B', [5])]))
        cut[0] = left
        check('ZONES_Member: the program fails after %d of 2' % left, [w.ZONES_Member(1, 9, True), out_n.value],
              [False, 0])
        cut[0] = None
    lo = [False]                                       # the test's erase and program take the channels' sectors too
    spoil = [None]                                     # a byte of the buffer changed during the program

    def erase2(a):
        if lo[0] and a < 0x8000 and not a & 0xFFF:
            FLASH[a:a + 0x1000] = b'\xFF' * 0x1000
            return 0
        return erase(a)

    def prog2(a, buf, n):
        if lo[0] and a + n <= 0x8000:
            if cut[0] == 0:
                return -1
            data = ctypes.string_at(buf, n)
            FLASH[a:a + n] = bytes(x & y for x, y in zip(FLASH[a:a + n], data))
            if spoil[0] is not None and n == 4096:
                buf[spoil[0]] ^= 0x10
            return 0
        return prog(a, buf, n)

    cb_e2, cb_p2 = erase_t(erase2), prog_t(prog2)
    w.zones_host_write(cb_e2, cb_p2)
    channels([0, 5, 9, 500, 998])
    rec = bytes(range(0x40, 0x60))
    sector = bytes(FLASH[0:0x1000])
    check('STORE_Put: the erase refused', [w.STORE_Put(5 * 32, rec), out_n.value, bytes(FLASH[0:0x1000]) == sector],
          [-1, 0, True])
    lo[0] = True
    check('STORE_Put: a slot rewritten', [w.STORE_Put(5 * 32, rec), out_n.value, bytes(FLASH[160:192]) == rec,
                                         bytes(FLASH[0:160]) == sector[:160], bytes(FLASH[192:0x1000]) == sector[192:]],
          [0, 0, True, True, True])
    check('STORE_Put: an empty slot filled in place', [w.STORE_Put(6 * 32, rec), out_n.value], [0, 0])
    cut[0] = 0
    check('STORE_Put: the program fails', [w.STORE_Put(5 * 32, bytes(32)[:31] + b'\xAA'), out_n.value], [-1, 0])
    cut[0] = None
    check('STORE_Put: outside its part', [w.STORE_Put(0x8000, rec), w.STORE_Put(5 * 32 + 1, rec), out_n.value],
          [-1, -1, 0])
    check('STORE_Put: the slot written again', [w.STORE_Put(5 * 32, rec), out_n.value], [0, 0])
    spoil[0] = 3000                                    # not in the record, so the record's read-back cannot see it
    check('STORE_Put: the buffer changed by something else while programming is a failure',
          [w.STORE_Put(5 * 32, bytes(range(0x60, 0x80))), out_n.value], [-1, 0])
    spoil[0] = None
    check('STORE_Put: and good again after', [w.STORE_Put(5 * 32, rec), out_n.value, bytes(FLASH[160:192]) == rec],
          [0, 0, True])

    print('ALL OK' if not bad else '%d FAILED' % bad)
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
