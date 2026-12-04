# Makes the lab route copy from gui_forms' frame_kernel.cpp: the base's
# FrameKernelInput has no `transformed`, so the copy keeps it beside.
import sys,re
s=open(sys.argv[1]).read()
emu='''// LAB EMULATION (the base's FrameKernelInput has no `transformed`).
thread_local bool lab_flag_valid = false;
thread_local bool lab_flag = false;
thread_local double lab_frame_scale = 0.0;
bool lab_transformed(const FrameKernelInput& input) {
    if (lab_flag_valid) return lab_flag;
    if (lab_frame_scale > 0.0) {
        if (input.kind == FrameRouteKind::coverage_mask) return false;
        const double inverse = 1.0 / lab_frame_scale;
        return !input.axis_aligned || input.map_a * inverse != 1.0 || input.map_d * inverse != 1.0;
    }
    return input.kind == FrameRouteKind::glyphs && input.map_a != 1.0 && input.map_a != 2.0 && input.map_a != 3.0;
}
'''
s=s.replace("namespace gui_forms::render::frame {\n","namespace gui_forms::render::frame {\n"+emu,1)
n=s.count("input.transformed = drawn_in_transform_group(*kind, paint.map, batch_scale * item.frame.scale);")
assert n==1
s=s.replace("input.transformed = drawn_in_transform_group(*kind, paint.map, batch_scale * item.frame.scale);",
 "lab_flag = drawn_in_transform_group(*kind, paint.map, batch_scale * item.frame.scale);\n    lab_flag_valid = true;")
k=s.count("input.transformed")
s=s.replace("input.transformed","lab_transformed(input)")
assert s.count("!frame_kernel_written[index]")==1
s=s.replace("!frame_kernel_written[index]","false /* LAB: every kind written */")
open(sys.argv[2],'w').write(s)
print("reads replaced",k)
