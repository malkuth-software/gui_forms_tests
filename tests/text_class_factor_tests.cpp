// Text classes and size classes (gui-study item 29): each class has a user
// factor, 1 by default, that multiplies its scaled lengths and reaches
// layout as a text-scale change does. The class hunted is a factor that
// reaches the wrong controls: a change of one class re-measuring controls
// that read none of it, a control of the class left unmeasured, a class
// factor leaking into another class, and a text box that no longer holds
// its text once the scale and a factor together reach 200% and beyond.

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/control/product/resolved_product.hpp"
#include "gui_forms/controls/card.hpp"
#include "gui_forms/controls/card_values.hpp"
#include "gui_forms/window.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace gui_forms;

int failures = 0;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "gui_forms_text_class_factor_tests: " << message << '\n';
    ++failures;
}

bool near(double left, double right) {
    return std::fabs(left - right) <= 1e-6;
}

enum class ProbeFont : std::uint8_t { body, caption, title, monospace };

// A control whose size is its font's: it counts its measure callbacks and
// takes one font of the theme's typography.
class FontProbe final : public Control {
public:
    FontProbe(StableId id, ProbeFont font) : Control(std::move(id)), font_(font) {}

    std::uint64_t measures{};
    double measured_size{};

protected:
    Size measure_intrinsic(const LayoutConstraint& constraint) override {
        static_cast<void>(constraint);
        ++measures;
        const ThemeTypographyTokens& tokens = product::typography(*this);
        FontSpec own = tokens.control;
        switch (font_) {
        case ProbeFont::caption: own = tokens.caption; break;
        case ProbeFont::title: own = tokens.title; break;
        case ProbeFont::monospace: own = tokens.monospace; break;
        case ProbeFont::body:
        default: break;
        }
        const FontSpec font = text_font(own);
        measured_size = font.size;
        const Size size{font.size * 8.0, font.size * 1.5};
        return size;
    }

private:
    ProbeFont font_;
};

struct ProbeWindow final {
    std::shared_ptr<FlexPanel> root;
    std::vector<std::shared_ptr<FontProbe>> probes;
    std::unique_ptr<Window> window;
};

ProbeWindow probe_window() {
    ProbeWindow made;
    made.root = make_control<FlexPanel>(StableId("probes"));
    (*made.root).flex_direction = FlexDirection::column;
    const std::vector<ProbeFont> fonts{ProbeFont::body, ProbeFont::caption, ProbeFont::title, ProbeFont::monospace};
    std::size_t index = 0U;
    for (const ProbeFont font : fonts) {
        made.probes.push_back(make_control<FontProbe>(StableId("probes." + std::to_string(index)), font));
        (*made.root).add_child(made.probes.back());
        ++index;
    }
    made.window = std::make_unique<Window>(made.root, Size{600.0, 400.0});
    (*made.window).perform_layout();
    return made;
}

void set_factors(Window& window, double text_scale, TextClassFactors factors) {
    PresentationSettings settings = window.presentation_base();
    settings.text_scale = text_scale;
    settings.text_classes = factors;
    window.set_presentation_settings(settings);
}

// Enlarging one class re-measures its readers alone, and its font alone
// grows; every class in turn.
void test_one_class_reaches_its_readers_only() {
    for (std::size_t changed = 0U; changed < 4U; ++changed) {
        ProbeWindow made = probe_window();
        std::vector<std::uint64_t> before{};
        std::vector<double> sizes{};
        for (const std::shared_ptr<FontProbe>& probe : made.probes) {
            before.push_back((*probe).measures);
            sizes.push_back((*probe).measured_size);
        }
        TextClassFactors factors{};
        const TextClass text_class = static_cast<TextClass>(changed);
        switch (text_class) {
        case TextClass::body: factors.body = 2.0; break;
        case TextClass::caption: factors.caption = 2.0; break;
        case TextClass::title: factors.title = 2.0; break;
        case TextClass::monospace: factors.monospace = 2.0; break;
        case TextClass::minimum_size:
        case TextClass::count:
        default: break;
        }
        set_factors(*made.window, 1.0, factors);
        (*made.window).perform_layout();
        for (std::size_t index = 0U; index < made.probes.size(); ++index) {
            const FontProbe& probe = *made.probes[index];
            const std::string label = "class " + std::to_string(changed) + ", probe " + std::to_string(index);
            if (index == changed) {
                require(probe.measures > before[index], label + ": the class's reader is measured again");
                require(near(probe.measured_size, sizes[index] * 2.0), label + ": its font doubles");
                continue;
            }
            require(probe.measures == before[index], label + ": a control reading another class keeps its measure");
        }
    }
}

// The text scale and a factor multiply; at 200% and beyond every probe's
// box still holds its font's extent (no visible-area overflow).
void test_factors_hold_at_two_hundred_percent() {
    ProbeWindow made = probe_window();
    const FontProbe& caption = *made.probes[1];
    const FontProbe& body = *made.probes[0];
    // At scale 1 each probe reads its class's font as the theme resolves it
    // (GUI.Theme states one size for every control's text).
    const double caption_size = caption.measured_size;
    const double body_size = body.measured_size;
    TextClassFactors factors{};
    factors.caption = 1.5;
    set_factors(*made.window, 2.0, factors);
    (*made.window).perform_layout();
    require(near(caption.measured_size, caption_size * 3.0), "a caption takes the text scale times its factor");
    require(near(body.measured_size, body_size * 2.0), "the body takes the text scale alone");
    for (const std::shared_ptr<FontProbe>& probe : made.probes) {
        const Rect bounds = (*probe).arranged_bounds();
        require(bounds.width + 1e-6 >= (*probe).measured_size * 8.0 &&
                    bounds.height + 1e-6 >= (*probe).measured_size * 1.5,
                "at 200% each probe's box holds its text");
    }
    PresentationSettings refused = (*made.window).presentation_base();
    refused.text_classes.title = 5.0;
    bool threw = false;
    try {
        validate_presentation_settings(refused);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw, "a factor above 4 is refused");
}

// The minimum-size class: a card's header follows its factor alone.
void test_minimum_size_class() {
    const std::shared_ptr<Card> card = make_control<Card>(StableId("card"));
    const std::unique_ptr<Window> window = std::make_unique<Window>(card, Size{300.0, 200.0});
    (*window).perform_layout();
    const CardLayout before = (*card).effective_card_layout();
    TextClassFactors factors{};
    factors.minimum_size = 1.5;
    set_factors(*window, 1.0, factors);
    (*window).perform_layout();
    const CardLayout after = (*card).effective_card_layout();
    require(near(after.header_extent, before.header_extent * 1.5), "a card's header follows the minimum-size factor");
    require(near(after.section_gap, before.section_gap), "the factor leaves spacing alone");
}

} // namespace

int main() {
    test_one_class_reaches_its_readers_only();
    test_factors_hold_at_two_hundred_percent();
    test_minimum_size_class();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "text class factor tests passed\n";
    return 0;
}
