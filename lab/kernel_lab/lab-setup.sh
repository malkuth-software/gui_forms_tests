#!/bin/zsh
# The kernel lab on the M4 (gui_forms_tests lab/kernel_lab; README.md there is the brief).
# Freezes a base from r2's last full build (its packed test cache and its stx_skia tree), configures the
# lab against it with ci_tests' own unpack and configure steps, builds the proofs, the split and the paint
# workload, captures corpus v1, splits it, runs the proofs, and times one kernel edit.
# Usage: zsh lab-setup.sh <r2 run name, e.g. w29>
set -u
RUN=$1
R2=/Volumes/Storage/gui_forms_integration/r2
LAB=/Volumes/Storage/gui_forms_integration/kernel-lab
O=$LAB/out; mkdir -p $O; : > $O/status
st() { echo "$*" >> $O/status; }
source ~/Developer/work/env.sh >/dev/null 2>&1
export PATH=/opt/homebrew/opt/llvm@23/bin:/opt/homebrew/bin:$PATH HARNESS_LLVM_RUNTIME=$GUI_FORMS_LLVM_RUNTIME
st "lab setup from r2 $RUN: gui_forms $(git -C $R2/gui_forms rev-parse --short=9 HEAD) tests $(git -C $R2/gui_forms_tests rev-parse --short=8 HEAD)"

# 1. The frozen base: copies (APFS clones), so later r2 builds cannot move it.
mkdir -p $LAB/base
cp -c $R2/.cache-tests/gui_forms_test_cache-macos-arm64.tar.gz $LAB/base/ && st "base archive frozen: $(shasum -a 256 $LAB/base/*.tar.gz | cut -c1-16)"
[ -d $LAB/gui_forms_tests ] || { mkdir -p $LAB/gui_forms_tests && (cd $R2/gui_forms_tests && COPYFILE_DISABLE=1 tar -cf - --exclude=./.build --exclude=./.cache .) | (cd $LAB/gui_forms_tests && tar -xf -); }
[ -d $LAB/stx_skia ] || cp -cR $R2/stx-$RUN/stx_skia $LAB/stx_skia
st "lab trees: gui_forms_tests $(git -C $LAB/gui_forms_tests rev-parse --short=8 HEAD 2>/dev/null), stx_skia from stx-$RUN"

# 2. Configure through ci_tests' own steps, plus the lab's options.
cd $LAB/gui_forms_tests
python3 -B - $LAB > $O/configure.log 2>&1 <<'EOF'
import os, shutil, subprocess, sys
from pathlib import Path
lab = Path(sys.argv[1])
sys.path.insert(0, str(lab / 'gui_forms_tests' / 'tools'))
import ci_tests, fetch_test_cache
root = lab / 'gui_forms_tests'
build = lab / 'build'
archive = next((lab / 'base').glob('*.tar.gz'))
cache = fetch_test_cache.fetch(fetch_test_cache.Lock(fetch_test_cache.LOCK), 'macos-arm64', 'normal',
                               (root / '.cache' / 'test-cache').resolve(), archive, True)
ci_tests.place_harness(cache)
ci_tests.write_file_api_query(build)
command = ['cmake', '-S', str(root), '-B', str(build), '-G', 'Ninja', '-C', str(ci_tests.local_settings(cache, build)),
           '-DGUI_FORMS_TEST_CACHE=' + cache.as_posix(), '-DGUI_FORMS_BUILD_KERNEL_LAB=ON',
           '-DGUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE=' + str(lab / 'stx_skia'),
           '-DGUI_FORMS_BUILD_BENCHMARKS=ON', '-DGUI_FORMS_BUILD_PAINT_PROFILE=ON']
launcher = shutil.which('ccache')
if launcher:
    command += ['-DCMAKE_%s_COMPILER_LAUNCHER=%s' % (language, launcher) for language in ('C', 'CXX', 'OBJCXX')]
print(' '.join(command), flush=True)
sys.exit(subprocess.run(command).returncode)
EOF
st "configure rc=$? ($(grep -a 'Kernel lab:' $O/configure.log | head -1))"

# 3. The proofs, the split and the workload.
start=$(date +%s)
ninja -C $LAB/build blit_proof rrect_proof line_proof path_proof gradient_proof shadow_proof glyph_proof composite_proof corpus_split gui_forms_paint_profile_workload > $O/build.log 2>&1
st "build rc=$? $(( $(date +%s) - start ))s"

# 4. Corpus v1 from the paint workload.
mkdir -p $LAB/corpus/run
W=$(find $LAB/build -name gui_forms_paint_profile_workload -type f -perm +111 | head -1)
start=$(date +%s)
GUI_FORMS_FRAME_CORPUS=$LAB/corpus/v1.corpus $W $LAB/corpus/run > $O/capture.log 2>&1
st "capture rc=$? $(( $(date +%s) - start ))s, corpus $(ls -la $LAB/corpus/v1.corpus 2>/dev/null | awk '{print $5}') bytes"

# 4b. The per-kind split, once, so no proof pays for it (README.md, "The split").
$LAB/build/corpus_split $LAB/corpus/v1.corpus > $O/corpus_split.txt 2>&1; st "corpus_split rc=$?"

# 5. The proofs.
for proof in blit_proof rrect_proof line_proof path_proof gradient_proof shadow_proof glyph_proof composite_proof; do
  $LAB/build/$proof $LAB/corpus/v1.corpus > $O/$proof.txt 2>&1; st "$proof rc=$?"
done

# 6. One kernel edit: touch generator_kernels.cpp, rebuild rrect_proof, count what compiled, run it.
touch $LAB/stx_skia/src/generator_kernels.cpp
start=$(python3 -c 'import time; print(time.time())')
ninja -C $LAB/build -v rrect_proof > $O/edit-build.log 2>&1
built=$(grep -cE ' -c [^ ]+\.(cpp|cc|c|mm)' $O/edit-build.log)
$LAB/build/rrect_proof $LAB/corpus/v1.corpus > $O/edit-rrect.txt 2>&1
end=$(python3 -c 'import time; print(time.time())')
st "edit: $(grep -oE ' -c [^ ]+\.(cpp|cc|c|mm)' $O/edit-build.log | sed 's# -c ##' | xargs -n1 basename | tr '\n' ' ')($built compiled), edit to result $(python3 -c "print(round($end-$start,1))")s"
st DONE
