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
| `blit_proof` | `blit_kernels.cpp` | fill_store, fill_blend, pixels_in_place, pixels_other, coverage_mask |
| `rrect_proof` | `generator_kernels.cpp` | rect_fill, rounded_rect_fill, rect_stroke, rounded_rect_stroke |
| `line_proof` | `generator_kernels.cpp` | line |
| `path_proof` | `generator_kernels.cpp` | path_fill, path_stroke |
| `gradient_proof` | `gradient_kernels.cpp` | gradient (painter kind) |
| `shadow_proof` | `shadow_kernels.cpp` | shadow (painter kind) |
| `glyph_proof` | `glyph_kernels.cpp` | glyphs (painter kind) |
| `composite_proof` | `blit_kernels.cpp` | coverage_mask, pixels_in_place (made items) |
| `made_proof` (tree experiment) | all | hairlines, turned shapes, shaped clips, scaled and resampled rasters (made items) |

pixels_other is proved by blit_proof from a corpus captured with
claude/kernel-retire, which routes it to the kernel; on an older corpus,
`retake` draws its items (below, "Findings, declines").

## Painter kinds

gradient, shadow and glyphs are routed to the painter, so the corpus holds
no kernel line for them, and a kind may have few items or none. Their
proofs make their own items and draw each twice on a 192 x 144 or 240 x 180
frame, at scales 1, 1.5 and 2 (`painter_cases.hpp`):
- by the old painter, SkiaRaster's call as generate_paint_item makes it;
- by the route, the code gui_forms' frame route runs (`gradient_route.hpp`,
  `shadow_route.hpp`, mirrored in gui_forms `frame_kernel.cpp`), over the
  same background.

The background is opaque on the left three quarters and transparent on the
right quarter, with translucent stripes, so every blend case is crossed.
The whole frame is compared. A set's line is printed with ` set=<name>`. A
set marked as a painter defect below is printed but does not decide the
return code.

- **gradient_proof:** sets linear, radial_circle, radial_ellipse, focal,
  conic and conic_turned (a nonzero start angle), 40 items per scale each,
  with stops near-hard (0.001 apart), rounded outlines and fractional
  edges. Given a corpus, it also redraws the corpus's gradients
  (`set=corpus`). The split keeps painter-route items of the kinds a proof
  redraws (`painter_kind_proved`).
- **shadow_proof:** sets outer_square, outer_rounded, inset_square,
  inset_rounded and outer_corners (four different radii). Blur 0 stays
  with the painter (the route does not take it). Each set runs twice: as a
  draw, and as a kept blend (`_kept`): the coverage is made once before the
  timing, as paint_keeper would keep it, and the timed route only blends it
  (`make_kept_shadow`, `blend_kept_shadow`).
- **glyph_proof:** sets one_piece, pieces_apart and pieces_meeting,
  stroke-like coverage pieces under no clip, a fractional clip and a
  rounded one. The old route is a copy of the glyph rasterizer's
  `composite_pieces` and the base's `composite_text_coverage`. Given a
  corpus, it also redraws the corpus's glyph items the kernel takes
  through `draw_frame_kernel_input` (`set=corpus`). The corpus set holds
  bound 1 (below, "Findings, base d9c6036bb").
- **composite_proof:** kept products as `PaintListWriter::emit_kept`
  writes them (an identity map, on whole device pixels): kept coverage
  (coverage_mask) and a kept part raster in place (pixels_in_place), sets
  whole_clip and fractional_clip, drawn by `generate_paint_item` and by
  `frame_kernel_input` with `draw_frame_kernel_input`. The corpus has no
  coverage items (keeping is suspended in a capture), and its part
  rasters' clips have no fractional edge over them.

The corpus at base 5ffc0d8c5 holds 3 gradients (linear, padded, three
stops), no shadows, and 24 glyph items. The glyph items record no text,
so they cannot be redrawn.

From gui_forms claude/kernel-glyphs on (corpus version 3) all three kinds
have real cases:
- gradient and shadow are routed to their kernels. A blurred shadow is
  kept at its first write (its blur a kept product), and a costly gradient
  may be, so a capturing paint_profile_workload suspends keeping for the
  whole run (`set_paint_keeping_suspended`): every shadow and gradient
  then reaches the corpus as its own kind.
- glyphs: kept text is a glyph item carrying the painter's run coverage
  (the cache prepare_commands fills), which the glyph kernel takes when it
  was made at the frame's scale and phase; such a record carries the
  coverage in its source, so it is redrawn. Any other run stays the
  painter's and records no text.

`kernel_lab.hpp` is the shared driver: it reads the corpus (through its
split, below), redraws, compares, times and prints. `corpus_split` makes
the split on its own.

## Setting up the lab

`lab-setup.sh <r2 run>` (on the M4, with `labenv.sh` beside it in the lab)
freezes the base from r2's last full build, configures, builds the
proofs, the split and the workload, captures the corpus, splits it once,
runs the proofs and times one kernel edit. Its record is `out/status`.
Copy both to the lab before running it.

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

The corpus format is defined in gui_forms
`src/render/frame/frame_corpus.hpp`: version 1 at base 5ffc0d8c5; version
2 (claude/kernel-route) adds a radial gradient's radii; version 3
(claude/kernel-glyphs) drops coverage_kept; version 4 (claude/kernel-retire)
adds an item's transform flag (`FrameKernelInput::transformed`), which the
reader finds from the map and the frame's scale in older versions; version
5 (claude/kernel-painter-last) adds the rest of a turned map, a shaped
clip's coverage and outline, a pixels item's source and sizes, and a glyph
run's state (`FrameTextState`, why its kept coverage is or is not current)
with its text and font, and captures items inside shaped clips (each drawn
by the old route under the clips around it). The
reader reads every older version. A corpus is a capture of real frames:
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

No PlaySuite-like frame exists in gui_forms_tests (the version 5 corpus holds
no live surface). A live surface's frame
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
all of a proof's 21 s; most of it is items of kinds a proof does not read
(pixels_other and coverage_kept, 11122 and 12232 items).

- **Made once per corpus.** The first proof to find the split missing, or
  made for another corpus size or base, makes it in one pass over the
  corpus. `corpus_split <corpus>` makes it on its own, and the setup runs
  it once after the capture.
- **`index.txt`** in the folder names the corpus's size and the base, then
  the items and bytes of each kind.
- **The files are corpora.** Records are copied byte for byte, so each
  file is a corpus of the source's version, read by the same reader.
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
  in the lab's `route/frame_kernel.cpp`, linked with the proof's own
  objects from the lab's build (its kernel files among them), into
  `exp/route_<proof>`. Every proof builds this way, the painter kinds'
  too. A route build measures the route and the kernels together, as
  Generate runs them.
- `labexp.sh routeexp <name>` builds an experiment with the route copy.
  The base's FrameKernelInput has no transform flag, so make the copy with
  `python3 route_emulation.py <gui_forms>/src/render/frame/frame_kernel.cpp
  <lab>/route/frame_kernel.cpp`, which keeps the flag beside the input
  (from frame_kernel_input for made items, from the frame's scale for
  corpus items).
- `declines.cpp` counts what frame_kernel_takes declines in a whole
  corpus, by reason, and what pixels_other holds (the split keeps only
  taken items, so it reads the whole corpus).
- `retake.cpp` (routeexp) draws every item the capture did not take but
  the route copy does over its `before`, against its `after`; it also
  counts what the copy still declines and what it no longer takes.
- `labexp.sh tree <target> <gui_forms tree> [<experiment.cpp>]` builds a
  lab target, or an experiment built as the proofs are, with gui_forms'
  frame route and the raster compiled from a gui_forms tree (its
  `src/render/frame/*.cpp` and `skia_raster.cpp`) over the base's archives,
  into `exp/tree/<target>`: proofs, the census and the paint workload of a
  branch, before any full build. Proofs judge an item by the capture's
  route and by the tree's frame_kernel_takes.
- `census.cpp` (tree) puts every item of a version 5 corpus in a case
  (glyph runs by state, pixels by source and how they are drawn, items
  under a shaped clip or a turned map, hairlines), counts what is declined
  per case (with sample runs), and draws the newly taken cases against the
  old route.
- `best.sh <binary> [n]` runs a proof n times and keeps each kind's least
  kernel time. The M4 is shared, and one run moves by up to 2x.
- `rows_dump.cpp` and `rows_compare.py` check that two builds of
  generator_kernels.cpp write the same coverage, byte for byte, over random
  rounded rectangles and rings on whole pixels. `blend_dump.cpp` does the
  same for blit_kernels.cpp's coverage blend.
- `ring_phases.cpp` times a ring's generator and blend apart.
- `painter_kinds.cpp` counts the corpus's items per kind and how many the
  kernel takes, and prints each gradient's and shadow's input and each
  glyphs item's box (the corpus facts under "Painter kinds").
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

Painter kinds (`gradient_proof`, `shadow_proof`, `glyph_proof`):

- **conic_turned: the painter.** The painter's sweep runs from the start
  angle to start + 360 and clamps, so a conic with a nonzero start
  angle shows the clamped end colour where the turn wraps (up to 240). The
  route wraps a whole turn from any start.
- **outer_corners: the painter.** draw_box_shadow and
  draw_inset_box_shadow take one radius, the top-left. The route draws
  the payload's four (up to 197 where they differ).
- **Shadow times: the painter's cache.** Skia's mask cache keeps the
  blurred nine-patch between the five timed draws, so the painter's least
  time is a cache hit. Drawn each time, the route is 1.1 to 1.4 times
  slower (runs on the shared M4 move by 10%). Kept, as the design keeps a
  blur, the route only blends, and is 4 to 40 times faster than the cached
  draw (outer 0.57 to 0.59 ms against 2.36 to 5.08; inset 0.38 to 0.39
  against 15.05 to 15.38, 120 items), with the draw's max_diff.
- **Gradient times: the ramp is kept.** The linear-light ramp (about 5 us)
  is built once per item before the timing, as the payload keeps it. The
  route is then faster than the painter's shader on every shape (120
  items: linear 1.60 ms against 2.37, radial 2.33 to 2.48 against 2.85 to
  3.10, focal 2.50 against 2.93, conic 2.27 against 2.99). The corpus set
  still builds its ramp per item.
- **Glyph times: the pieces.** One piece is faster than the old composite
  (77 us against 176 for 200 items). Several pieces are slower (382
  against 310), because each row walks the pieces.

## Findings, base d9c6036bb (2026-12-04)

The route at w34 snapped every kind's clip to whole pixels, as the
painter's canvas clips. Three kinds are drawn by the painter's own
composites instead, which clip antialiased to the clip's fractional edges
(`TextCompositeClip`, read by `composite_text_coverage` and
`composite_part_raster`):
- **glyphs (corpus, up to 115): the route.** 924 of 12384 items differed
  where the clip cut the run between pixels: the painter weighed the edge
  row or column by its area, the route kept or dropped it whole.
- **coverage_mask, pixels_in_place (made, fractional_clip, up to 186 and
  155): the route**, for the same reason. The corpus's part rasters never
  met a fractional edge, so blit_proof showed none.

claude/kernel-retire gives these kinds the composite clip
(`frame_kernel.cpp`, `composite_clip`): the clip as it is, except inside a
transform group (`FrameKernelInput::transformed`: the map over the
picture's scale is more than a translation, as generate_paint_item's
`open_own` decides), where the composites give way to Skia's draws and the
clip is snapped. Kept coverage is drawn with no group. Measured with
`labexp.sh route` on a route copy that stands in for the flag (the base's
input has none): glyphs corpus max 1, composite_proof max 2.

- **glyphs' last level: the painter.** The 24 items left at 1 lie inside
  a scaling group, where the painter's kept text goes to Skia's A8 mask
  blit (`draw_mask_image`). It weighs coverage c as (c + 1) / 256, the
  kernel as c / 255; at c = 172 over (195, 216, 246) in (21, 55, 101) the
  exact red is 77.6, the kernel's 78, Skia's 77.

Every kind, at this base with the composite clip:

| Kind | Items | max | Verdict |
|---|---|---|---|
| fill_store | 3437 | 0 | equivalent |
| fill_blend | 134 | 1 | equivalent |
| pixels_in_place | 900 + 240 made | 0, 2 | equivalent |
| coverage_mask | 240 made | 2 | equivalent |
| rect_fill | 2887 | 1 | equivalent |
| rounded_rect_fill | 317 | 2 | equivalent |
| rect_stroke | 175 | 0 | equivalent |
| rounded_rect_stroke | 259 | 49 | kernel more exact (square corners, above) |
| line | 6289 | 2 | equivalent |
| path_fill | 63 | 2 | equivalent |
| path_stroke | 15 | 1 | equivalent |
| gradient | 720 made + 3 | 4 | equivalent; conic_turned kernel more exact |
| shadow | 1200 made | 4 | equivalent; outer_corners kernel more exact |
| glyphs | 600 made + 12384 | 0, 1 | equivalent (1 is Skia's rounding, above) |
| pixels_other | - | - | painter only: no kernel |

The painter stays for the items a kernel declines
(`frame_kernel_takes`): turned maps, shaped clips, hairlines and trimmed
strokes, text whose kept coverage is not current, and part rasters not
drawn one to one.

## Findings, declines, base d9c6036bb (2026-12-04)

What frame_kernel_takes declined in the w34 corpus (`declines`), by how
often it occurs, and what claude/kernel-retire does with it (`retake`
against the route copy):

| Declined | Items | Old route | Now |
|---|---|---|---|
| pixels_other: a baked material's raster, one to one | 11033 | 90.9 ms | taken, max 0, 31.7 ms |
| pixels_in_place under a map of the picture's scale (2) | 620 | 227.2 ms | taken, max 0 |
| pixels_in_place on a fractional origin | 309 | 11.0 ms | taken, max 0 (with the above 117.1 ms) |
| pixels_other with no raster (images, patterns, live) | 232 | 3.8 ms | the painter's |
| text whose kept coverage is not current | 45 | 0.2 ms | the painter's (open, below) |
| outer shadow of no blur | 27 | 0.4 ms | taken, max 1 |
| trimmed stroked path | 24 | 0.5 ms | taken, max 2 |
| pixels_other raster inside a scaling group | 18 | 0.6 ms | the painter's (Skia resamples) |
| hairlines, turned maps | 0 | - | none in the corpus |
| shaped clips | 0 | - | not captured: items inside a shaped clip are drawn with their scope |

- **Rasters: placement.** composite_part puts a raster's first pixel on
  the device pixel nearest its origin as the canvas maps it (in float);
  composite_part_scaled does so for both corners and blends unscaled when
  they span the raster's own size. The kernel now places from the item's
  rectangle and map the same way (`nearest_device_pixel`), at any picture
  scale, and takes a baked material's raster from its box less the
  outset. Inside a transform group it takes only a plain raster under a
  unit map on whole pixels, which Skia draws one to one.
- **Text not current: open.** The 45 records carry no text (only kept
  coverage is recorded), so the corpus cannot say why the memo was not
  current (absent, other text, another scale or phase, rotated). The
  painter shapes and rasterizes such runs itself; a kernel route needs
  the run prepared before the frame. Next: record the reason in the
  corpus.
- **Times.** The sharp shadow (0.68 ms against 0.39) and the trimmed
  strokes (0.86 against 0.47) are slower than Skia's draws; both are rare.

Left to the painter in the w34 corpus: 250 pixels_other items (232 with
no raster, 18 in scaling groups) and the 45 glyph runs, 4.6 ms of the
old route's time. Nothing the capture took is declined now.

## Findings, painter's last jobs, base d9c6036bb + 1c0e92f4e (2026-12-04)

Corpus version 5 from the paint workload at claude/kernel-painter-last
(`census`, proofs built with `labexp.sh tree`). The capture ran beside an
r2 build, so its old-route times are high by an unknown share.

- **Text not current (45 in w34): 21 blank, 24 vertical.** The 21 are runs
  of spaces whose kept coverage, made for this scale and phase, holds no
  pixel: now `blank`, taken, drawn as nothing. The 24 ("One", "Two",
  "Three") are vertical runs (TextOrientation not horizontal); their
  coverage is prepared at the settle too (OrientedTextMemo, Painter::
  prepare_commands), and no stale run (another scale, phase or text) occurs
  in the corpus: every horizontal kept run is current at the frame. Left:
  a kernel reading OrientedTextMemo (the turned run's plan and key).
- **pixels_other without a raster (232): images and patterns, no live
  surface.** 223 images at the frame's scale, 6 images at 0.71, 3 image
  patterns, 0 live surfaces. An image is now read from the painter's
  registry (FrameGenerator::set_image_source, SkiaRaster::Impl::
  frame_image) and blitted where it is drawn one to one: 113 of the 223.
  The other 110 (stretched or off whole pixels), the 6 and the 3 patterns
  stay the painter's. Live surfaces: none to prove on; not routed.
- **Rasters in scaling groups (18): materials, still the painter's.** They
  are baked materials, which the painter draws again from their layers at
  another scale; no bake resample matches that. Plain rasters inside a
  scaling group are now resampled (Skia's linear filter, from the reduced
  copy the painter prepared at the settle where the group shrinks them,
  PartImageMemo): made set within 1.
- **Shaped clips: kernels under Skia's clip.** The painter's own draws lie
  under Skia's antialiased (supersampled) clip of the outline, not the
  recorded exact-area mask; the kernels of those kinds now build that clip
  from the outline the record carries (kept for the next item under the
  same clip). The composites' kinds keep the recorded mask (now flattened at
  the painter's 1/16 pixel) or, for a rounded clip, the composites' own
  (bounds rounded by the largest radius). Corpus: 281 items, all within 6
  (rect_fill 77 max 6, path_fill 135 max 6, gradient 27 max 2, glyphs 39
  max 0). Generate now draws a shaped clip's kernel items with their kernels
  and the rest under the clips around them.
- **Hairlines and turned maps:** none drawn under a turned map in the
  corpus; hairlines 3997 taken, 54 rounded-rectangle hairlines up to 12
  (the square-corner difference above).

Made cases (`made_proof`, 120 each over scales 1, 1.5, 2; refused 0):

| Set | Max | Old | Kernel |
|---|---|---|---|
| hairline | 2 | 0.17 ms | 0.53 ms (slower) |
| turned | 6 | 1.42 ms | 0.84 ms |
| shaped_clip | 9 (118 of 120 within 6) | 2.05 ms | 1.63 ms |
| scaled_raster | 0 | 0.55 ms | 0.54 ms |
| resampled_raster | 1 | 0.62 ms | 1.15 ms (slower) |

The shaped-clip misses (7 and 9) are one-pixel edges where Skia's clip and
draw scan converters differ from stx's path coverage.

## Findings, image painter and job 4, base d9c6036bb + 1177f4110 (2026-12-04)

Corpus version 6 (the image plan added) from the paint workload at
claude/kernel-painter-last; proofs built with `labexp.sh tree`.

- **One image painter** (`src/render/frame/frame_image_painter.cpp`). The
  route plans each image draw once (FrameImagePlan: scale and origin per
  axis, the device rect, the wrap and the edges) and the painter fixes the
  map's shape before its loops: tap tables per axis (first tap, second tap,
  12-bit weight, the wrap folded into the indices), edge coverage per
  column and row for antialiased edges. One to one with whole edges blits
  blocks of the source straight in; everything else runs in bands of at
  most 64 KB: a row blend over the band's column span, a column filter (or
  a pick where x is exact), one blend per band. It takes images (drawn,
  stretched, from the reduced copy the settle prepares where a draw
  shrinks), image patterns (tile, mirror, clamp), part rasters drawn off
  their own size, and baked materials. It replaces the separate bilinear
  kernel and the blit kernel's raster cases.
- **Materials at another scale** are baked again at the settle for that
  scale (the Preparer bakes when the raster is composited at a scale other
  than the canvas's), and the route blits the kept bake. The 18 materials
  at 0.71 in the corpus still find no bake at that scale in the capture and
  stay the painter's: not yet traced (the workload may not run the
  Preparer for that group).
- **Vertical text** reads the coverage the oriented text path prepares at
  the settle (the turned and rotated run plans behind OrientedTextMemo,
  keyed as the painter keys them) and blends it with the coverage kernel.
  The corpus's 24 vertical runs have no kept coverage in the workload
  (`not_kept`), so the corpus does not exercise this path; the unit tests
  do not either.
- **Live surfaces** go to the blit kernel (the latest frame, copied where
  it lands on whole pixels and is opaque at full opacity, blended
  otherwise). None in the corpus; PlaySuite proves them.
- **Hairlines** are Skia's anti-hairline ported (SkScan_Antihair: 26.6
  ends, 16.16 positions, four orientations, lines over 511 pixels halved,
  the line first cut to fixed point's range and to the clip grown by a
  pixel, as AntiHairLineRgn cuts it) and written straight into the target,
  with a contained line's loops testing nothing. Without the cut, the
  halving point moved and line_proof showed one pixel at 9.

Made cases (`made_proof`, 120 each over scales 1, 1.5, 2; refused 0):

| Set | Max | Old | Kernel |
|---|---|---|---|
| hairline | 2 | 0.077 ms | 0.072 ms (warm; cold 0.163 against 0.154) |
| resampled_raster | 1 | 0.58 ms | 0.31 ms |
| scaled_raster | 0 | 0.52 ms | 0.53 ms |
| turned | 6 | 1.40 ms | 0.84 ms |
| shaped_clip | 9 (as before) | 1.92 ms | 1.54 ms |

Corpus proofs: pixels_in_place 1829 items max 0, 174 ms against 328 ms;
pixels_other 11235 items max 5, 39.7 ms against 100 ms (images one to one
113, scaled 80 max 1, at 0.71 6 max 5, patterns 3 max 1); line 6289 items
max 2, 8.5 ms against 16.9 ms. Still declined: 30 images with no raster,
18 materials at 0.71, 24 vertical runs not kept.

The checkpoint base (`app-base-checkpoint-2026-12-04-after`) holds an SDK
install and the checkpoint tool only, no packed test cache and no stx_skia
tree, so `lab-setup.sh` cannot set the lab up on it; the lab stays on
d9c6036bb. The lab's tree copy also needs the base's `surface_root.hpp`
(the worktree's differs) to link the workload.

## Findings, checkpoint base b0104327a (2026-12-04)

The lab now stands on `app-base-checkpoint-2026-12-04-after` (gui_forms
b0104327a, its test cache and stx tree); the old base, build and trees are
in `old-d9c/`. The surface_root.hpp substitution is no longer needed.
Every proof was run again on corpus v11 from the rebased tree: results as
on d9c6036bb, with pixels_other at max 1 (11253 items, 44 ms against 82).

- **Materials at 0.71.** They had no rebake because a baked material's
  command carried no renderer cache and the Preparer skipped every
  non-translating group. Both are fixed. The painter now draws the kept
  bake under a scaling group too, and the frame route snaps the clip there
  as the painter's canvas does. All 18 are taken, max 1.
- **Repeated captures.** Each capture draws with its own framebuffer
  painter. A chunk prepared for the first capture's painter kept shaping
  whose text engine was gone, so the second capture sent those runs to the
  painter (node-graph: 456 kernel items, then 356). Preparation is now
  keyed by a painter epoch. To check it in the lab without a full build,
  `exp/labexp_extra.sh` links extra archives (the probe's and the
  application's), and the lab copies keep SurfaceRoot's and DisplayChunk's
  layout by holding the epoch in file statics.
