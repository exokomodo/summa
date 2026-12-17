# Project Euler 1-10

Ported from the daybreak solutions at
<https://github.com/exokomodo/daybreak/tree/main/euler>

SPOILER WARNING, carried over from daybreak's own README: these are answers.
If you mean to solve Project Euler yourself, close this file.

── What this suite is ────────────────────────────────────────────────────

A specification first, and now all ten out of ten problems green.

Proper tail calls closed the depth gap. Every solution below is recursion
with an accumulator -- how daybreak writes them and how Scheme wants them
written -- so each problem runs to completion regardless of iteration depth.

With the Tier 3/4A/4B/5 register bytecode VM, quotient/modulo opcodes, and
baseline native JIT, Problem 10 (~10^8 Scheme-level calls) now runs cleanly
inside CI as part of the standard suite (~0.6s with JIT, ~2.15s Release / ~4.1s
ASan in bytecode VM) while keeping the original trial-division prelude rather
than switching to a sieve.

The procedures are no longer a blocker: `+ - * = < > <= >= quotient
remainder modulo zero? not string-length string-ref char->integer` all
exist (see BUILTINS.md), which is every one these programs name.

── Where these differ from daybreak ──────────────────────────────────────

daybreak has structs and C interop; this Scheme has neither, so three
solutions take a different route to the same algorithm. Each is flagged at
the problem. Nothing here reaches for a feature beyond the builtin list
above -- the point is a target that is actually reachable.
