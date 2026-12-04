#!/bin/zsh
# Builds a kernel lab experiment against the frozen base, linked as the
# proofs are (README.md, "Experiments"), into <lab>/exp/:
#   zsh labexp.sh exp <name>     experiments/<name>.cpp (or <lab>/exp/<name>.cpp)
#   zsh labexp.sh route <proof>  the proof with <lab>/route/frame_kernel.cpp, a copy of
#                                gui_forms' route to try route changes -> exp/route_<proof>
#   zsh labexp.sh routeexp <name>  an experiment with that route copy -> exp/<name>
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
