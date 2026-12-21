// Windowless capture (owner request 2026-11-11, the theme palette):
// - OffscreenRaster: refused without fonts, made over the bundled faces;
//   an attachment gives a headless window text metrics and a painter and
//   puts the provider back when it ends;
// - Window::capture_control: the subject's area grown by the margin and
//   clipped to the window, with and without the backplane, at a scale and
//   in a colour scheme the window's own settings return from;
// - specimen states: declared states only, published without input, a
//   disabled shown replaces enabled, cleared by an empty set; each route of
//   show_specimen_state;
// - the stock specimen catalogue: one row per anatomy of
//   stock_control_anatomies(), in its order, each row's maker giving a
//   subject of its type, no row near-uniform at rest
//   (stock_specimen_uniform_share) without its stated blank_reason, and
//   every declared state of every subject shown and captured.
// - ImageAtlas deferred fills in real pixels: a slot drawn and filled in the
//   same paint presents its old pixels in that frame and the new ones in the
//   next; the same for a slot drawn and filled during Window::capture_window,
//   which paints as a paint does.
// - a capture at the window's scale leaves no paint dirt, only damage; at
//   another scale it records transiently;
// - exhibit gaps E1-E4: ancestor captures draw a GroupBox and a
//   DateTimePicker as their own do, captures record at their own scale,
//   subtree captures draw the overlays their controls own (ErrorProvider),
//   and the backplane colour is public.

#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/capture/specimen_states/specimen_states.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/check_box.hpp"
#include "gui_forms/controls/check_box_values.hpp"
#include "gui_forms/controls/date_time_picker.hpp"
#include "gui_forms/controls/group_box.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/components/error_provider/error_provider.hpp"
#include "gui_forms/controls/stock_specimens.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/metrics/font_sources/bundled_font_sources.hpp"
#include "gui_forms/paint_framebuffer.hpp"
#include "gui_forms/resources/application_resources/application_resources.hpp"
#include "gui_forms/resources/image_atlas/image_atlas.hpp"
#include "gui_forms/rules/rule/rule.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/presentation/colour_scheme.hpp"
#include "gui_forms/window/window.hpp"
#include "src/core/surface_root/access/surface_tree_access.hpp"
#include "support/test_paths.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <stxlib/optional.hpp>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace gui_forms;

// Registered types whose control still reports its base's anatomy (own
// anatomy pending; the Linux accessibility gallery client lists the same
// two), so their subject cannot name the row's id yet.
bool base_anatomy_pending(std::string_view control_id) noexcept {
    const bool pending = control_id == "wizard_page" || control_id == "help_book_viewer";
    return pending;
}

// A stable ID for a specimen of `control_id`: anatomy ids join words with
// '_', which stable IDs refuse, so they become '-'.
StableId specimen_id(std::string_view control_id) {
    std::string segment(control_id);
    std::replace(segment.begin(), segment.end(), '_', '-');
    StableId id("specimen." + segment);
    return id;
}

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "gui_forms_offscreen_capture_tests: " << message << '\n';
    std::exit(1);
}

// The density a PNG declares in a pHYs chunk right after its IHDR, in
// pixels a metre (both axes equal, unit the metre), or 0.
std::uint32_t png_density(const std::vector<std::byte>& png) {
    constexpr std::size_t at = 33U;
    if (png.size() < at + 21U) return 0U;
    const bool phys = png[at + 4U] == std::byte{'p'} && png[at + 5U] == std::byte{'H'} &&
                      png[at + 6U] == std::byte{'Y'} && png[at + 7U] == std::byte{'s'};
    if (!phys || png[at + 16U] != std::byte{1}) return 0U;
    std::uint32_t across = 0U;
    std::uint32_t down = 0U;
    for (std::size_t index = 0U; index < 4U; ++index) {
        across = (across << 8U) | std::to_integer<std::uint32_t>(png[at + 8U + index]);
        down = (down << 8U) | std::to_integer<std::uint32_t>(png[at + 12U + index]);
    }
    return across == down ? across : 0U;
}

void require(bool condition, const std::string& message) {
    require(condition, message.c_str());
}

std::unique_ptr<OffscreenRaster> made_raster() {
    OffscreenRasterOptions options{};
    options.font_directory = GUI_FORMS_TEST_FONT_DIR;
    OffscreenRasterCreateResult made = OffscreenRaster::create(options);
    require(made.succeeded() && made.error() == OffscreenRasterError::none, "the bundled faces make a raster");
    std::unique_ptr<OffscreenRaster> raster = made.take_raster();
    require(raster != nullptr && !made.take_raster(), "the raster is taken once");
    return raster;
}

// The capture's pixel at (x, y), as B, G, R, A bytes packed in that order
// from the low byte.
std::uint32_t pixel_at(const WindowCapture& capture, std::uint32_t x, std::uint32_t y) {
    const std::size_t at = (static_cast<std::size_t>(y) * capture.pixel_width + x) * 4U;
    std::uint32_t value = 0U;
    for (std::size_t channel = 0U; channel < 4U; ++channel) {
        const std::uint32_t byte = static_cast<std::uint32_t>(capture.bgra[at + channel]);
        value |= byte << (8U * channel);
    }
    return value;
}

void raster_refusals() {
    OffscreenRasterOptions options{};
    options.font_directory = "offscreen-capture-tests-no-such-directory";
    OffscreenRasterCreateResult refused = OffscreenRaster::create(options);
    require(!refused.succeeded() && refused.error() == OffscreenRasterError::fonts_not_found &&
                !refused.detail().empty() && !refused.take_raster(),
            "a directory without the faces is refused, naming it");
    // This test links no host: without a directory the core's own lookup
    // takes the embedded font pack (font pack stage 4), which a development
    // build may replace with GUI_FORMS_FONT_DIR's directory.
    OffscreenRasterCreateResult hostless = OffscreenRaster::create();
    require(hostless.succeeded() && hostless.error() == OffscreenRasterError::none,
            "without a host the embedded pack makes a raster");
    const std::unique_ptr<OffscreenRaster> packed = hostless.take_raster();
    require(packed != nullptr &&
                ((*packed).font_directory().empty() ==
                 (gui_forms::bundled_font_diagnostics().last_source == gui_forms::BundledFontSource::embedded_pack)),
            "a raster from the pack names no directory");
}

void attachment_and_control_capture() {
    const std::unique_ptr<OffscreenRaster> raster = made_raster();
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("root"));
    const std::shared_ptr<Button> button = make_control<Button>(StableId("root.button"), "Capture");
    (*button).set_requested_bounds({20.0, 10.0, 100.0, 30.0});
    (*root).add_child(button);
    Window window(root, {200.0, 80.0});
    window.set_active(true);
    window.perform_layout();
    require(!window.capture_control(button), "a headless window without an attachment captures nothing");
    {
        OffscreenAttachment attached(*raster, window);
        require((*raster).attachments() == 1U && window.text_metrics_provider() != nullptr,
                "an attachment gives the window text metrics");
        OffscreenCaptureOptions options{};
        options.scale = 2.0;
        options.margin = 4.0;
        const std::optional<WindowCapture> light = attached.capture_control(button, options);
        require(light.has_value(), "an attached window captures a control");
        require((*light).logical_size.width == 108.0 && (*light).logical_size.height == 38.0 &&
                    (*light).pixel_width == 216U && (*light).pixel_height == 76U && (*light).scale == 2.0,
                "the area is the bounds grown by the margin, at the scale");
        require((*light).bgra.size() == static_cast<std::size_t>(216U * 76U * 4U), "the pixels are tightly packed");
        require((pixel_at(*light, 1U, 1U) >> 24U) == 255U, "the backplane makes the margin opaque");
        require(window.scale() == 1.0, "the window's scale returns after the capture");

        options.include_backplane = false;
        const std::optional<WindowCapture> bare = attached.capture_control(button, options);
        require(bare.has_value() && (pixel_at(*bare, 1U, 1U) >> 24U) == 0U,
                "without the backplane the margin stays transparent");

        options.include_backplane = true;
        options.colour_scheme.set(ColourScheme::dark);
        const std::optional<WindowCapture> dark = attached.capture_control(button, options);
        require(dark.has_value() && pixel_at(*dark, 1U, 1U) != pixel_at(*light, 1U, 1U),
                "a dark capture draws a dark backplane");
        require(window.presentation_overrides() == nullptr, "the window's overrides return after the capture");

        options.margin = 400.0;
        const std::optional<WindowCapture> clipped = attached.capture_control(button, options);
        require(clipped.has_value() && (*clipped).logical_size.width == 200.0 &&
                    (*clipped).logical_size.height == 80.0,
                "the area is clipped to the window");
        options.margin = -1.0;
        require(!attached.capture_control(button, options), "a negative margin is refused");
        options.margin = 0.0;
        options.scale = 9.0;
        require(!attached.capture_control(button, options), "a scale past 8 is refused");

        OffscreenCaptureOptions whole{};
        const std::optional<WindowCapture> window_picture = attached.capture_window(whole);
        require(window_picture.has_value() && (*window_picture).pixel_width == 200U &&
                    (*window_picture).pixel_height == 80U,
                "an attached window captures itself");
        if (gui_forms::detail::retained_presenting()) {
            // At the window's own scale the capture is gathered from the
            // frame plan, as a frame is, and says so in the draw counts.
            const FrameDrawCounts captured = window.frame_draw_counts();
            require(captured.through_plan && captured.gathered_items > 0U && captured.dropped_items == 0U,
                    "a capture at the window's scale is gathered from the plan");
        }
        std::vector<std::byte> png{};
        require(encode_window_capture_png(*window_picture, png) && png.size() > 8U, "a capture encodes as a PNG");
        // The PNG declares its scale as its density (pHYs after IHDR, pixels
        // a metre): 72 dpi at scale 1, 144 at scale 2, so it opens at its
        // real size.
        require(png_density(png) == 2835U, "a scale-1 capture declares 72 dpi");
        OffscreenCaptureOptions doubled{};
        doubled.scale = 2.0;
        const std::optional<WindowCapture> retina = attached.capture_window(doubled);
        std::vector<std::byte> retina_png{};
        require(retina.has_value() && encode_window_capture_png(*retina, retina_png) &&
                    png_density(retina_png) == 5669U,
                "a scale-2 capture declares 144 dpi");
    }
    require((*raster).attachments() == 0U && window.text_metrics_provider() == nullptr,
            "the attachment's end puts the provider back");
    require(!window.capture_control(button), "after the attachment the window captures nothing again");
}

// An unchanged window captured again is drawn by the same route: every
// capture makes its own framebuffer painter, and the chunks' products (a
// run's shaping among them) are prepared again for it, so the kept text the
// first capture drew through the kernels is not left to the recorded calls
// the second time (operator-station: 412 kernel items fell to 300).
void repeated_capture_keeps_the_kernel_route() {
    if (!gui_forms::detail::retained_presenting()) return;
    const std::unique_ptr<OffscreenRaster> raster = made_raster();
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("root"));
    const std::array<const char*, 3> captions{"Open", "Save as", "Close window"};
    for (std::size_t index = 0U; index < captions.size(); ++index) {
        const std::shared_ptr<Button> button =
            make_control<Button>(StableId("root.button" + std::to_string(index)), captions[index]);
        (*button).set_requested_bounds({20.0, 10.0 + 40.0 * static_cast<double>(index), 140.0, 30.0});
        (*root).add_child(button);
    }
    Window window(root, {200.0, 140.0});
    window.set_active(true);
    window.perform_layout();
    OffscreenAttachment attached(*raster, window);
    const OffscreenCaptureOptions whole{};
    const std::optional<WindowCapture> first = attached.capture_window(whole);
    require(first.has_value(), "the first capture");
    const FrameDrawCounts drawn_first = window.frame_draw_counts();
    const std::optional<WindowCapture> second = attached.capture_window(whole);
    require(second.has_value(), "the second capture");
    const FrameDrawCounts drawn_second = window.frame_draw_counts();
    require(drawn_first.through_plan && drawn_second.through_plan, "both captures are gathered from the plan");
    require(drawn_first.kernel_items > 0U, "the first capture draws items through the kernels");
    require(drawn_second.gathered_items == drawn_first.gathered_items, "the same items are gathered");
    require(drawn_second.kernel_items == drawn_first.kernel_items,
            "a repeated capture draws as many items through the kernels (first " +
                std::to_string(drawn_first.kernel_items) + ", second " + std::to_string(drawn_second.kernel_items) +
                ")");
    require(drawn_second.by_call_items == drawn_first.by_call_items,
            "a repeated capture replays no more recorded calls");
    require((*first).bgra == (*second).bgra, "the two captures agree pixel for pixel");
}

void specimen_states() {
    const std::shared_ptr<CheckBox> box = make_control<CheckBox>(StableId("box"), "Box");
    AnatomyStateSet shown{};
    shown.insert(AnatomyState::hot);
    (*box).set_specimen_states(shown);
    require((*box).anatomy_states().contains(AnatomyState::hot) && !(*box).states().pressed,
            "a shown state is published");
    AnatomyStateSet undeclared{};
    undeclared.insert(AnatomyState::drop_accepted);
    bool refused = false;
    try {
        (*box).set_specimen_states(undeclared);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused && (*box).specimen_states() == shown, "an undeclared state is refused, changing nothing");
    AnatomyStateSet disabled{};
    disabled.insert(AnatomyState::disabled);
    (*box).set_specimen_states(disabled);
    const AnatomyStateSet published = (*box).anatomy_states();
    require(published.contains(AnatomyState::disabled) && !published.contains(AnatomyState::enabled) &&
                (*box).enabled.read(),
            "a shown disabled replaces enabled and leaves the property");
    (*box).set_specimen_states(AnatomyStateSet{});
    require(!(*box).anatomy_states().contains(AnatomyState::disabled), "an empty set ends the presentation");

    const SpecimenStateResult checked = show_specimen_state(*box, AnatomyState::checked);
    require(checked.route == SpecimenStateRoute::value && (*box).check_state.read() == CheckState::checked,
            "checked is the box's value");
    const std::shared_ptr<CheckBox> third = make_control<CheckBox>(StableId("third"), "Third");
    const SpecimenStateResult indeterminate = show_specimen_state(*third, AnatomyState::indeterminate);
    require(indeterminate.route == SpecimenStateRoute::value &&
                (*third).check_state.read() == CheckState::indeterminate,
            "indeterminate makes the box three-state first");
    const std::shared_ptr<CheckBox> pressed = make_control<CheckBox>(StableId("pressed"), "Pressed");
    const SpecimenStateResult press = show_specimen_state(*pressed, AnatomyState::pressed);
    require(press.route == SpecimenStateRoute::presentation &&
                (*pressed).anatomy_states().contains(AnatomyState::pressed),
            "pressed is shown by presentation");
    const SpecimenStateResult off = show_specimen_state(*pressed, AnatomyState::disabled);
    require(off.route == SpecimenStateRoute::value && !(*pressed).enabled.read(), "disabled is the enabled value");
    const SpecimenStateResult none = show_specimen_state(*pressed, AnatomyState::drop_accepted);
    require(none.route == SpecimenStateRoute::not_declared, "an undeclared state is reported, not shown");
    const SpecimenStateResult contrast = show_specimen_state(*pressed, AnatomyState::high_contrast);
    require(contrast.route == SpecimenStateRoute::environment || contrast.route == SpecimenStateRoute::not_declared,
            "high contrast belongs to the window");
}

// The catalogue against the anatomies, then every row made, laid out and
// captured in every declared state.
void stock_catalogue() {
    const std::span<const ControlAnatomy> anatomies = stock_control_anatomies();
    const std::span<const StockSpecimen> rows = stock_specimens();
    require(rows.size() == anatomies.size(), "one stock specimen row per stock anatomy");
    for (std::size_t index = 0; index < anatomies.size(); ++index) {
        require(rows[index].control_id == anatomies[index].control_id,
                "row " + std::to_string(index) + " is " + std::string(anatomies[index].control_id) +
                    ", in the anatomies' order");
        require(find_stock_specimen(anatomies[index].control_id) == &rows[index], "a row is found by its id");
        require(!rows[index].family.empty() && rows[index].size.width > 0.0 && rows[index].size.height > 0.0 &&
                    rows[index].make != nullptr,
                "a row has its family, size and maker");
    }
    require(find_stock_specimen("no_such_control") == nullptr, "an unknown id has no row");

    WindowCapture flat{};
    flat.pixel_width = 8U;
    flat.pixel_height = 8U;
    flat.bgra.assign(8U * 8U * 4U, std::byte{0x80});
    require(stock_specimen_dominant_share(flat, 1U) == 1.0, "one colour is a share of one");
    flat.bgra[(3U * 8U + 3U) * 4U] = std::byte{0x00};
    require(stock_specimen_dominant_share(flat, 1U) == 35.0 / 36.0, "the share counts the inset region only");
    require(stock_specimen_dominant_share(flat, 4U) == 1.0, "an empty region is a share of one");

    const std::unique_ptr<OffscreenRaster> raster = made_raster();
    std::string blank{};
    for (const StockSpecimen& row : rows) {
        const StockSpecimenInstance instance =
            make_stock_specimen(row, specimen_id(row.control_id));
        require(instance.root != nullptr && instance.subject != nullptr && instance.frame != nullptr,
                std::string(row.control_id) + ": a maker gives a root, a subject and a frame");
        Window window(instance.root, row.size);
        window.set_active(true);
        OffscreenAttachment attached(*raster, window);
        window.perform_layout();
        present_stock_specimen(row, instance, window);
        OffscreenCaptureOptions options{};
        const std::optional<WindowCapture> picture = attached.capture_control(instance.frame, options);
        require(picture.has_value(), std::string(row.control_id) + ": the specimen at rest captures");
        // Three pixels in from each edge leave out the subject's own border.
        const double share = stock_specimen_dominant_share(*picture, 3U);
        if (share >= stock_specimen_uniform_share && row.blank_reason.empty()) {
            blank += " " + std::string(row.control_id) + " (" + std::to_string(share) + ")";
        }
    }
    require(blank.empty(), "near-uniform stock specimens without a reason:" + blank);

    std::size_t captured = 0U;
    std::size_t shown = 0U;
    for (std::size_t index = 0; index < rows.size(); ++index) {
        const StockSpecimen& row = rows[index];
        const ControlAnatomy& declared = anatomies[index];
        for (const AnatomyState state : declared.states) {
            const StockSpecimenInstance instance =
                make_stock_specimen(row, specimen_id(row.control_id));
            require(instance.root != nullptr && instance.subject != nullptr, "a maker gives a root and a subject");
            const std::string_view made_id = (*instance.subject).anatomy().control_id;
            require(made_id == row.control_id || made_id == "control" || base_anatomy_pending(row.control_id),
                    std::string(row.control_id) + ": the subject is of the row's type");
            Window window(instance.root, row.size);
            window.set_active(true);
            OffscreenAttachment attached(*raster, window);
            window.perform_layout();
            present_stock_specimen(row, instance, window);
            const SpecimenStateResult result = show_specimen_state(*instance.subject, state);
            if (result.route != SpecimenStateRoute::not_declared && result.route != SpecimenStateRoute::refused) {
                shown = shown + 1U;
            }
            OffscreenCaptureOptions options{};
            const std::optional<WindowCapture> picture = attached.capture_window(options);
            require(picture.has_value(), std::string(row.control_id) + ": a specimen window captures");
            captured = captured + 1U;
        }
    }
    std::cout << "stock catalogue: " << rows.size() << " rows, " << captured << " captures, " << shown
              << " states shown\n";
}

} // namespace

// One opaque colour's premultiplied BGRA pixels for an 8 x 8 slot.
std::vector<std::byte> solid_slot(std::uint8_t blue, std::uint8_t green, std::uint8_t red) {
    std::vector<std::byte> pixels(8U * 8U * 4U, std::byte{0});
    for (std::size_t at = 0U; at < pixels.size(); at += 4U) {
        pixels[at] = std::byte{blue};
        pixels[at + 1U] = std::byte{green};
        pixels[at + 2U] = std::byte{red};
        pixels[at + 3U] = std::byte{255U};
    }
    return pixels;
}

// Draws an atlas slot over its first 8 x 8 units at every paint; the first
// paint after `refill` is set also fills the slot with it (a fill during a
// paint, so deferred).
class AtlasFrameProbe final : public Panel {
public:
    explicit AtlasFrameProbe(StableId id) : Panel(std::move(id)) {}

    void on_paint(Painter& painter, Rect local_damage) override {
        Panel::on_paint(painter, local_damage);
        if (atlas == nullptr) return;
        drawn = (*atlas).draw(painter, *this, slot, Rect{0.0, 0.0, 8.0, 8.0});
        if (refill == nullptr) return;
        const std::vector<std::byte>& pixels = *refill;
        refill = nullptr;
        fill_result = (*atlas).fill(slot, 32U, std::span<const std::byte>(pixels));
    }

    ImageAtlas* atlas{};
    ImageAtlasSlot slot{};
    const std::vector<std::byte>* refill{};
    bool drawn{};
    ImageAtlasError fill_result{ImageAtlasError::none};
};

// Paints `window` whole into a new framebuffer at scale 1 and returns the
// pixel at (x, y) as B, G, R, A bytes.
std::array<std::uint8_t, 4> presented_pixel(Window& window, Size size, std::size_t x, std::size_t y) {
    const Rect whole{0.0, 0.0, size.width, size.height};
    const std::unique_ptr<PaintFramebuffer> framebuffer = window.create_framebuffer(size, 1.0);
    require(framebuffer != nullptr, "the attached window makes a framebuffer");
    require((*framebuffer).begin(window.image_resources(), whole), "the framebuffer begins");
    const stxlib::Optional<PaintReceipt> receipt = window.paint((*framebuffer).painter(), whole);
    (*framebuffer).end();
    require(receipt.present(), "the frame completes");
    const std::span<std::byte> bytes = gui_forms::unchecked_view((*framebuffer).pixels());
    const std::size_t offset = y * (*framebuffer).row_bytes() + x * 4U;
    require(offset + 4U <= bytes.size(), "the pixel is inside the frame");
    const std::array<std::uint8_t, 4> pixel{
        static_cast<std::uint8_t>(bytes[offset]), static_cast<std::uint8_t>(bytes[offset + 1U]),
        static_cast<std::uint8_t>(bytes[offset + 2U]), static_cast<std::uint8_t>(bytes[offset + 3U])};
    return pixel;
}

// Whether each channel is within two steps of `wanted` (B, G, R, A).
bool near_pixel(const std::array<std::uint8_t, 4>& pixel, const std::array<std::uint8_t, 4>& wanted) {
    for (std::size_t channel = 0U; channel < 4U; ++channel) {
        const unsigned value = pixel[channel];
        const unsigned target = wanted[channel];
        if (value + 2U < target || value > target + 2U) return false;
    }
    return true;
}

// A slot drawn and filled in the same paint: the fill is deferred, so that
// frame presents the slot's old pixels (the paint replayed before the fill
// was written); the fill is written when the paint ends and damages the
// panel, and the next frame presents the new pixels.
void atlas_deferred_fill_pixels() {
    const std::unique_ptr<OffscreenRaster> raster = made_raster();
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("atlas-frames"));
    const std::shared_ptr<AtlasFrameProbe> probe = std::make_shared<AtlasFrameProbe>(StableId("atlas-frames.probe"));
    (*probe).set_bounds(Rect{20.0, 10.0, 40.0, 40.0});
    (*root).add_child(probe);
    const Size size{80.0, 60.0};
    Window window(root, size);
    OffscreenAttachment attached(*raster, window);

    ImageAtlasLayout layout{};
    layout.slot_width = 8U;
    layout.slot_height = 8U;
    layout.slot_count = 2U;
    ImageAtlas atlas(window.resources(), layout);
    const ImageAtlasSlot slot = atlas.acquire(1U).slot;
    const std::vector<std::byte> red = solid_slot(0U, 0U, 255U);
    const std::vector<std::byte> blue = solid_slot(255U, 0U, 0U);
    require(atlas.fill(slot, 32U, std::span<const std::byte>(red)) == ImageAtlasError::none,
            "the slot fills red outside a paint");
    (*probe).atlas = &atlas;
    (*probe).slot = slot;
    (*probe).refill = &blue;
    window.perform_layout();

    const std::array<std::uint8_t, 4> old_colour{0U, 0U, 255U, 255U};
    const std::array<std::uint8_t, 4> new_colour{255U, 0U, 0U, 255U};
    const std::array<std::uint8_t, 4> first = presented_pixel(window, size, 24U, 14U);
    require((*probe).drawn && (*probe).fill_result == ImageAtlasError::deferred,
            "the probe drew the slot and its fill during the paint was deferred");
    require(near_pixel(first, old_colour), "the frame that deferred the fill presents the slot's old pixels");
    const ImageAtlasStatistics written = atlas.statistics();
    require(written.deferred_fills == 1U && written.fills == 2U && written.pending_now == 0U,
            "the deferred fill was written when the paint ended");
    require(has_dirty((*probe).dirty(), Dirty::paint), "the written fill damaged the probe for the next frame");

    const std::array<std::uint8_t, 4> second = presented_pixel(window, size, 24U, 14U);
    require(near_pixel(second, new_colour), "the next frame presents the new pixels");
    (*probe).atlas = nullptr;
}

// The capture's pixel at (x, y) as B, G, R, A bytes.
std::array<std::uint8_t, 4> captured_pixel(const WindowCapture& capture, std::uint32_t x, std::uint32_t y) {
    require(x < capture.pixel_width && y < capture.pixel_height, "the pixel is inside the capture");
    const std::uint32_t packed = pixel_at(capture, x, y);
    const std::array<std::uint8_t, 4> pixel{
        static_cast<std::uint8_t>(packed & 0xFFU), static_cast<std::uint8_t>((packed >> 8U) & 0xFFU),
        static_cast<std::uint8_t>((packed >> 16U) & 0xFFU), static_cast<std::uint8_t>((packed >> 24U) & 0xFFU)};
    return pixel;
}

// atlas_deferred_fill_pixels through capture_window: the window paints
// while the capture records and replays, so the probe's fill is deferred,
// the capture shows the slot's old pixels, the fill is written when the
// capture ends and damages the probe, and the next capture shows the new
// pixels.
void atlas_deferred_fill_capture() {
    const std::unique_ptr<OffscreenRaster> raster = made_raster();
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("atlas-capture"));
    const std::shared_ptr<AtlasFrameProbe> probe = std::make_shared<AtlasFrameProbe>(StableId("atlas-capture.probe"));
    (*probe).set_bounds(Rect{20.0, 10.0, 40.0, 40.0});
    (*root).add_child(probe);
    const Size size{80.0, 60.0};
    Window window(root, size);
    OffscreenAttachment attached(*raster, window);

    ImageAtlasLayout layout{};
    layout.slot_width = 8U;
    layout.slot_height = 8U;
    layout.slot_count = 2U;
    ImageAtlas atlas(window.resources(), layout);
    const ImageAtlasSlot slot = atlas.acquire(1U).slot;
    const std::vector<std::byte> red = solid_slot(0U, 0U, 255U);
    const std::vector<std::byte> blue = solid_slot(255U, 0U, 0U);
    require(atlas.fill(slot, 32U, std::span<const std::byte>(red)) == ImageAtlasError::none,
            "the slot fills red outside a capture");
    (*probe).atlas = &atlas;
    (*probe).slot = slot;
    (*probe).refill = &blue;
    window.perform_layout();

    WindowCaptureOptions options{};
    options.scale = 1.0;
    const std::array<std::uint8_t, 4> old_colour{0U, 0U, 255U, 255U};
    const std::array<std::uint8_t, 4> new_colour{255U, 0U, 0U, 255U};
    const std::optional<WindowCapture> first = window.capture_window(options);
    require(first.has_value(), "the first capture completes");
    require((*probe).drawn && (*probe).fill_result == ImageAtlasError::deferred,
            "the probe drew the slot and its fill during the capture was deferred");
    require(near_pixel(captured_pixel(*first, 24U, 14U), old_colour),
            "the capture that deferred the fill shows the slot's old pixels");
    const ImageAtlasStatistics written = atlas.statistics();
    require(written.deferred_fills == 1U && written.fills == 2U && written.pending_now == 0U,
            "the deferred fill was written when the capture ended");
    require(has_dirty((*probe).dirty(), Dirty::paint), "the written fill damaged the probe for the next frame");

    // A capture is refused while the window paints: this one completing
    // shows the first capture ended its paint.
    const std::optional<WindowCapture> second = window.capture_window(options);
    require(second.has_value(), "the second capture completes");
    require(near_pixel(captured_pixel(*second, 24U, 14U), new_colour), "the next capture shows the new pixels");
    (*probe).atlas = nullptr;
}

// A slot no control has drawn (A13): the probe draws it unfilled (refused,
// so its panel shows through) and fills it during the same paint. That frame
// presents no slot pixels; the fill is written when the paint ends and
// repaints the probe, and the next frame presents the new pixels.
void atlas_first_draw_after_deferred_fill() {
    const std::unique_ptr<OffscreenRaster> raster = made_raster();
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("atlas-first"));
    const std::shared_ptr<AtlasFrameProbe> probe = std::make_shared<AtlasFrameProbe>(StableId("atlas-first.probe"));
    (*probe).set_bounds(Rect{20.0, 10.0, 40.0, 40.0});
    (*root).add_child(probe);
    const Size size{80.0, 60.0};
    Window window(root, size);
    OffscreenAttachment attached(*raster, window);

    ImageAtlasLayout layout{};
    layout.slot_width = 8U;
    layout.slot_height = 8U;
    layout.slot_count = 2U;
    ImageAtlas atlas(window.resources(), layout);
    const ImageAtlasSlot slot = atlas.acquire(1U).slot;
    const std::vector<std::byte> blue = solid_slot(255U, 0U, 0U);
    (*probe).atlas = &atlas;
    (*probe).slot = slot;
    (*probe).refill = &blue;
    window.perform_layout();

    const std::array<std::uint8_t, 4> new_colour{255U, 0U, 0U, 255U};
    const std::array<std::uint8_t, 4> first = presented_pixel(window, size, 24U, 14U);
    require(!(*probe).drawn && (*probe).fill_result == ImageAtlasError::deferred,
            "the unfilled slot drew nothing and its fill during the paint was deferred");
    require(!near_pixel(first, new_colour), "the frame that deferred the fill presents no slot pixels");
    require(atlas.filled(slot) && atlas.statistics().unfilled_draws == 1U,
            "the fill was written when the paint ended and the unfilled draw was remembered");
    require(has_dirty((*probe).dirty(), Dirty::paint), "the written fill damaged the probe for the next frame");

    const std::array<std::uint8_t, 4> second = presented_pixel(window, size, 24U, 14U);
    require((*probe).drawn && near_pixel(second, new_colour), "the next frame draws the slot's new pixels");
    (*probe).atlas = nullptr;
}

// Fills its bounds with a colour; a new colour is a paint mark that changes
// what it draws (an unchanged description owes no damage, E-3).
class Swatch final : public Control {
public:
    explicit Swatch(StableId id) : Control(std::move(id)) {}
    void set_colour(const Color colour) {
        colour_ = colour;
        invalidate(invalidation::paint_only);
    }
    void on_paint(Painter& painter, Rect) override { painter.fill_rect(client_rectangle(), colour_); }

private:
    Color colour_{Color::rgba(40, 90, 160)};
};

// A capture at the window's own scale rebuilds a paint-dirty control's
// chunk; the chunk is what the next paint would record, so the control is
// left clean and the screen owes only damage, which take_damage hands over
// (cp32: captures no longer leave controls marked for paint). A capture at
// another scale prepares the frame at the window's scale too, and records
// itself transiently.
void capture_settles_paint() {
    const std::unique_ptr<OffscreenRaster> raster = made_raster();
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("settle"));
    const std::shared_ptr<Swatch> button = make_control<Swatch>(StableId("settle.button"));
    (*button).set_requested_bounds({20.0, 10.0, 100.0, 30.0});
    (*root).add_child(button);
    const Size size{160.0, 60.0};
    Window window(root, size);
    OffscreenAttachment attached(*raster, window);
    window.perform_layout();
    static_cast<void>(presented_pixel(window, size, 1U, 1U));
    static_cast<void>(window.take_damage());

    (*button).set_colour(Color::rgba(200, 60, 40));
    WindowCaptureOptions own{};
    own.scale = window.scale();
    const std::optional<WindowCapture> first = window.capture_window(own);
    require(first.has_value(), "the capture at the window's scale completes");
    require(!has_dirty((*button).dirty(), Dirty::paint), "the capture leaves the button clean");
    const DamageRegion owed = window.take_damage();
    require(!owed.empty(), "the screen owes the capture's rebuilt area as damage");
    const DamageRegion settled = window.take_damage();
    require(settled.empty(), "take_damage hands the damage over once");

    (*button).invalidate(invalidation::paint_only);
    const std::optional<WindowCapture> control = window.capture_control(button);
    require(control.has_value() && !has_dirty((*button).dirty(), Dirty::paint),
            "a control capture at the window's scale leaves the button clean too");
    static_cast<void>(window.take_damage());

    // At another scale: the capture prepares the window's frame first, as
    // every capture does (capture_window: "What the frame owes is described
    // first, its regions collected (E-3)"), so the paint mark is described
    // at the window's own scale and consumed there; the capture's recording
    // at twice the scale is transient and leaves the window's chunk as it
    // was. The button is clean, owes no damage (its description came out
    // equal), and the window still paints its colour.
    (*button).invalidate(invalidation::paint_only);
    WindowCaptureOptions doubled{};
    doubled.scale = window.scale() * 2.0;
    const std::optional<WindowCapture> second = window.capture_window(doubled);
    require(second.has_value(), "the capture at twice the scale completes");
    window.perform_layout();
    require(!has_dirty((*button).dirty(), Dirty::paint),
            "a capture at another scale describes the owed mark at the window's scale first");
    require(window.take_damage().empty(), "the transient recording leaves no damage behind");
    const std::array<std::uint8_t, 4> shown = presented_pixel(window, size, 60U, 25U);
    require(near_pixel(shown, {40U, 60U, 200U, 255U}),
            "the window paints the button from its own chunk after a capture at another scale");
}

// How many pixels of `part` (premultiplied BGRA) differ by more than two
// steps in a channel from `whole` at (left, top) in device pixels, among
// the pixels `part` covers opaquely; `covered` counts those.
struct PixelComparison final {
    std::size_t covered{};
    std::size_t differing{};
};

PixelComparison compare_within(const WindowCapture& part, const WindowCapture& whole, std::uint32_t left,
                               std::uint32_t top) {
    PixelComparison result{};
    for (std::uint32_t y = 0U; y < part.pixel_height; ++y) {
        for (std::uint32_t x = 0U; x < part.pixel_width; ++x) {
            if (left + x >= whole.pixel_width || top + y >= whole.pixel_height) continue;
            const std::array<std::uint8_t, 4> own = captured_pixel(part, x, y);
            if (own[3] != 255U) continue;
            result.covered = result.covered + 1U;
            if (!near_pixel(captured_pixel(whole, left + x, top + y), own)) result.differing = result.differing + 1U;
        }
    }
    return result;
}

// Exhibit gaps E1 and E2: a capture of an ancestor draws a GroupBox and a
// DateTimePicker as their own captures do, at the window's scale and at
// another, where every control is recorded afresh at the capture's scale
// and the retained chunks are untouched.
void ancestor_captures_draw_every_descendant() {
    const std::unique_ptr<OffscreenRaster> raster = made_raster();
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("claim"));
    const std::shared_ptr<GroupBox> group = make_control<GroupBox>(StableId("claim.group"), "Claimant");
    (*group).set_requested_bounds({10.0, 10.0, 180.0, 70.0});
    const std::shared_ptr<DateTimePicker> date = make_control<DateTimePicker>(StableId("claim.date"));
    (*date).set_requested_bounds({10.0, 90.0, 180.0, 26.0});
    (*root).add_child(group);
    (*root).add_child(date);
    Window window(root, {220.0, 130.0});
    window.set_active(true);
    OffscreenAttachment attached(*raster, window);
    window.perform_layout();
    const std::array<double, 2> scales{1.0, 2.0};
    for (const double scale : scales) {
        ControlCaptureOptions options{};
        options.scale = scale;
        options.include_backplane = false;
        const stxlib::Optional<DisplayChunkInfo> chunk_before = (*group).display_chunk_info();
        const std::optional<std::uint64_t> generation_before =
            chunk_before.present() ? std::optional<std::uint64_t>((*chunk_before.value()).generation) : std::nullopt;
        const std::optional<WindowCapture> whole = window.capture_control(root, options);
        const std::optional<WindowCapture> framed = window.capture_control(group, options);
        const std::optional<WindowCapture> picker = window.capture_control(date, options);
        require(whole.has_value() && framed.has_value() && picker.has_value(), "the three captures complete");
        if (!whole || !framed || !picker) return;
        const std::uint32_t at = static_cast<std::uint32_t>(10.0 * scale);
        const PixelComparison group_in_root = compare_within(*framed, *whole, at, at);
        const PixelComparison date_in_root =
            compare_within(*picker, *whole, at, static_cast<std::uint32_t>(90.0 * scale));
        require(group_in_root.covered > 0U && group_in_root.differing == 0U,
                "the ancestor's capture draws the GroupBox as its own capture does (E1)");
        require(date_in_root.covered > 0U && date_in_root.differing == 0U,
                "the ancestor's capture draws the DateTimePicker as its own capture does (E1)");
        if (scale != window.scale() && generation_before.has_value()) {
            const stxlib::Optional<DisplayChunkInfo> after = (*group).display_chunk_info();
            require(after.present() && (*after.value()).generation == *generation_before,
                    "a capture at another scale leaves the retained chunk as it was (E2)");
        }
    }
}

// Exhibit gap E2: a direct capture at twice the window's scale records at
// that scale, so it matches a capture of the window laid out at it, within
// a stated tolerance (text positions may round differently between the two
// layouts): at most 2 % of the covered pixels differ.
void capture_records_at_its_scale() {
    const std::unique_ptr<OffscreenRaster> raster = made_raster();
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("scaled"));
    const std::shared_ptr<Button> button = make_control<Button>(StableId("scaled.button"), "Scaled");
    (*button).set_requested_bounds({10.0, 10.0, 100.0, 30.0});
    (*root).add_child(button);
    Window window(root, {140.0, 60.0});
    window.set_active(true);
    OffscreenAttachment attached(*raster, window);
    window.perform_layout();
    ControlCaptureOptions direct{};
    direct.scale = 2.0;
    direct.include_backplane = false;
    const std::optional<WindowCapture> transient = window.capture_control(button, direct);
    OffscreenCaptureOptions laid_out{};
    laid_out.scale = 2.0;
    laid_out.include_backplane = false;
    const std::optional<WindowCapture> relaid = attached.capture_control(button, laid_out);
    require(transient.has_value() && relaid.has_value() && (*transient).pixel_width == (*relaid).pixel_width &&
                (*transient).pixel_height == (*relaid).pixel_height,
            "both captures complete at the same size");
    if (!transient || !relaid) return;
    const PixelComparison compared = compare_within(*relaid, *transient, 0U, 0U);
    require(compared.covered > 0U && compared.differing * 50U <= compared.covered,
            "a capture at twice the scale draws as the window laid out at it");
}

// Exhibit gap E3: a capture of a subtree draws the ErrorProvider icons its
// controls own, unless include_overlays leaves them out.
void subtree_captures_draw_owned_overlays() {
    const std::unique_ptr<OffscreenRaster> raster = made_raster();
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("form"));
    const std::shared_ptr<Panel> section = make_control<Panel>(StableId("form.section"));
    (*section).set_requested_bounds({0.0, 0.0, 320.0, 80.0});
    const std::shared_ptr<TextBox> port = make_control<TextBox>(StableId("form.section.port"), "99999");
    (*port).set_requested_bounds({20.0, 20.0, 200.0, 28.0});
    (*section).add_child(port);
    (*root).add_child(section);
    Window window(root, {320.0, 120.0});
    window.set_active(true);
    OffscreenAttachment attached(*raster, window);
    PresentationSettings still = window.presentation_settings();
    still.reduced_motion = true;
    window.set_presentation_settings(still);
    ErrorProvider errors(window);
    errors.set_error(port, "The port must be between 1 and 65535.");
    window.perform_layout();
    ControlCaptureOptions with{};
    with.include_backplane = false;
    ControlCaptureOptions without = with;
    without.include_overlays = false;
    const std::optional<WindowCapture> shown = window.capture_control(section, with);
    const std::optional<WindowCapture> bare = window.capture_control(section, without);
    require(shown.has_value() && bare.has_value() && (*shown).bgra != (*bare).bgra,
            "a subtree capture draws the error icon its text box owns (E3)");
    errors.set_error(port, "");
}

// Exhibit gap E4: the backplane's colour, public, is what a capture with
// the backplane draws where no control paints.
void backplane_colour_is_public() {
    const std::unique_ptr<OffscreenRaster> raster = made_raster();
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("plane"));
    const std::shared_ptr<Button> button = make_control<Button>(StableId("plane.button"), "Plane");
    (*button).set_requested_bounds({20.0, 20.0, 80.0, 28.0});
    (*root).add_child(button);
    Window window(root, {140.0, 70.0});
    window.set_active(true);
    OffscreenAttachment attached(*raster, window);
    window.perform_layout();
    const Color colour = window.backplane_colour();
    require(colour.alpha == 255U && !window.backplane_material().fills.empty(),
            "the default theme's backplane is opaque");
    ControlCaptureOptions options{};
    options.margin = 6.0;
    const std::optional<WindowCapture> capture = window.capture_control(button, options);
    require(capture.has_value(), "the button is captured with the backplane");
    if (!capture) return;
    const std::array<std::uint8_t, 4> expected{colour.blue, colour.green, colour.red, colour.alpha};
    require(near_pixel(captured_pixel(*capture, 1U, 1U), expected),
            "the margin shows the backplane colour the window reports");
}

// The pixels of `size` in `framebuffer` (scale 1), tightly packed.
std::vector<std::uint8_t> framebuffer_bytes(PaintFramebuffer& framebuffer, Size size) {
    const std::size_t width = static_cast<std::size_t>(size.width);
    const std::size_t height = static_cast<std::size_t>(size.height);
    const std::span<std::byte> bytes = gui_forms::unchecked_view(framebuffer.pixels());
    std::vector<std::uint8_t> packed;
    packed.reserve(width * height * 4U);
    for (std::size_t row = 0U; row < height; ++row) {
        const std::size_t start = row * framebuffer.row_bytes();
        require(start + width * 4U <= bytes.size(), "the row is inside the frame");
        for (std::size_t at = 0U; at < width * 4U; ++at) packed.push_back(static_cast<std::uint8_t>(bytes[start + at]));
    }
    return packed;
}

// One paint of `damage` into `framebuffer`, released as a host releases it.
void paint_into(Window& window, PaintFramebuffer& framebuffer, Rect damage) {
    require(framebuffer.begin(window.image_resources(), damage), "the framebuffer begins");
    const stxlib::Optional<PaintReceipt> receipt = window.paint(framebuffer.painter(), damage);
    framebuffer.end();
    const PaintReceipt* const painted = receipt.value();
    if (painted != nullptr) static_cast<void>(window.notify_presented(*painted));
}

// `row`'s specimen painted with automatic covers on or off: the whole window
// twice (the second frame replays current chunks, where covers are known),
// then the subject marked for repaint and its bounds painted (a cover taken
// from the subject's new recording, made before the frame decides covers). The framebuffer's bytes after the last frame.
std::vector<std::uint8_t> specimen_frames(OffscreenRaster& raster, const StockSpecimen& row, bool automatic) {
    const StockSpecimenInstance instance = make_stock_specimen(row, specimen_id(row.control_id));
    Window window(instance.root, row.size);
    detail::SurfaceTreeAccess::set_automatic_covers(window, automatic);
    window.set_active(true);
    OffscreenAttachment attached(raster, window);
    window.perform_layout();
    present_stock_specimen(row, instance, window);
    const std::unique_ptr<PaintFramebuffer> framebuffer = window.create_framebuffer(row.size, 1.0);
    require(framebuffer != nullptr, std::string(row.control_id) + ": the window makes a framebuffer");
    const Rect whole{0.0, 0.0, row.size.width, row.size.height};
    paint_into(window, *framebuffer, whole);
    paint_into(window, *framebuffer, whole);
    (*instance.subject).invalidate(invalidation::paint_only);
    const Rect subject = (*instance.subject).absolute_bounds();
    const Rect damage = Rect::intersection(subject.empty() ? whole : subject, whole);
    paint_into(window, *framebuffer, damage.empty() ? whole : damage);
    return framebuffer_bytes(*framebuffer, row.size);
}

// Automatic covers drop only what is hidden: every stock specimen's frames,
// whole and over its subject repainted, are the same bytes with them as
// without.
void automatic_covers_keep_every_specimen_pixel() {
    const std::unique_ptr<OffscreenRaster> raster = made_raster();
    std::string changed{};
    for (const StockSpecimen& row : stock_specimens()) {
        const std::vector<std::uint8_t> with = specimen_frames(*raster, row, true);
        const std::vector<std::uint8_t> without = specimen_frames(*raster, row, false);
        if (with != without) changed += " " + std::string(row.control_id);
    }
    require(changed.empty(), "specimens whose pixels automatic covers changed:" + changed);
}

bool origin_fits(Rect content, double text_width) noexcept { return text_width < content.width; }

// A selection across CJK, punctuation and an emoji (Windows field report
// D11: in "Graphemes: á · Ω · 日本語 · 🚀", End then Shift+Left three times
// selected " · 🚀"... but the band covered the rocket alone). The band runs
// between the glyphs' own positions: those of one shaping of the whole
// text, which the painted text uses, measured with the bundled faces.
void selection_band_follows_the_painted_glyphs() {
    const std::unique_ptr<OffscreenRaster> raster = made_raster();
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("graphemes"));
    const std::shared_ptr<TextBox> field = make_control<TextBox>(StableId("graphemes.field"));
    const std::string text = "Graphemes: \u00e1 \u00b7 \u03a9 \u00b7 \u65e5\u672c\u8a9e \u00b7 \U0001F680";
    (*field).text = text;
    (*field).set_requested_bounds({10.0, 10.0, 420.0, 28.0});
    (*root).add_child(field);
    const Size size{440.0, 48.0};
    Window window(root, size);
    OffscreenAttachment attached(*raster, window);
    window.perform_layout();
    require(window.request_focus(field), "the field takes the focus");
    static_cast<void>(window.dispatch_key({KeyAction::down, PhysicalKey::end}));
    for (int press = 0; press < 3; ++press) {
        KeyEvent left{KeyAction::down, PhysicalKey::left};
        left.modifiers = Modifier::shift;
        static_cast<void>(window.dispatch_key(left));
    }
    const TextSelection selection = (*field).selection();
    WindowCaptureOptions own{};
    own.scale = window.scale();
    require(window.capture_window(own).has_value(), "the field paints");

    TextMetricsProvider* const metrics = window.text_metrics_provider();
    require(metrics != nullptr, "the attachment measures with the raster");
    const FontSpec face = (*field).text_font((*field).font.read());
    std::vector<double> advances(text.size(), 0.0);
    require((*metrics).fill_cluster_advances_utf8(text, face, advances) != TextResolutionStatus::invalid_request,
            "the bundled engine shapes the text");
    double start = 0.0;
    double end = 0.0;
    for (std::size_t offset = 0U; offset < text.size(); ++offset) {
        if (offset < selection.start().value()) start += advances[offset];
        if (offset < selection.end().value()) end += advances[offset];
    }

    const ControlAnatomy& anatomy = (*field).anatomy();
    std::vector<PartGeometry> geometry(anatomy.parts.size());
    (*field).fill_part_geometry(geometry);
    const stxlib::Optional<PartIndex> content_part = find_part(anatomy, "content");
    const stxlib::Optional<PartIndex> selection_part = find_part(anatomy, "selection");
    require(content_part.present() && selection_part.present(), "a text box publishes its content and selection");
    const Rect content = geometry[(*content_part.value()).value].bounds;
    const Rect band = geometry[(*selection_part.value()).value].bounds;
    // The text is narrower than the field, so it starts at the content's
    // left edge, unscrolled.
    require(origin_fits(content, end), "the text fits the field unscrolled");
    const double origin = content.x;
    const std::string measured = "band " + std::to_string(band.x) + ".." + std::to_string(band.x + band.width) +
                                 ", glyphs " + std::to_string(origin + start) + ".." + std::to_string(origin + end);
    require(std::abs(band.x - (origin + start)) < 0.75 && std::abs(band.x + band.width - (origin + end)) < 0.75,
            "the selection band must cover the selected glyphs as painted: " + measured);
}

int main() {
    raster_refusals();
    attachment_and_control_capture();
    repeated_capture_keeps_the_kernel_route();
    specimen_states();
    stock_catalogue();
    atlas_deferred_fill_pixels();
    atlas_deferred_fill_capture();
    atlas_first_draw_after_deferred_fill();
    capture_settles_paint();
    ancestor_captures_draw_every_descendant();
    capture_records_at_its_scale();
    subtree_captures_draw_owned_overlays();
    backplane_colour_is_public();
    automatic_covers_keep_every_specimen_pixel();
    selection_band_follows_the_painted_glyphs();
    std::cout << "Offscreen capture: raster refusals, the attachment, control captures, specimen states, the "
                 "stock catalogue and atlas deferred-fill frames and captures passed\n";
    return EXIT_SUCCESS;
}
