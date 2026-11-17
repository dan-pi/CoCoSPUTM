# Cooperative room decoding

The game decodes backgrounds in slices of four pixel pairs (one eight-pixel
strip) and masks in slices of two RLE runs (at most 254 output bytes).
Between slices the loader returns to C with MMU mappings and incoming
interrupt masks restored. A changed vsync counter triggers a cursor refresh.
There is no forced frame wait, so slicing adds no deliberate vsync delay.

IRQ music updates and FIRQ DAC playback can interrupt the decoding itself
when the caller has enabled them. The decoder does not disable them. Floppy
transfer restrictions remain separate. The MMU snapshot now retains all
bank bits, including expansion RAM mappings.

The new begin/step APIs reuse the existing column, copy-run and pixel-merge
kernels. Source position, unfinished image runs, previous-column buffers,
strip position and mask destination survive across calls. The old synchronous
interfaces remain for object rendering and milestone tools, including the
object decoder's source-end return value.

Only one decoder job can be active. Room/actor/text helpers must not run
between its steps because they share scratch state. Cursor refresh and the
existing IRQ audio/input hook do not use that decoder state. The VM waits
for both background and mask completion before reading objects/walk boxes
and continuing room scripts; partial room data is not published to gameplay.

This is cooperative loading, not asynchronous script execution or progressive
on-screen room reveal. It improves main-thread service opportunities; it does
not establish faster decoding or a hard 16.7 ms slice deadline.

## Validation without an emulator

Both games compile, assemble, link, pass memory-map checks and package with
default audio, real xSID drivers and SSC music with FM+ disabled. The added
state is six bytes. Sound bank 4 is unchanged.

The previous pixel-pair merge kernel, column decoder and mask-byte writer
are unchanged by source comparison. Three native-host tests execute the
actual C loading controllers with backend stubs: bounded slice requests,
completion ordering, cursor updates, tick wrap and progress without ticks.
The existing static/native-host suites are also run. These tests do not
execute the 6809 decoder or verify pixels, interrupt timing or sound playback.
Those still need hardware testing. No emulator was run.

```sh
python3 -m unittest discover -s tests/coco3 -p test_progressive_room.py
```
