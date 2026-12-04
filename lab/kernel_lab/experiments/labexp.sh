#!/bin/zsh
# Builds a kernel lab experiment against the frozen base, linked as the
# proofs are (README.md, "Experiments"), into <lab>/exp/:
#   zsh labexp.sh exp <name>     experiments/<name>.cpp (or <lab>/exp/<name>.cpp)
#   zsh labexp.sh route <proof>  the proof with <lab>/route/frame_kernel.cpp, a copy of
#                                gui_forms' route to try route changes -> exp/route_<proof>
# Both take the lab's stx_skia/src/generator_kernels.cpp and blit_kernels.cpp,
# so a route binary measures both kernel files and the route together.
# <lab> is $KERNEL_LAB, or the M4's lab.
set -e
LAB=${KERNEL_LAB:-/Volumes/Storage/gui_forms_integration/kernel-lab}
HERE=${0:A:h}
source $LAB/labenv.sh
MODE=$1; N=$2; E=$LAB/exp; mkdir -p $E
C=$LAB/out/rrect_cmds.txt
[ -s $C ] || ninja -C $LAB/build -t commands rrect_proof | tail -3 > $C
SRC=$LAB/gui_forms_tests/.cache/test-cache/local-macos-arm64/source
P=$(sed -n 1p $C | sed -e 's#^/opt/homebrew/bin/ccache ##' -e 's# -MD -MT .*##')
K=$(sed -n 2p $C | sed -e 's#^/opt/homebrew/bin/ccache ##' -e 's# -MD -MT .*##')
cd $LAB/build
eval "$K -c ../stx_skia/src/generator_kernels.cpp -o $E/gen.o" &
eval "$K -c ../stx_skia/src/blit_kernels.cpp -o $E/blit.o" &
if [ $MODE = route ]; then
  eval "$P -I$SRC/src/render/frame -c $LAB/route/frame_kernel.cpp -o $E/route.o" &
  eval "$P -c $LAB/gui_forms_tests/lab/kernel_lab/$N.cpp -o $E/$N.o"
  OBJS="$E/$N.o $E/route.o $E/blit.o"; OUT=$E/route_$N
else
  F=$HERE/$N.cpp; [ -f $F ] || F=$E/$N.cpp
  eval "$P -I$HERE -c $F -o $E/$N.o"
  OBJS="$E/$N.o $E/blit.o"; OUT=$E/$N
fi
wait
LK=$(sed -n 3p $C | sed -e 's#^: && ##' -e 's#&& :$##' -e "s#CMakeFiles/rrect_proof.dir/lab/kernel_lab/rrect_proof.cpp.o#$OBJS#" -e "s#CMakeFiles/rrect_proof.dir/[^ ]*generator_kernels.cpp.o#$E/gen.o#" -e "s#-o rrect_proof#-o $OUT#")
eval "$LK"
