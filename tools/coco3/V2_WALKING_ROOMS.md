# Shared V2 walking and room transitions

Both games now share walk start/step/stop, turn handling, local actor setup,
walkbox direction remapping and player-range checks. V2 starts the Bresenham
accumulators at the full axis differences. Direction remapping uses the pinned
ScummVM Actor_v2 tables, including walkbox direction 7, with separate moving
and standing rules. The FF no-target-direction sentinel stays intact.

The walk destination box is reread after each intermediate transition, which
can change it when a destination is inaccessible. The obsolete MM path that
could index local actor FF has been removed. V2 player actors use variables
42–43; MM's selected-ego exception belongs to V1.

Room transitions share actor removal/re-entry and room image decode calls.
V2 preserves and clamps the horizontal camera instead of resetting MM to 20.
Both games run script 5 after nonzero room entry. Room zero skips that hook.
Palette/fade presentation, Zak pseudo-room mapping and save profiles remain
separate. Saved actor/VM layouts have not been changed.

References: SCUMM_V2_AUDIT.md, pinned Actor_v2::remapDirection/isPlayer,
Actor_v3::calcMovementFactor and ScummEngine::startScene.

Validation: focused native C checks of actual step and direction helpers;
default Zak and MM builds, link/map checks and packaging pass without compiler
warnings. No emulator was used. Full walking paths, nested room changes and
visual transitions still require gameplay validation. Progressive decoding
remains enabled in both games.
