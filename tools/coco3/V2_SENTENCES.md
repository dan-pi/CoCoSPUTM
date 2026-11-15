# Shared V2 sentences and cutscene restoration

MM and Zak now use one do-sentence implementation. FA invokes the FD special
entry as a freeze-resistant background script; FD alone is special but not
background. FE stops every matching room/inventory object invocation while
leaving global scripts alone. Ordinary verbs update the active sentence vars.

Matching object invocations restart in their existing physical slot, including
when the caller is that invocation. The shared scheduler's frame invalidation
protects the overwritten caller. Picking an earlier free slot changes V2 scan
order and is no longer done for restarts.

The common sentence queue waits while script 2 is live, including when frozen.
V2 freezing changes script status bits without setting a freeze counter, so the
later-version rule allowing a frozen sentence script to be replaced does not
apply here. Sentences applying an object to itself are discarded.

Cutscene entry uses cursor state 200. On exit, both games clear override state,
restore cursor/interface/freeze state and follow the selected actor. Restoring
MM's previous room/camera mode is a V1-only behaviour. Serialized MM cutscene
fields remain in place for save compatibility. The game-specific fallback for
an override key outside an override region remains unchanged.

References: pinned ScummVM script_v2.cpp o2_doSentence/o2_cutscene/o2_endCutscene;
script.cpp runObjectScript/checkAndRunSentenceScript/freezeScripts, as linked
from SCUMM_V2_AUDIT.md.

Validation: one native trace compiles actual dispatch, matching, object execution,
queue and cutscene-exit functions. It covers special/background distinction,
restarting the active slot despite an earlier hole, stopping multiple object
invocations, frozen queue ownership, same-object rejection and override clearing
before camera callbacks. Both default game builds pass; no emulator was used.
Full gameplay and nested room/cutscene transitions remain unverified.
