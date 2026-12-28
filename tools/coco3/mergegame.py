#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Merge a Zak and a Maniac Mansion copy of an engine file into one, with
#ifdef GAME_MM around the top-level units (a function with its comment, a
block of declarations) that differ. Units split at blank lines outside
comments, braces and preprocessor conditionals, so each is balanced.

  python3 mergegame.py ZAK.c MM.c OUT.c
"""
import difflib, re, sys

def units(text):
    out, cur, com, br, pp = [], [], False, 0, 0
    for line in text.split('\n'):
        cur.append(line)
        s = line.strip()
        if not com:
            if re.match(r'#\s*if', s): pp += 1
            elif re.match(r'#\s*endif', s): pp -= 1
        code = re.sub(r'"(\\.|[^"\\])*"|\'(\\.|[^\'\\])*\'', '', line)
        i = 0
        while i < len(code):
            if com:
                j = code.find('*/', i)
                if j < 0: break
                com, i = False, j + 2
            elif code.startswith('/*', i): com, i = True, i + 2
            elif code.startswith('//', i): break
            else:
                br += {'{': 1, '}': -1}.get(code[i], 0); i += 1
        if s == '' and not com and br == 0 and pp == 0:
            out.append('\n'.join(cur)); cur = []
    if cur: out.append('\n'.join(cur))
    return out

z, m = units(open(sys.argv[1]).read()), units(open(sys.argv[2]).read())
res = []
for op, a, b, c, d in difflib.SequenceMatcher(None, z, m, autojunk=False).get_opcodes():
    if op == 'equal':
        res += z[a:b]; continue
    blk = '#ifdef GAME_MM\n' + '\n'.join(m[c:d])
    blk += '\n#else\n' + '\n'.join(z[a:b]) if a < b else ''
    if a < b and c == d:
        blk = '#ifndef GAME_MM\n' + '\n'.join(z[a:b])
    res.append(blk.rstrip('\n') + '\n#endif /* GAME_MM */\n')
open(sys.argv[3], 'w').write('\n'.join(res))
