#!/usr/bin/env python3
"""Writes gamecode_bridge.S: what the app and game code that is compiled later may use of each other.
make-bridge.py <nm> <needs.txt> <out.S> <object of the port...>
needs.txt has the app's symbols that recompiled code uses. The rest comes from the port's objects: a game function
that they use gets a stand-in, and one that they define takes the place of the game's own."""
import re, subprocess, sys
nm, needs, out, *objects = sys.argv[1:]
GAME = re.compile(r'^((__imp__)?sub_[0-9A-F]{8}|_Z19GetRecompiledModulev)$')
defined, used = set(), set()
for line in subprocess.run([nm, '-g', *objects], capture_output=True, text=True, check=True).stdout.splitlines():
    part = line.split()
    if len(part) >= 2 and GAME.match(part[-1]):
        (used if part[-2] == 'U' else defined).add(part[-1])
used -= defined
exports = sorted(set(open(needs).read().split()) | defined)
with open(out, 'w') as f:
    f.write('.text\n')
    for n in sorted(used):
        f.write(f'.globl {n}\n.hidden {n}\n.type {n},@function\n{n}: jmp *eden_slot_{n}(%rip)\n')
    f.write('.data\n.balign 8\n')
    for n in sorted(used): f.write(f'eden_slot_{n}: .quad 0\n')
    f.write('.section .rodata.str1.1,"aMS",@progbits,1\n')
    for n in sorted(set(exports) | used): f.write(f'eden_name_{n}: .asciz "{n}"\n')
    f.write('.section .data.rel.ro,"aw",@progbits\n.balign 8\n')
    for table, rows in (('eden_exports', [(n, n) for n in exports]), ('eden_imports', [(n, 'eden_slot_' + n) for n in sorted(used)])):
        f.write(f'.globl {table}\n.hidden {table}\n{table}:\n')
        for n, target in rows: f.write(f'.quad eden_name_{n}, {target}\n')
        f.write(f'.globl {table}_end\n.hidden {table}_end\n{table}_end:\n')
    f.write('.section .note.GNU-stack,"",@progbits\n')
print(f'{len(exports)} exports ({len(defined)} replace game functions), {len(used)} stand-ins')
