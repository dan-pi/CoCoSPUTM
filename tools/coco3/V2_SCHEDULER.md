# Shared V2 scheduler

Zak and MM now use the same physical-slot scan, immediate nested script
starts, first-free slot allocation, stop and chain handling. This follows
ScummVM's pinned V2 execution path from SCUMM_V2_AUDIT.md: V2 does not apply
V3's per-cycle `didexec` suppression. A child started in a higher slot can
therefore run immediately and again later in that same scan.

Live call frames are invalidated when their slot is stopped/replaced or a
save is loaded. An invalidated caller cannot resume or overwrite a replacement
script's PC. The linked-frame guard has no generation-counter wrap issue.
Freeze-resistant/background scripts are preserved during cutscenes; frozen
ancestors finish their current nested invocation but are excluded from later
top-level scans. Chaining stops both the old script and an existing target
instance before starting the target in the first free slot.

MM's serialized slot table/count/parent fields remain at their original
positions. They are populated for saves but no longer drive the scheduler.
Loading scans occupied slots and restores both global and room resources;
old Zak reuse flags are cleared. Save field layouts/version numbers are not
changed. Full old-save gameplay compatibility still needs hardware checks.

The original per-build nesting limits (MM 6, Zak 15) remain explicit stack
budgets, rather than changing either limit without a stack-depth analysis.

Four native C traces cover child ordering, stopped-parent slot reuse, chain
replacement and frozen ancestors. Both default game engines compile and pass
map checks without warnings. No emulator or full playthrough was used.
