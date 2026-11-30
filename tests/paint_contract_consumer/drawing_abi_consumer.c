/* An installed consumer of the drawing ABI, which the C ABI library
   (GUIForms::CAbi) holds, through the installed header and that one shared
   library. It checks what negotiation promises: a request for a version
   fills that version's table prefix and reports its size (ABI 0.4: up to
   recorder_draw_string_in_rect), and a request for the header's newest
   version (1.1) fills the whole table. With the 0.4 table it records a
   gapped band, a gapped polyline and per-cell colours. */
#include <gui_forms/drawing_c_api.h>

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expression) do { \
    if (!(expression)) { \
        fprintf(stderr, "drawing_abi_consumer:%d: %s\n", __LINE__, #expression); \
        return 1; \
    } \
} while (0)

int main(void) {
    gd_api_v0 api;
    gd_handle recorder = {0};
    gd_handle pen = {0};
    gd_handle brush = {0};
    uint64_t count = 0;
    const gd_point upper[4] = {{0, 2}, {1, 3}, {2, NAN}, {3, 2}};
    const gd_point lower[4] = {{0, 0}, {1, 0}, {2, 0}, {3, 0}};
    const gd_rect cells[2] = {{0, 0, 1, 1}, {1, 0, 1, 1}};
    const gd_color colors[2] = {{UINT32_C(0xffff0000), 0}, {UINT32_C(0xff0000ff), 0}};

    /* The header's newest version: the whole table. The library reports
       its table's size; a different size means the installed library and
       this header come from different GUI.Forms versions (an SDK older or
       newer than the source tree built against it): version skew, expected
       when mixing trees, not a library defect. */
    memset(&api, 0, sizeof(api));
    api.struct_size = sizeof(api);
    CHECK(gd_get_api_v0(GD_ABI_VERSION_1_1, &api) == GD_OK);
    if (api.struct_size != sizeof(api)) {
        fprintf(stderr,
                "drawing_abi_consumer:%d: the library's 1.1 drawing table is %u bytes and this header's %u: version "
                "skew between the installed SDK and the header this consumer was compiled with (rebuild the SDK "
                "from the same tree), not a drawing ABI failure\n",
                __LINE__, (unsigned)api.struct_size, (unsigned)sizeof(api));
        return 1;
    }
    CHECK(api.abi_version == GD_ABI_VERSION_1_1);

    /* ABI 0.4, with room for the whole table: the library fills the 0.4
       prefix alone (recorder_fill_band, 0.4's first entry, onwards to the
       entry before recorder_draw_string_in_rect, 0.5's first) and reports
       that prefix's size, not the header's. */
    memset(&api, 0, sizeof(api));
    api.struct_size = sizeof(api);
    CHECK(gd_get_api_v0(GD_ABI_VERSION_0_4, &api) == GD_OK);
    CHECK(api.struct_size == offsetof(gd_api_v0, recorder_draw_string_in_rect));
    CHECK(api.abi_version == GD_ABI_VERSION_0_4);
    CHECK(api.recorder_fill_band != NULL);
    CHECK(api.recorder_draw_string_in_rect == NULL);
    CHECK(api.recorder_create(&recorder) == GD_OK);
    CHECK(api.pen_create((gd_color){UINT32_C(0xff000000), 0}, 1.0, &pen) == GD_OK);
    CHECK(api.solid_brush_create((gd_color){UINT32_C(0x800000ff), 0}, &brush) == GD_OK);
    /* One band run (indices 0 and 1), one polyline run, two colours. */
    CHECK(api.recorder_fill_band(recorder, brush, upper, lower, 4) == GD_OK);
    CHECK(api.recorder_draw_polyline_runs(recorder, pen, upper, 4) == GD_OK);
    CHECK(api.recorder_fill_rectangles_each(recorder, cells, colors, 2) == GD_OK);
    CHECK(api.recorder_command_count(recorder, &count) == GD_OK && count == 4U);
    CHECK(api.release(brush) == GD_OK);
    CHECK(api.release(pen) == GD_OK);
    CHECK(api.release(recorder) == GD_OK);
    return 0;
}
