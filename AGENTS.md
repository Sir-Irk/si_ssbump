# Working on si_ssbump

Start design, implementation and review with the caller's result. Is it
a whole bake, a range of rows, or shadows with ambient occlusion? Which
channels and quality settings does the consumer rely on?
Trace a real input through preparation, allocation, processing and cleanup.
Before adding a dependency, cache or faster kernel, ask what work can
disappear. Name the owner and lifetime of anything retained.

Keep [si_ssbump.h](si_ssbump.h) usable on its own in C and C++.
Preserve the scalar path, public defaults, buffer rules, allocation hooks
and failure behavior. Check who enforces each shortcut's assumptions.
Exercise an input that breaks them and keep valid exceptions working.
Keep advice and reviews read-only.

Use [the worked example and checks](PERFORMANCE.md) when choosing an
implementation or evaluating a speed claim. Cover changed behavior in
[the public API tests](tests/test.c). Compare equivalent results and
whole-call costs. Distinguish predictions and work counts from timings.
Report what you verified and any untested paths.
