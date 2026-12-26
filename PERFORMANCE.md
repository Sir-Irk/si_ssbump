# What must a row bake preserve?

Andreas Fredriksson's [Context is Everything](https://vimeo.com/644068002)
shows how a JSON reader changed once the author traced the lifetime of
each node and found that the caller needed only a histogram. First he
[shared storage](https://vimeo.com/644068002#t=15m00s), then he
[removed the tree](https://vimeo.com/644068002#t=18m34s). Here the
temptation is to drop preparation that row callers actually need.

## One image, several band heights

[The row API](si_ssbump.h) ignores `blurRadius`. Each call needs the
whole input and output buffers, even if it writes only one band.

1. Start from `sisb_default_options()`. Set wrap, blur radius 2 and
   `occlusionInAlpha`. Bake a reference from unmodified heights with
   `sisb_ssbump_from_heights_buffer`.
2. As a negative control, pass those same heights straight to
   `sisb_ssbump_rows_buffer` for the entire range. On a textured input
   this can produce different pixels even with identical options.
3. Copy the heights and run `sisb_blur_height_map` once over the whole
   copy with matching radius, edge mode and separate scratch. Check
   success before starting workers. Share the prepared heights read-only.
   Clear the radius in a local options copy. Vary only the row ranges.
   Check every return value, the short final band and untouched rows.

Try 203 × 150 heights. For each zero-based 32-bit unsigned index `i`,
use `(float)((i * 2654435761u) >> 24) / 255.0f`. With header `62333bc`,
skipping preblur changed all 30,450 pixels. With preblur, bands of 1, 16
and 150 rows matched the packed reference exactly within each tested GCC
build. They made 150, 10 and 1 row scratch allocations respectively.
The 16-row case ends with six rows. Count via `SISB_MALLOC` and
`SISB_FREE`. These sequential counts say little about peak memory with
concurrent workers. Include preparation, scheduling and joins in timings.

## Does occlusion require another search?

With shadows and computed ambient occlusion enabled, inspect
`sharedSearch` in `sisb_ssbump_rows_buffer`. Matching effective directions
and sample counts allow sharing when `occlusionRadius` is zero. A positive
radius uses a separate faded search. A supplied `occlusionMap` bypasses
the ambient search. Keep each case separate. Reducing quality or changing
the output channels changes the comparison.

Check wrap and clamp, both shadow modes, alpha and color occlusion,
invalid ranges, allocation failures and widths around vector boundaries.
Retain the hand calculations and ray comparisons in [tests/test.c](tests/test.c).
Two paths that share a helper can agree on the same wrong answer.

## How to check a change

Run from the repository root on Linux. The [CI matrix](.github/workflows/test.yml)
covers additional compilers, targets and sanitizers.

```sh
out=$(mktemp -d)
gcc -std=c99 -O2 -Wall -Wextra -DSISB_USE_SIMD=0 tests/test.c -o "$out/scalar" -lm && "$out/scalar"
g++ -std=c++11 -x c++ -O2 -Wall -Wextra tests/test.c -o "$out/default" -lm && "$out/default"
```

For SIMD changes, test both languages across supported builds. On x86-64
use `-march=x86-64` for SSE2 and `-mavx2` on capable machines, each in
place of the scalar define. Confirm the path printed by each test.

For timings, fix compiler, flags, hardware, inputs, output and quality.
Repeat in alternating order. Report median milliseconds, spread, memory
and parity. If testing a GPU path, verify the device and separate a
resident texture from a CPU result. Include setup, transfers, waits and
any required readback. Re-profile after each change. Prefer the simpler
path when the budget is met or the difference is within run-to-run noise.
