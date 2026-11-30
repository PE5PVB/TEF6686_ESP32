#!/usr/bin/env python3
"""Keeps only the wanted glyphs of a TFT_eSPI smooth font (.vlw as a C array header).

Usage: vlw_subset.py <in.h> <out.h> [--report]
Kept: Latin (U+0020-024F, RDS station names), Greek (U+0370-03FF), general punctuation, currency, arrows and
shapes (U+2000-2BFF), U+1F310. Everything else (other alphabets) is dropped.
"""
import re, struct, sys
from collections import Counter
src, dst = sys.argv[1], sys.argv[2]
text = open(src).read()
name = re.search(r'const uint8_t (\w+)\[\]', text).group(1)
data = bytes(int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]{2})', text[text.index('{'):]))
count, ver, size, _, asc, desc = struct.unpack('>6I', data[:24])
glyphs = [struct.unpack('>7i', data[24 + 28 * i:52 + 28 * i]) for i in range(count)]
pos = 24 + 28 * count
bitmaps = []
for g in glyphs:
    n = g[1] * g[2]; bitmaps.append(data[pos:pos + n]); pos += n
tail = data[pos:]
keep = lambda u: 0x20 <= u <= 0x24F or 0x370 <= u <= 0x3FF or 0x2000 <= u <= 0x2BFF or u == 0x1F310
blocks = Counter(('kept ' if keep(g[0]) else 'dropped ') + f'U+{g[0] >> 8:02X}xx' for g in glyphs)
if '--report' in sys.argv:
    for k, v in sorted(blocks.items()): print(f'  {k}: {v}')
sel = [i for i, g in enumerate(glyphs) if keep(g[0])]
out = struct.pack('>6I', len(sel), ver, size, 0, asc, desc)
out += b''.join(struct.pack('>7i', *glyphs[i]) for i in sel) + b''.join(bitmaps[i] for i in sel) + tail
rows = ',\n'.join('  ' + ', '.join(f'0x{b:02X}' for b in out[i:i + 16]) for i in range(0, len(out), 16))
open(dst, 'w').write(f'#include <pgmspace.h>\n\n// {name}: subset for the English-only DP-666 speech build (tools/vlw_subset.py)\nconst uint8_t {name}[] PROGMEM = {{\n{rows}\n}};\n')
print(f'{name}: {count} -> {len(sel)} glyphs, {len(data)} -> {len(out)} bytes')
