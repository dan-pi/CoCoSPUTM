#!/usr/bin/env python3
# SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
# Copyright (C) 2026 dan-pi and contributors.
#
# SPDX-License-Identifier: GPL-3.0-only

"""Static frame-time model for tools/coco3/PERF_ESTIMATE.md (hand-counted 6809 cycles; no emulator)."""
F=1789773/60          # cycles per 1/60 s frame (CoCo 3, fast)
def fr(c): return c/F
def vs(c):             # vsyncs the update takes (flip is at vsync)
    import math; return max(1,math.ceil(c/F))
# per-loop cycles (6809 data sheet, hand-counted from the source)
blit9, blit3 = 51, 44          # per 4 bytes (8 px) row: comp_restore / room_blit
strip_oh = 120                 # scr_open + loop setup per strip
def strips(n, rows, cpu):  return n*(rows*(blit3 if cpu==3 else blit9)+strip_oh)
print("frame budget %.0f cycles"%F)
for rows in (128,200):
  for cpu,name in ((9,"6809"),(3,"6309")):
    print(f"rows {rows} {name}: 1 strip {strips(1,rows,cpu)} ({fr(strips(1,rows,cpu)):.2f} fr); full 40 strips {strips(40,rows,cpu)} = {fr(strips(40,rows,cpu)):.1f} fr")
# one actor, 24x48 px cel (12 byte-columns x 48 rows), 4 strips wide incl. slack
def actor(cpu):
    w,h=24,48
    cel = (w*h/4)*90 + (w*h*0.6)*11            # runs of ~4 px at ~90 cyc, fill 11/px opaque
    clr = (w*h)*(14 if cpu==9 else 3)          # canvas clear: STA,X+/LEAY/BNE vs TFM
    put = (w//2)*h*62                           # actor_put pair-rows, mixed opaque/transparent
    mask= w*h*21*0.5                            # actor_mask, half the columns covered
    rest= 2*strips(4,h+8,cpu)                   # comp_restore old+new rect
    return dict(cel=cel,clear=clr,put=put,mask=mask,restore=rest,total=cel+clr+put+mask+rest)
for cpu,name in ((9,"6809"),(3,"6309")):
    a=actor(cpu); t=a["total"]
    print(name,{k:round(v) for k,v in a.items()}, f"= {fr(t):.1f} frames -> {60/vs(t):.0f}-{60/fr(t):.0f} updates/s")
    for n in (2,3):
        print("   ",n,"actors:",f"{60/vs(n*t):.0f} updates/s")
print("dac firq: 5966 Hz x ~60 cyc = %.0f%% of CPU"%(5966*60/1789773*100))
