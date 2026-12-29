# Optimisation divergence builds

The divergence job builds GUI.Forms three ways with the pinned LLVM
(23.1.7), and this suite against each build. It runs one oracle in each and
compares the outputs byte for byte. If the code has no undefined behaviour,
every build produces the same bytes. A difference points at undefined
behaviour that the optimiser exploited, at an optimiser fault, or at
non-determinism.

STXlib runs the same job on its own tree (STXlib's
`docs/dev/divergence_builds.md`). This one covers GUI.Forms together with
the stx package, which `cmake/Stx.cmake` rebuilds with each build's flags,
STXlib included.

It is a local job, run once per checkpoint on the M4 or the Linux build
host. It is in no CI workflow.

## The builds

| Build | Flags |
|---|---|
| A | the shipped flags (CI's test-cache configuration, `gui_forms tools/toolkit_configure.py`: Release with the reference arithmetic) plus `-ftrivial-auto-var-init=zero` |
| B | the same level with the undefined-behaviour licences removed: `-fwrapv -fno-strict-aliasing -fno-delete-null-pointer-checks -fno-finite-loops -ftrivial-auto-var-init=pattern` |
| C | `-O0 -DNDEBUG` with `-ftrivial-auto-var-init=pattern` |

The added flags travel in `CFLAGS`, `CXXFLAGS` and `OBJCXXFLAGS`, so the
toolchain file's own flags stay. The test cache's `settings.cmake` then
carries them into this suite's tree. Contraction is off in every build
(`GUI_FORMS_REFERENCE_ARITHMETIC`), so frames and floating-point results must
match as well.

## The oracle

| Output | What it holds | Keyed by |
|---|---|---|
| `run1/tests.tsv` | the outcome of every ctest test | test |
| `runN/digests/gui_forms_property_range_engine_K_tests.tsv` | each property-range case: label, write kept or refused, the value read back, values outside the declared range, failures; the runner adds each case it resumed past a `fail_fast` | case |
| `runN/digests/gui_forms_bit_flip_*_tests.tsv` | each bit-flip case: label, kept or refused, what it reported (outside the range, persists, narrower) and failed | case |
| the same files, keys `<case>/frame` | the size and FNV-1a digest of the case's last offscreen raster capture: the rendered frame | case |
| `runN/tests_repeat.tsv` (runs 2 and later) | outcomes of the tests `--repeat-tests` selects (default: the property-range and bit-flip tests) | test |

The digests come from the property-range and bit-flip tests themselves. When
`GUI_FORMS_DIVERGENCE_DIGEST_DIR` is set, CMake passes `-DDIGEST=` to
`cmake/property_range_engine.cmake` and `cmake/bit_flip_runner.cmake`, which
in turn pass `--digest` to the programs. Without it, nothing is written.

## Neutralised sources

- `TZ=UTC` and `LC_ALL=C` for every run. `STX_SIMD_LEVEL` and the case-trace
  variables are cleared.
- `GUI_FORMS_BIT_FLIP_CASE_SECONDS` is the same in all three builds
  (`--case-seconds`, default 120). An `-O0` case would otherwise outrun the
  10-second default and diverge by time.
- Every test's limit is multiplied by `--slowdown` (default 10) in all
  three test trees alike (`GUI_FORMS_DIVERGENCE_SLOWDOWN`), so a limit that
  only the `-O0` build would hit cannot make the builds diverge.
- The digest lines hold labels, counts, values and pixel digests only, never
  an address or a time.

Address randomisation stays on, deliberately. An address-dependent output
then differs between two runs of one build, and the comparator reports it as
`nondeterministic` rather than blaming a build.

## The self-check

Before the oracle runs, the job runs `gui_forms_divergence_probe`
(`tools/divergence/divergence_probe.cpp`, built with
`GUI_FORMS_DIVERGENCE_PROBE`) twice in each build:

- A seeded uninitialised read must come out as `A|B=C`.
- A seeded heap address must come out as `nondeterministic`.
- The clean probe must agree everywhere.

If any of these fails, the job stops.

## Running it

On the M4 or the Linux build host, in the environment a local
`tools/ci_tests.py` run uses, with a gui_forms checkout at the commit
`gui_forms.lock` pins:

```sh
python3 -B tools/divergence/divergence_builds.py --work ../divergence-work \
    --gui-forms ../gui_forms --baseline-base <previous checkpoint>
```

- Each build gets `WORK/gui_forms-X`, `WORK/sdk-X`, `WORK/stx-package-X`,
  `WORK/packed-X` (its test cache) and `WORK/tests-X`.
- Outputs go to `WORK/results/X/runN/`. The report goes to standard output,
  `WORK/report.txt` and `WORK/report.json`.
- `--skip-build` reruns the oracle on existing trees.
- `--launcher ccache` caches compiles.
- `--ctest-args` narrows a triage rerun, for example `-R` or `-LE`.

The comparator also runs on its own:

```sh
python3 -B tools/divergence/compare_divergence.py --results WORK/results \
    --baseline tools/divergence/baseline.txt
```

## Per checkpoint

1. Run the STXlib job first, then this one on the checkpoint's gui_forms and
   test heads, with `--baseline-base` set to the previous checkpoint.
2. Triage each `DIVERGENCE` line by its class:
   - `nondeterministic`: remove the source.
   - `A|B=C`: an uninitialised read, or undefined behaviour under the
     shipped licences. Rerun the case under the sanitize kind.
   - `A=C|B`: wrapping, aliasing, null checks or loop finiteness.
   - `A=B|C`: optimisation-dependent; reduce it before calling it a compiler
     bug.
   - `A|B|C`: all three differ.
   - `missing`: a case or test that ended differently. The runner's
     `fail_fast` lines and ctest's outcome show how.
3. Fix the construction. A divergence that cannot be fixed at this
   checkpoint goes into `tools/divergence/baseline.txt` as
   `output TAB key TAB class TAB reason`, with the reviewed reason, in a run
   without `--baseline-base`. `unreviewed` reasons are refused.
4. The baseline only shrinks. A stale line fails the run until it is
   removed, and with `--baseline-base` a line the earlier checkpoint did not
   have fails it too.

Each report line names the output, the key, the class and its meaning. Every
run's value is shown against the first, with the first differing byte, an
excerpt and the bytes in hex. The header names the build identities: the
added flags, the flags of both CMake caches, both commits, the compiler and
the system.

## What it does not see

The job compares bytes, and agreement between the builds is not evidence
that the code is free of undefined behaviour. Its blind spots:

- undefined behaviour that the optimiser did not exploit;
- cases and tests the suite does not drive;
- results that the builds happen to treat alike;
- test logs and timings, which are not compared;
- non-determinism that did not differ between the runs made;
- the frames of tests other than the bit-flip battery, whose pixel-hash
  tests count only by their outcome.

It does not replace the sanitize kind (ASan, UBSan) or MemorySanitizer. The
report states these limits in its own output.
