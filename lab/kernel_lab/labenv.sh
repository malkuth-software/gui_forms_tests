# The kernel lab's shell: sourced before any build in the lab (lab-setup.sh, experiments/labexp.sh).
source ~/Developer/work/env.sh >/dev/null 2>&1
export PATH=/opt/homebrew/opt/llvm@23/bin:/opt/homebrew/bin:$PATH HARNESS_LLVM_RUNTIME=$GUI_FORMS_LLVM_RUNTIME
cd /Volumes/Storage/gui_forms_integration/kernel-lab
