# Shared V2 costume runtime

MM and Zak now share costume setup, command advancement, direction changes,
limb drawing and cached array pointers. Game palette selection remains separate.
The saved global actor structure is unchanged; local costume state is rebuilt.

The common cursor is 16 bits: a byte start plus a seven-bit sequence length
can cross offset 255. Commands 79/7A stop/resume drawing without replacing the
limb sequence. Command 7B is blank. High-bit sound cues, command 78 sound cues
and command 7C animation counters follow the pinned classic-costume reference
in SCUMM_V2_AUDIT.md. Both games consume the common sound cue state.

A native C trace compiles the actual advancement function and checks a sequence
from 250 through 260, no-loop termination, looping and both cue types. Both
default game builds pass. No emulator or playthrough was used; visual and sound
hardware behaviour still needs gameplay validation.

Walking/direction and room-transition consolidation remain separate work.
