#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""SPUTM-CoCo - count the SCUMM v3 instructions the games use (writes
tools/coco3/V3_OPCODES.md). Needs ScummVM's script_v2-v5.cpp in SVM (default
/tmp/claude-0/svm2/), descumm, and each game's scripts from
v3data.py GAMEDIR --scripts /tmp/claude-0/v3sc/NAME.

  python3 v3opcount.py NAME... (the Loom demo, Loom, Indy 3, in that order)
"""
import os,re,subprocess,sys,collections
S='/tmp/claude-0/svm2/'
def table(cls_files):
    t={}
    for f in cls_files:
        src=open(S+f).read()
        for fn in re.finditer(r'void ScummEngine_(v\w+)::setupOpcodes\(\) \{(.*?)\n\}',src,re.S):
            for op,h in re.findall(r'OPCODE\((0x[0-9a-fA-F]+),\s*(\w+)\)',fn.group(2)):
                t[(fn.group(1),int(op,16))]=h
    return t
t=table(['script_v5.cpp','script_v4.cpp','script_v3.cpp','script_v2.cpp'])
def tab(chain):
    out={}
    for v in chain:
        for (cls,op),h in t.items():
            if cls==v: out[op]=h
    return out
v3=tab(['v5','v4','v3','v3old']); v2=tab(['v2'])
def name(h): return re.sub(r'^o\d\w?_','',h)
res={}
for game in sys.argv[1:]:
    d=f'/tmp/claude-0/v3sc/{game}'
    use=collections.Counter(); obj=collections.Counter()
    for fn in os.listdir(d):
        out=subprocess.run(['/tmp/claude-0/dsc/descumm','-3',os.path.join(d,fn)],capture_output=True,text=True).stdout
        for m in re.finditer(r'^\[[0-9A-F]+\] \(([0-9A-F]{2})\)',out,re.M):
            op=int(m.group(1),16); h=v3.get(op,'?')
            use[h]+=1
            if 'o' in fn[3:4]: obj[h]+=1
    res[game]=(use,obj)
    print(f'== {game}: {sum(use.values())} instructions, {len(use)} handlers; in object scripts only:',
          ', '.join(sorted(name(h) for h in obj if use[h]==obj[h])))
allh=collections.Counter()
for u,o in res.values(): allh.update(u)
shared=[h for h in allh if name(h) in {name(x) for x in v2.values()}]
same=sorted(name(h) for h in allh if h in v2.values())
print('\nall:',len(allh),'handlers')
print('same handler as v2:',len(same))
new=sorted(name(h) for h in allh if name(h) not in {name(x) for x in v2.values()})
print('new in v3 (no v2 handler of the name):',len(new),': ',', '.join(f'{n}' for n in new))
diff=sorted(name(h) for h in allh if h not in v2.values() and name(h) in {name(x) for x in v2.values()})
print('own v2 version:',len(diff),': ',', '.join(diff))
print('\nmost used:',', '.join(f'{name(h)} {c}' for h,c in allh.most_common(25)))

# ---- V3_OPCODES.md
done={'setClass','ifClassOfIs','delay','move_segafix','putActor','startScript','panCameraTo','walkActorTo','getActorX','getActorY','setCameraAt',
      'chainScript','wait','setState','debug'}
v2n={name(x) for x in v2.values()}
rows=[]
for h,c in allh.most_common():
    n=name(h)
    kind='shared' if h in v2.values() else ('v2 has its own' if n in v2n else 'new in v3')
    per=[res[g][0][h] for g in sys.argv[1:]]
    rows.append((n,kind,per,'done' if n in done else ('as v2' if kind=='shared' else '')))
games=['Loom demo','Loom','Indy 3']
md=['# SCUMM v3 script instructions: what Loom and Indy 3 use','',
'Every script of the Loom demo, Loom and Indiana Jones and the Last Crusade',
'(EGA): global, room (entry, exit, local) and the objects\' verb scripts',
'(`v3data.py --scripts`, then descumm -3), each opcode byte mapped to',
'ScummVM\'s handler (v3: ScummEngine_v5\'s table with the v4, v3 and v3old',
'overrides; v2: ScummEngine_v2\'s).','',
f'- Loom demo: {sum(res[sys.argv[1]][0].values()):,} instructions, {len(res[sys.argv[1]][0])} handlers',
f'- Loom: {sum(res[sys.argv[2]][0].values()):,} instructions, {len(res[sys.argv[2]][0])} handlers',
f'- Indy 3: {sum(res[sys.argv[3]][0].values()):,} instructions, {len(res[sys.argv[3]][0])} handlers',
f'- together: {len(allh)} handlers: {sum(1 for r in rows if r[1]=="shared")} the same as v2\'s, '
f'{sum(1 for r in rows if r[1]=="v2 has its own")} with a v2 handler of their own (operands or behaviour differ), '
f'{sum(1 for r in rows if r[1]=="new in v3")} new in v3.',
'','Status: **done** = a v3 handler in `src/script_v3.inc`; **as v2** = the shared v2 handler serves.','',
'| Handler | ScummVM v2 | Loom demo | Loom | Indy 3 | Status |','|---|---|---:|---:|---:|---|']
for n,k,per,st in rows:
    md.append(f'| {n} | {k} | {per[0]} | {per[1]} | {per[2]} | {st} |')
open('/home/claude/sputm-coco/tools/coco3/V3_OPCODES.md','w').write('\n'.join(md)+'\n')
todo=[r for r in rows if not r[3]]
print('\nto do:',len(todo),'handlers;', ', '.join(f'{r[0]} {sum(r[2])}' for r in todo[:20]))
