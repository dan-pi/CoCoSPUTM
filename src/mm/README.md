# Maniac Mansion engine files

These are the logic files of MEGASPUTM's Maniac Mansion branch (upstream
`1.x-mm`, c80a72f), which forked from an earlier version of the engine and
differs from the Zak McKracken files in `src/` in many places (its own
script slot scheduler, 16-bit room widths, renamed graphics calls).
`make -f Makefile.coco3 ... GAME=mm` builds the engine from these instead
of their counterparts in `src/`, with the same CoCo 3 platform layer
(`src/platform/coco3`) and the same adaptations for CMOC as the Zak files.

Shared headers that are not here (util.h, map.h, memory.h, io.h, irq.h)
come from `src/`.
