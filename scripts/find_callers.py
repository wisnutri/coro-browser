#!/usr/bin/env python3
"""Shows which code in a program uses an imported function.

Usage: find_callers.py PROGRAM FUNCTION
"""
import re
import struct
import sys

import capstone
import numpy
import pefile


def main():
    path, wanted = sys.argv[1:3]
    pe = pefile.PE(path, fast_load=True)
    pe.parse_data_directories(directories=[
        pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_IMPORT'],
        pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT'],
        pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_EXCEPTION']][:2])
    base = pe.OPTIONAL_HEADER.ImageBase
    imports = {}
    for kind in ('DIRECTORY_ENTRY_IMPORT', 'DIRECTORY_ENTRY_DELAY_IMPORT'):
        for library in getattr(pe, kind, []):
            for f in library.imports:
                imports[f.address - base] = (f.name or b'?').decode()
    slots = {rva for rva, name in imports.items() if name == wanted}
    print('import slots', [hex(s) for s in slots])
    image = pe.get_memory_mapped_image(max_virtual_address=1 << 30)

    # Function table: start, end, unwind info.
    directory = pe.OPTIONAL_HEADER.DATA_DIRECTORY[3]
    table = numpy.frombuffer(image, '<u4', directory.Size // 12 * 3, directory.VirtualAddress).reshape(-1, 3)

    def function(rva):
        i = int(numpy.searchsorted(table[:, 0], rva, 'right')) - 1
        return (int(table[i, 0]), int(table[i, 1])) if i >= 0 and rva < table[i, 1] else None

    code = [(s.VirtualAddress, s.Misc_VirtualSize) for s in pe.sections if s.Characteristics & 0x20000000]

    def references(target):
        found = []
        for start, size in code:
            for shift in range(4):
                count = (size - shift) // 4
                values = numpy.frombuffer(image, '<i4', count, start + shift).astype('i8')
                places = start + shift + 4 * numpy.arange(count, dtype='i8')
                found += places[values + places + 4 == target].tolist()
        return sorted(found)

    def text(rva):
        raw = image[rva:rva + 240]
        for pattern, encoding in ((rb'(?:[\x20-\x7e]\x00){4,}', 'utf-16le'), (rb'[\x20-\x7e]{5,}', 'ascii')):
            match = re.match(pattern, raw)
            if match:
                return match[0].decode(encoding)
        return None

    engine = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)

    def show(rva, depth, seen):
        area = function(rva)
        if not area or area in seen or depth > 3:
            return
        seen.add(area)
        start, end = area
        print('  ' * depth + f'function {start:#x}-{end:#x} (size {end - start})')
        for i in engine.disasm(image[start:end], start):
            match = re.search(r'\[rip ([+-]) (0x[0-9a-f]+|\d+)\]', i.op_str)
            if not match:
                continue
            target = i.address + i.size + int(match[1] + match[2], 0)
            what = imports.get(target) or (i.mnemonic == 'lea' and text(target))
            if what:
                print('  ' * depth + f'    {i.address:#x} {i.mnemonic} {what!r}')
        callers = [p for p in references(start) if image[p - 1] in (0xe8, 0xe9) or image[p - 3:p - 1] in (b'\x48\x8d', b'\x4c\x8d')]
        print('  ' * depth + f'    referenced from {[hex(c) for c in callers[:12]]} ({len(callers)})')
        for caller in callers[:4]:
            show(caller, depth + 1, seen)

    for slot in slots:
        places = references(slot)
        print('uses', [hex(p) for p in places])
        for place in places:
            if function(place):
                show(place, 0, set())
                continue
            thunk = place - 2
            print(f'no function at {place:#x}, bytes {image[place - 8:place + 8].hex(" ")}')
            calls = references(thunk)
            print(f'thunk {thunk:#x} used from', [hex(c) for c in calls])
            for call in calls:
                show(call, 0, set())


if __name__ == '__main__':
    main()
