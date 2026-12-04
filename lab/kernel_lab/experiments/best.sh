#!/bin/zsh
# Runs a proof binary n times on the split and prints each kind's line with
# the least kernel_ns of the runs: the M4 is shared, and one run is noisy.
# Usage (from the lab): zsh <this> <binary> [n]; the environment passes through.
B=$1; N=${2:-3}
for i in $(seq $N); do $B corpus/v1.corpus.kinds; done | grep ' kind=' | awk '
{ k=""; ns=0; for(i=1;i<=NF;i++){ if($i ~ /^kind=/) k=$i; if($i ~ /^kernel_ns=/){ split($i,a,"="); ns=a[2]+0 } }
  if(!(k in best) || ns<best[k]) { best[k]=ns; line[k]=$0 } if(!(k in order)){ order[k]=++n; keys[n]=k } }
END { for(j=1;j<=n;j++){ l=line[keys[j]]; sub(/ principles.*/,"",l); sub(/kernel_lab proof=/,"",l); print l } }'
