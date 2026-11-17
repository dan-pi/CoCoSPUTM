# Static performance estimate (no emulator)

Hand-counted 6809 cycles from the hot loops in `room_asm.asm` and `actor_asm.asm`
(`tools/coco3/fpsmodel.py` holds the arithmetic). Not a measurement: expect about
+/-30%. CoCo 3 at 1.79 MHz gives about 29,800 cycles per 1/60 s frame. The game loop
redraws only when something changes and flips at vsync, so the update rate is 60 / the
number of vsyncs a redraw takes.

## Loop costs

| Loop | 6809 | 6309 |
|---|---|---|
| room_blit / comp_restore, per 8-pixel row | 51 | 44 |
| strip set-up (scr_open etc.) | about 120 | about 120 |
| actor_put, per row of 2 pixels | about 62 | same |
| actor_cel (RLE decode), per run / per opaque pixel | about 90 / 11 | same |
| canvas_clear, per byte | 14 | 3 (TFM) |
| actor_mask, per pixel | about 21 | same |

## Results

| Scenario | Cycles | Frames |
|---|---|---|
| Scroll one strip, 128 rows (v2) | 6.6k | 0.22 |
| Scroll one strip, 200 rows (v3) | 10.3k | 0.35 |
| Full room redraw, 128 rows | 266k | 8.9 (6309 7.7) |
| Full room redraw, 200 rows | 413k | 13.8 (6309 12) |
| One 24x48 actor, move and redraw | about 120k | 4.1 (6309 3.5) |

Updates per second: scrolling 30-60; one walking actor 12-17; two about 7-8; three about 5.
A DAC effect costs about 20% of the CPU (5,966 Hz FIRQ, about 60 cycles each).

The actor cost splits roughly: cel decode 28%, sprite blit 29%, background restore 20%,
canvas clear 13% (6809), mask 10%.

## Caveats

- v3 figures extrapolate the v2 loops to 200 rows; the full-height renderer
  (`IFNDEF SCUMM_V3_FH_LIVE` blocks) was not counted separately.
- Assumes a 24x48 actor, 4-pixel average runs, 60% opaque pixels.
- Interpreter, cursor and room-decode costs are not counted.
- Validate with `jiffy_quarters`/frame counters on hardware or MAME before relying on it.

## v3 native mode: C byte loops (second pass)

The v3 full-height path is mostly CMOC C, not assembly. A byte-at-a-time copy
compiled from C costs about 116 cycles a byte (counted from the generated code of
`v3_composite_copy_strip`); a loop that touches a struct per pixel or uses `int32_t`
costs several hundred. Assembly kernels: 5-10 cycles a byte.

Done (bank 3, asm): background restore, composite strip copy, view-mask copy, strip window
store, actor mask (comp_rows.asm); room image decoder step (native_img.asm); disk read path
and `v3_lfl_copy` (fastcopy, fastcopy_inv); object strip onto the composite and object mask
apply (obj_asm.asm). Also the window cache's per-frame ready check no longer does a
modulo a strip (about 12k cycles a frame saved). Left: `v3_native_mask`, bank 3 has 4 bytes free.

Left, by size of the win (estimates):

| Routine | When | Now | With asm |
|---|---|---|---|
| `v3_native_image_step` (room image RLE decode, per pixel through a struct) | every strip scrolled in or loaded, native mode only | about 700 cycles a pixel, 1,600 pixels a strip, about 37 frames | about 40 a pixel, about 2 frames |
| `v3_lfl_disk_read` sector copy with `^0xff` | every byte read from disk | about 130 a byte | about 8 |
| `native_copy`, `diskio_lfl_cache_read`, cache fill (diskio_coco.c) | every byte read from disk, again | about 100-110 a byte each | about 9 |
| `v3_lfl_copy` (v3_lfl_banked.c) | resource and object reads | about 110 a byte | about 9 |
| `v3_composite_object_strip` | each object strip drawn | about 200 a byte | about 20 |
| `v3_object_mask_apply` (int32 per row) | each object strip | about 500 a row | about 40 |
| `v3_native_mask` | each strip | about 100 a byte | about 20 |

Disk reads touch each byte 2-3 times in C (about 300 cycles a byte in all), so a 15 KB
room is about 150 frames of CPU on top of the drive's own time.
