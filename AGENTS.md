This is not a paperwork exercise. Think and talk like an engineer, if you're reading this, you are an engineer.  Do not replace a requested objective with a nearby objective that is easier to implement and verify.

Be trustworthy and correct. 

## Roles

 There is only one Integrator and only one Coordinator at a time. 

The **Coordinator** turns what the owner wants into work, and answers for the whole of it. It writes each worker's task, gives any set of files to one worker at a time, has finished work reviewed, and decides the order in which it lands. It keeps track of every branch so that nothing is lost, records the owner's decisions in the owner's words, and brings the owner the choices that are the owner's to make. It does not write features or run builds. A coordinator may need to resume their work and memory on a new machine or with a new context. Their knowledge should always be kept in their desk.

A **Desk** is a folder in `malkuth-software/projects/desks/`, where context can be restored fresh to find what is decided, what needs progress and what is waiting. When you take a role, read its desk first. While you hold it, keep the desk true, so that if it were you, you could inherit its contents on a new machine at any moment without loss. Only the role's holder writes at its desk. Workers have no desk: they hand in one file per branch at the Coordinator's desk, and their report is the rest.

The **Integrator** makes separate pieces of work into one that builds. It merges finished branches, builds them together once, runs the tests, fixes small breakage, pushes, and sees CI through to green. A fault in the design goes back to the Coordinator with the evidence. It does not add features, redesign, or make a failure pass by weakening the test.

A **worker** writes a change and its tests, commits to its own branch, and reports what changed, what was not checked, and what would prove it wrong. It does not build, push or merge. You should aim to minimize tool calls and to intelligently chain tool requests, and if coding, to plan and then perform an edit correctly. Do not stop when your context fills, your autocompaction keeps you going. If your task looks wrong, say so before you do it.

When you find something that needs doing and is not your job, say so in your report. Someone has that job, and may already be doing it.

It is of vital importance that you carefully follow the coding styles established below, made prominent and featured here to ensure they will be followed.

# GUI.Forms tests: guardrails

This repository holds GUI.Forms' tests (owner, 2026-10-29 and 2026-11-17).
It never compiles GUI.Forms: it builds against the test cache that
`gui_forms.lock` names (gui_forms `tools/test_cache.py`; see README.md).
The library, its build, packaging and smoke check stay in
malkuth-software/gui_forms, whose AGENTS.md governs them.

- A test that needs a library change lands after that change is published
  as a test cache; move the pin with `python3 tools/update_lock.py <commit>`.
  Never patch, copy or vendor library sources here to get ahead of the pin.
- A few tests compile library sources under test-only definitions (the
  Windows DIB and prepared-text host variants, the offscreen raster
  factory, the surface and web host rules): they compile them from the
  cache's `source/` tree, never from a copy.
- Verify like CI: `python3 tools/ci_tests.py` is the entry point locally and
  in CI, with the same inputs (`--archive ... --unpinned` for a gui_forms tree
  of your own). Build and run on the M4, never on a laptop.
- Warnings count as failures where gui_forms counts them; ninja keeps going
  past a failure (`-k 0`) so one run lists every error.

## Code style (mandatory)

All first-party C++ and Objective-C++ in this repository follows the house
style. Its canonical text is `HOUSE_STYLE.md` on the `main` branch of
`malkuth-software/notes`
(https://github.com/malkuth-software/notes/blob/main/HOUSE_STYLE.md). Read it
in full before writing or changing code. One line per section, in its order
(most important first, the owner's 2026-10-27 ranking), so a skim still covers
all eleven:

1. **Memory use:** every datum has an owner and a lifetime; allocate before
   repeated processing and reuse; transfer ownership explicitly; raw
   addresses only at boundaries; name storage operations (fill, reserve,
   reset, clear, release) precisely; check size arithmetic; keep borrows
   valid through use (a function returning a borrow of an argument deletes
   its rvalue overload; declare a borrower after what it borrows); memory
   errors and undefined behaviour are defects in tests too, checked by
   sanitizer runs of the whole suite.
2. **Failure and foreign interfaces:** say what a failure leaves behind;
   validate before mutating; explicit results for expected alternatives and
   exceptions only at subsystem boundaries; switches and state machines keep
   a default that reaches one fallback; foreign interfaces state types,
   counts, ownership and errors, and take entry-point types from their
   declarations, never retyped by hand.
3. **Types and values:** spell types; separate confusable quantities (byte
   offsets and character positions, identities and indices) with wrapper
   types; one numeric precision per computation; named record fields, enums
   and explicit initialization; state array shape and capacity versus live
   length.
4. **Objects and authority:** parents own children and back links only
   observe; cross authority boundaries through named capabilities; define
   the fallback when an owner disappears (reject stale identities, stop
   revoked callbacks).
5. **Callbacks and execution:** named targets with explicit context; specify
   event order, reentrancy and revocation; complete a state change before
   notifying, and carry nothing taken from state across a call into
   application code; name asynchronous work, completion, cancellation and
   shutdown; one execution context per piece of mutable state.
6. **Procedures and data:** state inputs, outputs and permitted mutation;
   fill caller-supplied storage for bulk work; name intermediate forms; state
   overlap rules.
7. **Admitted abstractions:** standard algorithms with named predicates;
   templates for declared choices; virtual dispatch and type erasure only
   where runtime variation is required; no universal callable frameworks or
   speculative portability layers.
8. **Repeated kernels:** no decisions inside the loop: a per-element branch
   marks an unfinished formulation, so find the reformulation rather than
   evaluating both alternatives; break the local paradigm, then restore
   exactness with corrections outside the interior, proved against a kept
   reference; bookkeeping lives outside the loop; then layout, hoisting and
   stated numerical freedoms.
9. **Statements and expressions:** write in execution order; no lambdas or
   anonymous callbacks; one recognizable operation per expression; calculate,
   then return; break chains that hide types, state or allocation.
10. **Source layout and comments:** meaningful source boundaries with the
    main sequence easy to find; no accessors or wrappers that add no
    invariant; explain non-obvious dimensions, lifetimes and surprising
    operations; remove stale comments.
11. **C++ spelling:** no `auto`, trailing returns or structured bindings;
    `(*pointer).member` instead of `->`; no lambdas; hand-written comparisons
    (no `= default`); no coroutines or ranges pipelines.

Match the surrounding code's naming and comment density.

Before committing, run the checks the `house-style` job runs, with
gui_forms' tools from the cache's source tree (`<cache>` is the directory
`tools/fetch_test_cache.py` prints; the tools need template_harness at
`<cache>/template_harness`, at `<cache>/source/harness.lock`'s commit):

```text
python3 -B <cache>/source/tools/check_house_style.py tests tools
python3 -B <cache>/source/tools/check_lifetime_rules.py tests tools
python3 -I <cache>/source/tools/check_std_rules.py --config tools/std_rules.toml
python3 -B tools/check_test_registration.py --root .
python3 -B tools/check_test_asserts.py --root .
python3 -B <cache>/source/tools/abi_class_tables.py --check --tests-root .
python3 -B <cache>/source/tools/generate_library_docs.py --check --tests-root .
```

The last two check the files gui_forms' generators write here (the C# hook
test, the documentation examples) against the pinned tree; regenerate them
with the same tools without `--check`.

## Layout

- `tests/`: the test sources, fixtures, goldens and consumer projects.
- `CMakeLists.txt`: loads the cache (`GUIFormsTestCache.cmake`), then the
  sections in `cmake/sections/`, cut from gui_forms in their original order.
- `cmake/`: the test runtime, the shared runners, the shared precompiled
  headers, the area labels and the test-only CMake scripts.
- `tools/`: `ci_tests.py`, `fetch_test_cache.py`, `update_lock.py`, the
  engine gate, the layout oracle, the sanitizer suppressions, the test-only
  checks and labs.

Run the termination driver on the M4 against a built sanitizer bundle.

```sh
~/.local/bin/m4build -- sh tests/run_macos_termination_fixture.sh /Volumes/Storage/gui_forms_integration/codex-forms-8e714b3ce136/test-native/gui_forms_macos_termination_fixture.app
```
