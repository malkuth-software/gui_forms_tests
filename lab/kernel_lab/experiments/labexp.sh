#!/bin/zsh
# Builds a kernel lab experiment against the frozen base, linked as the
# proofs are (README.md, "Experiments"), into <lab>/exp/:
#   zsh labexp.sh exp <name>     experiments/<name>.cpp (or <lab>/exp/<name>.cpp)
#   zsh labexp.sh route <proof>  the proof with <lab>/route/frame_kernel.cpp, a copy of
#                                gui_forms' route to try route changes -> exp/route_<proof>
#   zsh labexp.sh routeexp <name>  an experiment with that route copy -> exp/<name>
#   zsh labexp.sh tree <target> <gui_forms tree> [<experiment.cpp>]
#                                the lab target (a proof, corpus_split or the paint
#                                workload; or an experiment built as the proofs are)
#                                with gui_forms' frame route and the raster compiled
#                                from a gui_forms tree (its frame_*.cpp and
#                                skia_raster.cpp, the base's other objects as they
#                                are) -> exp/tree/<target>
# An experiment takes the lab's stx_skia/src/generator_kernels.cpp and
# blit_kernels.cpp; a route binary links the proof's own objects from the lab's
# build (its kernel files among them), so it measures the kernels and the route
# together. <lab> is $KERNEL_LAB, or the M4's lab.
set -e
LAB=${KERNEL_LAB:-/Volumes/Storage/gui_forms_integration/kernel-lab}
HERE=${0:A:h}
source $LAB/labenv.sh
MODE=$1; N=$2; E=$LAB/exp; mkdir -p $E
SRC=$LAB/gui_forms_tests/.cache/test-cache/local-macos-arm64/source
strip_cc() { sed -e 's#^/opt/homebrew/bin/ccache ##' -e 's# -MD -MT .*##'; }
cd $LAB/build
if [ $MODE = tree ]; then
  # The tree's frame route and raster, compiled with the base library's flags
  # (its build's, less the style plugin), then the target's own objects with
  # the tree's headers first, linked over the base's archives (an object
  # given before the archives replaces the archive member it defines whole).
  TREE=${3:?a gui_forms tree}; X=${4:-}
  TC=$LAB/gui_forms_tests/.cache/test-cache/local-macos-arm64
  O=$E/tree; mkdir -p $O/lib $O/$N
  ninja -t commands rrect_proof > $O/rrect_cmds.txt
  P=$(grep -F "lab/kernel_lab/rrect_proof.cpp" $O/rrect_cmds.txt | grep -v '^: &&' | head -1 | strip_cc)
  STDLIB=$(print -r -- "$P" | grep -o -- '-nostdinc++ -isystem "[^"]*"')
  SYSROOT=$(print -r -- "$P" | grep -o -- '-isysroot [^ ]*')
  CXX=$(print -r -- "$P" | cut -d' ' -f1)
  LIBFLAGS="-DGUI_FORMS_REFERENCE_ARITHMETIC=1 -DSK_DISABLE_EFFECT_DESERIALIZATION -DSK_DISABLE_TRACING -DSK_GAMMA_APPLY_TO_A8 -DSK_R32_SHIFT=16 -I$TREE/src/render/skia/raster -I$TREE/include -I$TREE/src/render/text/shaping -isystem $TC/build/stx-package/stx/include -isystem $TC/build/stx-package/build/include/stx_skia/skia -isystem $TC/build/stx-package/build/include $STDLIB -O3 -DNDEBUG -std=c++20 -arch arm64 $SYSROOT -mmacosx-version-min=14.0 -fPIC -fvisibility-inlines-hidden -ffp-contract=off"
  LIBOBJ=()
  for F in render/frame/frame_image_painter render/frame/frame_kernel render/frame/frame_corpus render/frame/frame_generate render/frame/frame_shadow render/skia/raster/skia_raster core/display/recording_painter/recording_painter; do
    B=$O/lib/${F:t}.o; LIBOBJ+=($B)
    eval "$CXX $LIBFLAGS -c $TREE/src/$F.cpp -o $B" &
  done
  # The target's own objects (an experiment's in place of a proof's), the
  # tree's headers first.
  if [ -n "$X" ]; then
    C=$O/rrect_cmds.txt; T=rrect_proof
  else
    ninja $N >/dev/null; C=$O/${N}_cmds.txt; ninja -t commands $N > $C; T=$N
  fi
  L=$(grep '^: &&' $C | grep -F -- "-o $T " | head -1 | sed -e 's#^: && ##' -e 's#&& :$##')
  INC="-I$TREE -I$TREE/include -I$TREE/src/render/skia/raster -I${HERE} -I${HERE:h}"
  for CMD in ${(f)"$(grep -v '^: &&' $C | grep -F -- " -c " | grep -F "CMakeFiles/$T.dir/")"}; do
    OBJ=$(print -r -- "$CMD" | grep -o -- ' -o [^ ]*' | head -1 | cut -c5-)
    SRCF=$(print -r -- "$CMD" | grep -o -- ' -c [^ ]*' | head -1 | cut -c5-)
    NEW=$O/$N/${OBJ:t}
    if [ -n "$X" ] && [[ $OBJ == *rrect_proof.cpp.o ]]; then SRCF=$X; NEW=$O/$N/${X:t:r}.o; fi
    # A lab source this script's lab holds is compiled from there, so that
    # its quoted includes (kernel_lab.hpp) are this lab's too.
    if [[ $SRCF == */lab/kernel_lab/* ]] && [ -f ${HERE:h}/${SRCF:t} ]; then SRCF=${HERE:h}/${SRCF:t}; fi
    CMD="$(print -r -- "$CMD" | strip_cc | sed -e "s# -I# $INC -I#") -o $NEW -c $SRCF"
    (cd $LAB/build && eval "$CMD") &
    L=${L/ $OBJ / $NEW }
  done
  wait
  FIRST=$(print -r -- "$L" | grep -o -- " $O/$N/[^ ]*" | head -1)
  L=${L/$FIRST/$FIRST ${LIBOBJ[*]}}
  L=${L/-o $T /-o $O/$N/$N }
  eval "$L"
  exit 0
fi
if [ $MODE = route ]; then
  # The proof's own commands: its compile line, and its link line.
  ninja -t commands $N > $E/${N}_cmds.txt
  P=$(grep -F "lab/kernel_lab/$N.cpp" $E/${N}_cmds.txt | grep -v '^: &&' | head -1 | strip_cc)
  L=$(grep '^: &&' $E/${N}_cmds.txt | grep -F -- "-o $N " | head -1)
  ninja $N
  eval "$P -I$SRC/src/render/frame -c $LAB/route/frame_kernel.cpp -o $E/route.o"
  O=CMakeFiles/$N.dir/lab/kernel_lab/$N.cpp.o
  LK=$(print -r -- "$L" | sed -e 's#^: && ##' -e 's#&& :$##' -e "s#$O#$O $E/route.o#" -e "s#-o $N #-o $E/route_$N #")
  eval "$LK"
  exit 0
fi
C=$LAB/out/rrect_cmds.txt
[ -s $C ] || ninja -t commands rrect_proof | tail -3 > $C
P=$(sed -n 1p $C | strip_cc)
K=$(sed -n 2p $C | strip_cc)
eval "$K -c ../stx_skia/src/generator_kernels.cpp -o $E/gen.o" &
eval "$K -c ../stx_skia/src/blit_kernels.cpp -o $E/blit.o" &
F=$HERE/$N.cpp; [ -f $F ] || F=$E/$N.cpp
eval "$P -I$HERE -c $F -o $E/$N.o"
EXTRA=""
if [ $MODE = routeexp ]; then
  eval "$P -I$SRC/src/render/frame -c $LAB/route/frame_kernel.cpp -o $E/route.o"
  EXTRA=$E/route.o
fi
wait
LK=$(sed -n 3p $C | sed -e 's#^: && ##' -e 's#&& :$##' -e "s#CMakeFiles/rrect_proof.dir/lab/kernel_lab/rrect_proof.cpp.o#$E/$N.o $EXTRA $E/blit.o#" -e "s#CMakeFiles/rrect_proof.dir/[^ ]*generator_kernels.cpp.o#$E/gen.o#" -e "s#-o rrect_proof#-o $E/$N#")
eval "$LK"
