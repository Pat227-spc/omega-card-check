#!/usr/bin/env python3
"""harmless.py ELF OURS.txt: the finished card check must hold no code that could harm a card. Reads the machine code of our own functions (card.o, main.o, disk.o)
and fails when a value stored to the card is a flash erase, program or buffer command, or when the FPGA's flash register is named."""
import re, subprocess, sys
raw = subprocess.run(['arm-none-eabi-objdump', '-d', sys.argv[1]], capture_output=True, text=True).stdout
ours = set(open(sys.argv[2]).read().split()); fn = None; F = {}
for l in raw.splitlines():
    m = re.match(r'^([0-9a-f]{8}) <([^>]+)>:', l)
    if m: fn = m.group(2); F.setdefault(fn, []); continue
    if fn: F[fn].append(l)
bad = []; ids = []
def loaded(t):   # the constants a function loads: words named by a pc-relative ldr, not the jump tables that lie between them
    at = {m.group(1): int(m.group(2), 16) for l in t for m in [re.match(r'\s*([0-9a-f]+):\s.*\.word\s+0x([0-9a-f]{8})', l)] if m}
    return {at[a] for l in t for a in re.findall(r'\bldr\w*\s.*\[pc,.*\(([0-9a-f]+) <', l) if a in at}
for f, t in F.items():
    s = '\n'.join(t); words = loaded(t)
    if f not in ours:   # the C library and libgba: they know no card address
        if any(0x08000000 <= w < 0x0A000000 for w in words): bad.append(f'{f}: a card address in library code')
        continue
    if any(0x09680000 <= w < 0x096A0000 for w in words): bad.append(f'{f}: the FPGA flash register')
    unlock = any(w in (0x08000AAA, 0x09000AAA, 0x0AAA, 0x0554, 0x08000554, 0x09000554) for w in words) or '#2730' in s or '#1364' in s
    imm = {int(x) for x in re.findall(r'mov[s]?\s+\w+, #(\d+)', s)}
    if unlock:
        ids.append(f)
        for v, what in ((0x80, 'erase'), (0x30, 'erase'), (0xA0, 'program'), (0x25, 'buffer write'), (0x29, 'buffer write'), (0x10, 'chip erase'), (0x60, 'lock'), (0x40, 'lock'), (0xC0, 'protection')):
            if v in imm: bad.append(f'{f}: command {v:02X} ({what}) next to the unlock address')
if not any(0x09880000 <= w < 0x0988FFFF or 0x09FE0000 == w for f in ours if f in F for w in loaded(F[f])): bad.append('the check is blind: it does not see the page register the program certainly uses')
if len(sys.argv) > 3:   # the tiny game: apart from its own place it names no card address (it gets the EEPROM's from the card check) but the register for the save memory's page and what unlocks it
    raw = subprocess.run(['arm-none-eabi-objdump', '-d', sys.argv[3]], capture_output=True, text=True).stdout
    far = [w for w in re.findall(r'\.word\s+0x([0-9a-f]{8})', raw) if 0x08001000 <= int(w, 16) < 0x10000000 and int(w, 16) not in (0x08020000, 0x08040000, 0x09FE0000, 0x09FC0000, 0x09C00000) and not 0x0E000000 <= int(w, 16) < 0x0E010000]
    if far or '<game>:' not in raw: bad.append(f'the tiny game names card addresses {far}')
print(f'harmless: {len(F)} functions; talk to a flash chip: {ids or "none"} (read the ID only)' + ('' if not bad else ' - NOT HARMLESS: ' + '; '.join(bad)))
sys.exit(bool(bad) or not set(ids) <= {'chip_word', 'lock_word'} or 'chip_word' not in ids)
