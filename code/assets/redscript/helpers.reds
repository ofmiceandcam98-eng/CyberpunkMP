native func Log(const text: script_ref<String>) -> Void
native func LogWarning(const text: script_ref<String>) -> Void
native func LogError(const text: script_ref<String>) -> Void

// output goes to CET window
native func LogChannel(channel: CName, const text: script_ref<String>)
native func LogChannelWarning(channel: CName, const text: script_ref<String>) -> Void
native func LogChannelError(channel: CName, const text: script_ref<String>) -> Void

// FTLog / FTLogWarning / FTLogError ARE NOT DECLARED HERE, AND MUST NOT BE.
//
// They are vanilla engine globals, not ours. The game's own script sources call them with
// no declaration at all - tools\redmod\scripts\cyberpunk\UI\fullscreen\map\worldMap.script
// and the functional-test utils both do - and the names sit in final.redscripts' name pool
// next to FTEntityRequirementsFlag.
//
// REDscript 0.5.x tolerated re-declaring a native that already exists: the duplicate bound
// to the same engine function and nobody noticed. REDscript 1.0 registers it as a SECOND
// overload with an identical signature, so every single call site becomes
// MULTIPLE_MATCHING_OVERLOADS - 96 errors across 17 files from these three lines, which is
// enough to abort the whole compilation and start the game with no scripts at all.
//
// Do not "fix" a missing-FTLog error by adding them back. If FTLog ever fails to resolve,
// the cause is the bundle or the RTTI, not this file.

native func Trace() -> Void
native func TraceToString() -> String