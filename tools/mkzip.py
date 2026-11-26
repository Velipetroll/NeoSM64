#!/usr/bin/env python3

import sys
import os
import json
import struct
import zipfile

if len(sys.argv) < 3:
    print('usage: mkzip <lstfile> <zipfile>')
    sys.exit(1)

def read_png_dimensions(path):
    with open(path, 'rb') as pf:
        hdr = pf.read(24)
    if len(hdr) < 24 or hdr[:8] != b'\x89PNG\r\n\x1a\n':
        return None
    return struct.unpack('>II', hdr[16:24])

def verify_base_assets(entries, zip_path):
    if os.path.basename(zip_path) != 'base.zip':
        return
    assets_meta = {}
    if os.path.exists('assets.json'):
        with open('assets.json', 'r', encoding='utf-8') as af:
            raw = json.load(af)
        for k, v in raw.items():
            if not k.startswith('@') and isinstance(v, list) and len(v) >= 2:
                if isinstance(v[0], int) and isinstance(v[1], int):
                    assets_meta[k.replace('\\', '/')] = (v[0], v[1])

    mismatches = []
    checked = 0
    for (fname, aname) in entries:
        if not fname.lower().endswith('.png'):
            continue
        dims = read_png_dimensions(fname)
        if dims is None:
            mismatches.append((fname, 'invalid PNG header', None))
            continue
        checked += 1
        norm = fname.replace('\\', '/')
        if norm in assets_meta:
            exp = assets_meta[norm]
            if dims != exp:
                mismatches.append((fname, dims, exp))
        elif dims[0] > 320 or dims[1] > 256:
            mismatches.append((fname, dims, ('<=320', '<=256')))

    if mismatches:
        print(f'ERROR: base.zip verification failed: {len(mismatches)} PNG(s) do not match original baserom dimensions:')
        for fname, got, exp in mismatches[:15]:
            print(f'  - {fname}: got {got}, expected {exp}')
        if len(mismatches) > 15:
            print(f'  ... and {len(mismatches) - 15} more')
        print('Re-extract clean assets from baserom.us.z64 before building base.zip.')
        sys.exit(1)

    print(f'mkzip: verified {checked} original PNGs against assets.json ({zip_path} OK)')

lst = []
with open(sys.argv[1], 'r') as f:
    for line in f:
        line = line.strip()
        if line == '' or line[0] == '#':
            continue
        tok = line.split()
        lst.append((tok[0], tok[1]))

verify_base_assets(lst, sys.argv[2])

with zipfile.ZipFile(sys.argv[2], 'w', allowZip64=False) as zipf:
    for (fname, aname) in lst:
        zipf.write(fname, arcname=aname)
