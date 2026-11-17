# Shared V2 object drawing

Both games now execute the same draw-object opcode and VM path. MM no longer
rejects explicit coordinates. As in the pinned ScummVM o2_drawObject reference,
x=FF retains both coordinates; otherwise relocation moves the object and its
walk-to point together. Packed parent/preposition bits remain intact.

Objects with the same position and dimensions lose their visible state before
the requested object becomes visible. Rendering is queued through the existing
background/composite redraw, so moving an object off-screen still removes its
old image. Multiple draw-object commands in one VM cycle share the next redraw
instead of decoding intermediate versions immediately.

The CoCo object registration and draw signatures are shared, and room loading
and full redraw no longer use different MM/Zak object call conventions. No
resource format, global object-state layout or save version changes are made.

Reference: ScummVM script_v2.cpp, o2_drawObject, pinned in SCUMM_V2_AUDIT.md.
Validation: native execution of the actual relocation/replacement helpers,
covering walk-to movement, packed metadata, coordinate sentinel, unrelated
object states and off-screen redraw requests. Default MM/Zak builds and map
checks pass. No emulator used; visual/gameplay confirmation remains outstanding.
