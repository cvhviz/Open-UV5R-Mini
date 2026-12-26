#!/usr/bin/env python3
"""An app module's api_count: the last system entry it was built against, plus one.

    python tools/modstamp.py --def src/module/modules.def --baseline tools/api.baseline --bin build/mod/weather.bin build/src/app/weather.o ...

The Makefile runs it after a module is linked: the module's objects, then its .bin. src/module/module.ld used to stamp
every module with the system's whole API_COUNT, so an app that calls one function was said to need all 208 and a radio
one release older refused it. Now it says what it uses, and the loader's check (api_major == API_MAJOR &&
api_count <= API_COUNT) lets it run there.

It counts both kinds (tools/api.baseline):
  functions  the entry's index plus one;
  variables  the number of functions the system had when the variable appeared (the loader counts functions, so that is
             the only way a variable can ask for a system new enough to have room for it);
  anything else  the whole API_COUNT: a name this tool cannot place may be anything, and guessing low would put an app
             on a system that has not got what it uses.

The objects are read, not the linked image: the linker resolves a call to a jump-table entry to the address in api.ld,
and the name of the function it was is only in the objects' symbol tables (which is why this is a step of its own).
The .bin's header (.head in module.ld) has api_count at bytes 6-7, little endian.

    --names a,b,c       instead of objects: what the module calls, for tests
    --defined a,b       names the module itself defines (its other files), for --names
    --print             say what it found
    --shortcuts A,B     the names BUTTON MAP offers of the app (#define APP_SHORTCUTS, up to 4; tools/mkapi.py puts it in
                        modules.mk): their count in the header's byte 35 and the names in its modes area, as
                        web/lib/userapp.js does for an app of the external flash
"""
import os
import struct
import sys

SHT_SYMTAB = 2
SHN_UNDEF = 0


def api_index(def_path, base_path):
    """-> (the entry a symbol name means, the count a variable needs, how many entries the system has)."""
    names, index = [], {}
    for ln in open(def_path, encoding='utf-8'):
        w = ln.split('#')[0].split()
        if not w or w[0] != 'fn':
            continue
        name, _, target = w[1].partition('=')   # fn NAME=TARGET: TARGET is what the module's objects call
        index[target or name] = index[name] = len(names)
        names.append(name)
    var_req = {}
    if base_path and os.path.exists(base_path):
        for ln in open(base_path, encoding='utf-8'):
            w = ln.split('#')[0].split()
            if w and w[0] == 'var' and len(w) == 4:
                var_req[w[1]] = int(w[3])
    return index, var_req, len(names)


def elf_symbols(path):
    """-> (the names the file uses and does not define, the names it defines). ELF32, as pi32v2's clang writes it."""
    with open(path, 'rb') as f:
        data = f.read()
    if data[:4] != b'\x7fELF':
        raise SystemExit('%s: not an ELF file' % path)
    shoff, = struct.unpack_from('<I', data, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from('<HHH', data, 0x2E)
    head = [struct.unpack_from('<IIIIIIIIII', data, shoff + i * shentsize) for i in range(shnum)]
    used, defined = [], []
    for s in head:
        if s[1] != SHT_SYMTAB:
            continue
        off, size, link, entsize = s[4], s[5], s[6], s[9]
        str_off = head[link][4]
        entsize = entsize or 16
        for i in range(size // entsize):
            name_off, = struct.unpack_from('<I', data, off + i * entsize)
            shndx, = struct.unpack_from('<H', data, off + i * entsize + 14)
            if not name_off:
                continue
            end = data.index(b'\0', str_off + name_off)
            name = data[str_off + name_off:end].decode('ascii', 'replace')
            (used if shndx == SHN_UNDEF else defined).append(name)
    return used, defined


def count(called, defined, index, var_req, api_count):
    """What the module needs: 0 for nothing (it runs on any system), else the highest of what it uses."""
    need = 0
    for n in called:
        if n in defined:
            continue                     # one of the module's own files
        if n in index:
            need = max(need, index[n] + 1)
        elif n in var_req:
            need = max(need, max(1, var_req[n]))
        else:
            need = api_count             # cannot place it: say the whole table
    return need


def main():
    a = sys.argv[1:]
    if '--def' not in a:
        raise SystemExit(__doc__)
    index, var_req, api_count = api_index(a[a.index('--def') + 1], a[a.index('--baseline') + 1] if '--baseline' in a else None)
    defined = a[a.index('--defined') + 1].split(',') if '--defined' in a else []
    if '--names' in a:
        called = [n for n in a[a.index('--names') + 1].split(',') if n]
    else:
        called, defined = [], list(defined)
        for p in a:
            if p.endswith('.o') or p.endswith('.obj'):
                u, d = elf_symbols(p)
                called += u
                defined += d
    n = count(called, defined, index, var_req, api_count)
    if '--bin' not in a:
        print(n)
        return 0
    bin_path = a[a.index('--bin') + 1]
    with open(bin_path, 'r+b') as f:
        head = f.read(8)
        if head[:4] != b'MOD1':
            raise SystemExit('%s: not a module image' % bin_path)
        f.seek(6)
        f.write(struct.pack('<H', n))
        if '--shortcuts' in a:
            names = a[a.index('--shortcuts') + 1].split(',')
            text = b''.join(x.encode('ascii') + b'\0' for x in names)
            if len(names) > 4 or len(text) > 19 or not all(names):
                raise SystemExit('%s: APP_SHORTCUTS: up to 4 names, 18 characters in all with one more for each' % bin_path)
            f.seek(35)
            f.write(bytes([len(names)]))
            f.seek(44)
            f.write(text.ljust(20, b'\0'))
    if '--print' in a:
        print('%s: api_count %d' % (bin_path, n))
    return 0


if __name__ == '__main__':
    sys.exit(main())
