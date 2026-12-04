# The kernel lab

Generate (gui_forms `src/render/frame/frame_generate.cpp`) draws a frame's
paint items with stx_skia's kernels, one route per item kind
(`src/render/frame/frame_routes.hpp`). The lab is where one kernel is made
faster without touching the rest. Each proof program links one kernel file
and one proof file against a frozen base, and replays a recorded corpus of
real frames through that kernel.

## The brief

**Read these first.** Every lab coder works from
`~/Developer/work/conv/PERFORMANCE_REVIEW.md` and its source, §2 of
`reference/focus_labs/PERFORMANCE_FOCUS_STUDIES.md` in the projects
repository (`~/Developer/work/paths/projects`).

- §2 gives the nine principles, which come from the DDC:
  1. bookkeeping per block;
  2. a window sliding over slack;
  3. tables longer than their period;
  4. the producer writes the consumer's layout;
  5. the shape fixed before the loop;
  6. each datum loaded once and shared;
  7. independent chains overlap;
  8. the working set in L1;
  9. measured against an exact reference.

  It also gives the two properties that follow from them: the state between
  calls is two integers and a buffer, and the inner loop holds no decision.
- PERFORMANCE_REVIEW.md reads kernels against the nine principles one at a
  time. Read your kernel the same way: a table of where it breaks each
  principle, then the reformalizations ranked by expected yield.
- Keep every bit. A change may alter flow, layout or scheduling. It may not
  alter the arithmetic of a pixel unless the proof's bound allows it, and
  then only with that stated.

**What a proof says.** Each proof prints one line per kind it proves:

```
kernel_lab proof=rrect_proof kernel=generator_kernels.cpp kind=rounded_rect_fill items=812
  equivalent=yes bound=6 max_diff=3 old_ns=1203400 kernel_ns=402100 faster
  principles met=8,9 unmet=- unassessed=1,2,3,4,5,6,7 base=<test cache commit>
```

(It is one line in the output; it is wrapped here.)

- **items:** the corpus items of that kind the kernel drew.
- **equivalent:** yes when every item landed within `bound` of the old
  painter route's pixels. `max_diff` is the largest channel difference.
- **old_ns and kernel_ns:** the summed times of the old route (taken at
  capture) and of the kernel (the least of five draws per item). The word
  after them says which is faster.
- **principles:** which of the nine the kernel meets.
  - 8 and 9 are measured:
    - 8 is met when every item's one-row working set fits a 32 KiB L1. The
      row set is a destination row, a coverage row and a source row: a
      proxy for a row-at-a-time kernel.
    - 9 is met when the kernel is equivalent to the old route, which is the
      exact reference.
  - 1 to 7 are declared in the proof's `KernelDeclaration`, from your
    reading of the kernel. They print as unassessed until you declare them.
    Declare one met only when the kernel's inner loop shows it, and say
    where in the proof's comment.

The proof returns 0 when every kind is equivalent, 1 when one is not, and 2
on a usage or corpus error.

## Programs

| Proof | Kernel file (stx_skia `src/`) | Kinds |
|---|---|---|
| `blit_proof` | `blit_kernels.cpp` | fill_store, fill_blend, pixels_in_place, coverage_mask |
| `rrect_proof` | `generator_kernels.cpp` | rect_fill, rounded_rect_fill, rect_stroke, rounded_rect_stroke |
| `line_proof` | `generator_kernels.cpp` | line |
| `path_proof` | `generator_kernels.cpp` | path_fill, path_stroke |

The kinds routed to the painter have no proof:
- pixels_other;
- coverage_kept;
- gradient, because stx_skia's ramps interpolate the stops as given, while
  the painter expands them to linear light;
- shadow, because stx_skia blurs with SVG's three boxes, while the painter
  uses Skia's mask blur;
- glyphs.

A proof for one of these comes with the kernel that computes the painter's
function.

`kernel_lab.hpp` is the shared driver: it reads the corpus (through its
split, below), redraws, compares, times and prints. `corpus_split` makes
the split on its own.

## The frozen base

- **The base is the test cache.** The lab links the test cache's
  `gui_forms_controls`, `gui_forms_skia` and `stx_skia` libraries. The cache
  variable `GUI_FORMS_KERNEL_LAB_BASE` names that base, and it must be the
  configured `GUI_FORMS_TEST_CACHE`. Each output line carries the cache's
  commit.
- **The fresh kernel replaces the base's.**
  `GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE` names the stx_skia tree whose
  `src/<kernel file>` is compiled into the proof. It is compiled with
  stx_skia's own flags and definitions. Because that object is linked
  before the archives, its definitions stand in for the archive's member of
  the same file, so the program runs your kernel and the base's everything
  else.
- **Edit the kernel file only.** The headers must stay the base's, or the
  base and the kernel disagree on the types. A change that needs a new
  interface is a change to stx_skia and GUI.Forms, not a lab change.

```
cmake -S gui_forms_tests -B build-lab -DGUI_FORMS_TEST_CACHE=<cache> \
      -DGUI_FORMS_BUILD_KERNEL_LAB=ON -DGUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE=<stx_skia tree>
```

## The corpus

The corpus format is version 1, defined in gui_forms
`src/render/frame/frame_corpus.hpp`. A corpus is a capture of real frames:
each item of a kernel kind, with the area's pixels before the item, the
pixels after the old route drew it, and that route's time.

- **The paint profile workload:**
  `GUI_FORMS_FRAME_CORPUS=<file> gui_forms_paint_profile_workload <output>`.
  It records one untimed extra frame per case, labelled
  `<phase>/<page>/<scale>/<damage percent>`. That covers:
  - the damage bands;
  - every Gallery page at scales 1 and 2 (the Gallery pages);
  - every page re-recorded;
  - the draw rows.
- **Your own frames:** call `set_frame_corpus_capture` around the frames you
  want, with a `FrameCorpusWriter` on a sink of your own, as
  `tests/frame_corpus_tests.cpp` does.

No PlaySuite-like frame exists in gui_forms_tests. A live surface's frame
keeps its transaction walk and is not drawn by Generate, so the corpus
could not hold one anyway.

Version the corpus with the base. A corpus captured on one base proves
kernels against that base's painter.

## The split

A proof reads only its kinds. Given a corpus file, it reads the split
beside it, `<corpus>.kinds/`: one corpus file per kind, holding only that
kind's items routed to the kernel that takes them, each after its own
frame record (`corpus_split.hpp`; the folder, `corpus_split_files.hpp`).
At base 5ffc0d8c5 the whole corpus is 19 GB, and reading it was almost
all of a proof's 21 s; most of it is painter kinds (glyphs, gradients,
shadows) that no proof draws.

- **Made once per corpus.** The first proof to find the split missing, or
  made for another corpus size or base, makes it in one pass over the
  corpus. `corpus_split <corpus>` makes it on its own, and the setup runs
  it once after the capture.
- **`index.txt`** in the folder names the corpus's size and the base, then
  the items and bytes of each kind.
- **The files are corpora.** Records are copied byte for byte, so each
  file is a version 1 corpus read by the same reader.
- **Usage:** `<proof> <corpus file>` reads through the split; `<proof>
  <split folder>` reads that folder, if it was made on the proof's base;
  `<proof> <corpus file> --whole` reads the whole corpus, as before.
- The last line says what was read: `read=split bytes_read=<n>`.

`gui_forms_frame_corpus_tests` holds the split on a hand-made corpus.

## Diagnostics

Three switches in the environment, read by the driver:

- **`KERNEL_LAB_DIFF=<n>`** prints up to n items per kind beyond their bound.
  Each gets its input (map, box, clip, rect, radii, line ends, stroke width,
  colours), its old and kernel times, how many pixels differ, its worst pixel
  (before, the old route's after, the kernel's) and the old and kernel
  values along the worst pixel's row. It is how to tell which side is wrong.
- **`KERNEL_LAB_ALL=1`** prints every item that way, within its bound or
  not, to find where a kind's time goes.
- **`KERNEL_LAB_ROUTE_SNAP=1`** is an experiment on the route, not the
  kernel. The input's clip is snapped to whole pixels before the draw, each
  edge rounded halves upward as Skia's aliased clipRect rounds the painter's
  clip, and a fill_store's box is snapped as fill_rect snaps it. It shows
  what a route that snaps as the painter does would draw.

## Experiments

`experiments/` holds programs built against the same base, outside CMake,
by `experiments/labexp.sh` (run on the M4; the outputs go to the lab's
`exp/`):

- `labexp.sh exp <name>` builds `experiments/<name>.cpp` with the lab's two
  kernel files.
- `labexp.sh route <proof>` builds a proof with a copy of gui_forms' route
  in the lab's `route/frame_kernel.cpp` and both kernel files. A proof
  program links one kernel file, so its line measures that file alone.
  A route build measures the route and both files together, as Generate
  runs them.
- `best.sh <binary> [n]` runs a proof n times and keeps each kind's least
  kernel time. The M4 is shared, and one run moves by up to 2x.
- `rows_dump.cpp` and `rows_compare.py` check that two builds of
  generator_kernels.cpp write the same coverage, byte for byte, over random
  rounded rectangles and rings on whole pixels. `blend_dump.cpp` does the
  same for blit_kernels.cpp's coverage blend.
- `ring_phases.cpp` times a ring's generator and blend apart.
- `ring_corners.cpp` shows how the painter covers a stroked rectangle's
  corner pixels.
- `route_frame_kernel.patch` is the route change the 2026-12-04 lines below
  were measured with (gui_forms `src/render/frame/frame_kernel.cpp`). To try
  it, copy the base's source of that file to the lab's `route/` and apply
  the patch there.

## Findings, base 5ffc0d8c5 (2026-12-04)

Which side was wrong, for each inequivalence:

- **rect_fill (26), line (31), most of rounded_rect_stroke (54): the
  route.** The painter's clip is Skia's aliased clipRect, whose edges round
  to whole pixels. The route hands the clip to the blitters as it is, and
  they weigh a fractional clip edge by its area. That is exact area
  coverage, but it is not what the painter draws. Under
  `KERNEL_LAB_ROUTE_SNAP=1` rect_fill is 0 and line 2.
- **fill_store (104): the route.** Its box is not snapped, so the store
  weighs a fractional edge (owner decision L-Q8 snaps it). Snapped, it is 0.
- **rounded_rect_stroke, the rest (up to 49): the painter.** The square
  corners of a stroke with no radius are the four outer corner pixels. The
  old route reaches `Painter::stroke_rounded_rect_corners`, which folds the
  four radii into their largest and calls `stroke_rounded_rect`. That grows
  a radius of 0 to half the stroke width outside, so the outer corners are
  rounded (`ring_corners.cpp` shows the canvas at 232 and 191 where the
  corpus has 231 and 186). The kernel keeps a square corner square, as the
  route documents, and that is the exact ring.
- **fill_blend's time: the route.** 45 of its 51 items fill with alpha 0.
  The painter's canvas drops them (`SkPaint::nothingToDraw`), while the route
  generates the coverage before the blend drops it.

