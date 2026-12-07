#!/usr/bin/env python3
"""Slang 2026.17 drops rasterizer ordering on the metal target: a RasterizerOrderedStructuredBuffer or
RasterizerOrderedTexture2D member of a ParameterBlock becomes a plain argument-buffer member. This adds
[[raster_order_group(0)]] to the named members of the emitted MSL (legal on argument-buffer members, MSL 4.1
section 5.2.1.2), to show what the target needs.
  patch_rog.py <in.metal> <out.metal> <member>[,<member>...]      (member names as emitted, e.g. rov_0)
"""
import re, sys
src, dst, members = sys.argv[1], sys.argv[2], sys.argv[3].split(',')
text = open(src).read()
for m in members:
    text, n = re.subn(r'(\n\s*[^;\n]*\b' + re.escape(m) + r')\s*;', r'\1 [[raster_order_group(0)]];', text, count=1)
    if n != 1: sys.exit(f'member {m} not found')
open(dst, 'w').write(text)
