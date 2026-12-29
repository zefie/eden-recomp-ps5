#!/usr/bin/env python3
"""check-clean.py <app> <folder with the game's files> [more files]: looks for the game's bytes in the app.
Every 8 byte word of the app is looked up among the game's, at every offset. Four in a row that match are then
looked for as one piece of 32 bytes in the game's files. Alphabets, tables that count up and messages of common
libraries are in both and mean nothing, so each match is shown."""
import multiprocessing, os, sys
import numpy as np

def words(path):
    d = open(path, 'rb').read(); d = d[:len(d) // 8 * 8]
    w = np.unique(np.frombuffer(d, np.uint64)); b = np.sort(w.view(np.uint8).reshape(-1, 8), axis=1)
    return w[(b[:, 1:] != b[:, :-1]).sum(axis=1) >= 5]  # not runs of the same

def matches(shift):
    d = app[shift:]; w = np.frombuffer(d[:len(d) // 8 * 8], np.uint64)
    hit = known[np.clip(np.searchsorted(known, w), 0, len(known) - 1)] == w
    return [shift + int(at) * 8 for at in np.flatnonzero(hit[:-3] & hit[1:-2] & hit[2:-1] & hit[3:])]

def find(path):
    d = open(path, 'rb').read()
    return {piece: path for piece in pieces if piece in d}

app = open(sys.argv[1], 'rb').read()
files = [os.path.join(r, f) for r, _, fs in os.walk(sys.argv[2]) for f in fs] + sys.argv[3:]
context = multiprocessing.get_context('fork')  # the children see what is read by then
with context.Pool(8) as pool: known = np.unique(np.concatenate(pool.map(words, files)))
with context.Pool(8) as pool: places = sorted(at for part in pool.map(matches, range(8)) for at in part)
pieces = {app[at:at + 32] for at in places}
found = {}
with context.Pool(8) as pool:
    for part in pool.map(find, files): found.update(part)
for piece, path in sorted(found.items()): print(f'  from {os.path.basename(path)}: {piece!r}')
print(f'{len(files)} files, {len(known)} words compared, {len(found)} pieces in both')
