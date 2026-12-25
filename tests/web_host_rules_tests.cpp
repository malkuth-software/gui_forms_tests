// The browser host's plain rules: the DOM values it turns into the window
// manager's records (src/host/web/input/web_input_rules.hpp), the present
// record (src/host/web/page/web_present.hpp) and the dialogs' accept lists
// and save names (src/host/web/application/web_dialog_rules.cpp). No
// Emscripten, so tested on every platform. The page half
// (src/surface/web/page/web_host.js) is read as text: it posts the
// starting visibility first at attach, and every export it calls is
// called with the arity web_page_exports.cpp declares.

#include "src/host/web/application/web_surface_host.hpp"
#include "src/host/web/input/web_input_rules.hpp"
#include "src/host/web/page/web_present.hpp"
#include "support/test_paths.hpp"

#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace gui_forms;
using namespace gui_forms::host;
using namespace gui_forms::host::web_detail;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void test_key_codes_and_modifiers() {
    require(web_physical_key("KeyA") == PhysicalKey::a, "KeyA");
    require(web_physical_key("Enter") == PhysicalKey::enter, "Enter");
    require(web_physical_key("ArrowLeft") == PhysicalKey::left, "ArrowLeft");
    require(web_physical_key("ContextMenu") == PhysicalKey::context_menu, "ContextMenu");
    require(web_physical_key("MetaLeft") == PhysicalKey::left_meta && web_physical_key("OSLeft") == PhysicalKey::left_meta,
            "both names of the left meta key");
    require(web_physical_key("Unidentified") == 0U, "an unknown code maps to nothing");
    require(web_modifiers(1U | 2U) == (Modifier::shift | Modifier::control), "shift and control");
    require(web_modifiers(0xF0U) == Modifier::none, "unknown bits are dropped");
    require(web_pointer_button(2) == PointerButton::secondary && web_pointer_button(3) == PointerButton::none,
            "DOM buttons");
}

void test_actions_wheels_and_outcomes() {
    require(web_pointer_action(1) == std::optional<surface_detail::SurfacePointerAction>(
                                         surface_detail::SurfacePointerAction::down),
            "1 is a press");
    require(!web_pointer_action(6).has_value() && !web_pointer_action(-1).has_value(), "unknown actions drop out");
    const Point delta = web_wheel_delta(-1.0, 120.0);
    require(delta.x == 1.0 && delta.y == -120.0, "the DOM's wheel deltas are negated");
    require(web_wheel_delta(std::numeric_limits<double>::infinity(), 1.0).x == 0.0, "a non-finite delta is 0");
    require(web_wheel_unit(1) == surface_detail::SurfaceWheelUnit::lines &&
                web_wheel_unit(2) == surface_detail::SurfaceWheelUnit::pages &&
                web_wheel_unit(9) == surface_detail::SurfaceWheelUnit::pixels,
            "deltaMode");
    require(web_dialog_outcome(1) == surface_detail::SurfaceDialogOutcome::accepted &&
                web_dialog_outcome(0) == surface_detail::SurfaceDialogOutcome::cancelled &&
                web_dialog_outcome(7) == surface_detail::SurfaceDialogOutcome::failed,
            "dialog outcomes");
}

void test_present_rects() {
    WebPresentFrame frame{};
    std::vector<surface_detail::SurfaceDeviceRect> damage(WebPresentFrame::maximum_rects + 3U);
    damage[0] = surface_detail::SurfaceDeviceRect{1, 2, 3, 4};
    require(fill_web_present_rects(frame, damage) == WebPresentFrame::maximum_rects, "at most the record's room");
    require(frame.rect_count == WebPresentFrame::maximum_rects, "the count is written");
    require(frame.rects[0] == 1 && frame.rects[1] == 2 && frame.rects[2] == 3 && frame.rects[3] == 4,
            "left, top, right, bottom");
    // The class: no damaged rectangle is left out of a present, however many
    // there are. Every one lies inside some rectangle the record holds.
    for (std::size_t index = 0U; index < damage.size(); ++index) {
        const std::int32_t at = static_cast<std::int32_t>(index) * 10;
        damage[index] = surface_detail::SurfaceDeviceRect{at, at, at + 5, at + 7};
    }
    WebPresentFrame many{};
    const std::size_t written = fill_web_present_rects(many, damage);
    for (const surface_detail::SurfaceDeviceRect& rect : damage) {
        bool covered = false;
        for (std::size_t slot = 0U; slot < written && !covered; ++slot) {
            covered = many.rects[slot * 4U] <= rect.left && many.rects[slot * 4U + 1U] <= rect.top &&
                      many.rects[slot * 4U + 2U] >= rect.right && many.rects[slot * 4U + 3U] >= rect.bottom;
        }
        require(covered, "every damaged rectangle is inside one the page uploads");
    }
}

// The class: a move or a rectangle the page never sees. Kept moves are
// written in order; every move past the record's room has its destination
// inside a rectangle the page uploads.
void test_present_moves() {
    std::vector<surface_detail::SurfaceDeviceRect> damage{surface_detail::SurfaceDeviceRect{0, 0, 4, 4}};
    std::vector<surface_detail::SurfaceMove> moves;
    for (std::size_t index = 0U; index < WebPresentFrame::maximum_moves + 3U; ++index) {
        const std::int32_t at = static_cast<std::int32_t>(index) * 20;
        moves.push_back(surface_detail::SurfaceMove{surface_detail::SurfaceDeviceRect{at, 100, at + 10, 140}, 0, -5});
    }
    std::vector<surface_detail::SurfaceDeviceRect> scratch;
    WebPresentFrame frame{};
    const std::size_t written = fill_web_present(frame, damage, moves, scratch);
    require(frame.move_count == WebPresentFrame::maximum_moves, "the record keeps its room of moves");
    for (std::size_t index = 0U; index < WebPresentFrame::maximum_moves; ++index) {
        const surface_detail::SurfaceMove& move = moves[index];
        require(frame.moves[index * 6U] == move.source.left && frame.moves[index * 6U + 3U] == move.source.bottom &&
                    frame.moves[index * 6U + 5U] == move.dy,
                "the kept moves in order");
    }
    for (std::size_t index = WebPresentFrame::maximum_moves; index < moves.size(); ++index) {
        const surface_detail::SurfaceMove& move = moves[index];
        bool covered = false;
        for (std::size_t slot = 0U; slot < written && !covered; ++slot) {
            covered = frame.rects[slot * 4U] <= move.source.left + move.dx &&
                      frame.rects[slot * 4U + 1U] <= move.source.top + move.dy &&
                      frame.rects[slot * 4U + 2U] >= move.source.right + move.dx &&
                      frame.rects[slot * 4U + 3U] >= move.source.bottom + move.dy;
        }
        require(covered, "a move past the record's room is uploaded as its destination");
    }
    WebPresentFrame plain{};
    static_cast<void>(fill_web_present(plain, damage, std::span<const surface_detail::SurfaceMove>{}, scratch));
    require(plain.move_count == 0U && plain.rect_count == 1U, "no moves, the rectangles alone");
}

std::string read_text(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    require(static_cast<bool>(in), "reads " + path.string());
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// The number of top-level arguments of the call whose '(' is at `open`.
std::size_t call_arity(const std::string& text, std::size_t open) {
    int depth = 0;
    std::size_t commas = 0U;
    bool any = false;
    for (std::size_t at = open; at < text.size(); ++at) {
        const char c = text[at];
        if (c == '(' || c == '[' || c == '{') {
            ++depth;
            continue;
        }
        if (c == ')' || c == ']' || c == '}') {
            --depth;
            if (depth == 0) break;
            continue;
        }
        if (depth == 1 && c == ',') ++commas;
        if (depth == 1 && c != ' ' && c != '\n') any = true;
    }
    return any ? commas + 1U : 0U;
}

// The page half: the starting visibility is the first record attach
// posts, and every export it calls gets the arguments the export takes.
void test_page_half() {
    const std::string page = read_text(std::filesystem::path(GUI_FORMS_WEB_HOST_JS));
    const std::string exports = read_text(std::filesystem::path(GUI_FORMS_WEB_PAGE_EXPORTS));
    const std::size_t attach = page.find("gf_web_js_attach: (");
    require(attach != std::string::npos, "the page has its attach");
    const std::size_t attach_end = page.find("\n  },", attach);
    const std::string body = page.substr(attach, attach_end - attach);
    const std::size_t first_post = body.find("_gf_web_post_");
    require(first_post != std::string::npos && body.compare(first_post, 24, "_gf_web_post_visibility(") == 0,
            "the starting visibility is the first record after attach");
    std::map<std::string, std::size_t> declared;
    const std::string marker = "GF_WEB_EXPORT ";
    for (std::size_t at = exports.find(marker); at != std::string::npos; at = exports.find(marker, at + 1U)) {
        const std::size_t name = exports.find("gf_web_", at);
        const std::size_t open = exports.find('(', name);
        if (name == std::string::npos || open == std::string::npos) break;
        const std::size_t arity = exports.compare(open, 6, "(void)") == 0 ? 0U : call_arity(exports, open);
        declared[exports.substr(name, open - name)] = arity;
    }
    require(declared.count("gf_web_post_presented") == 1U, "the exports are read");
    std::size_t calls = 0U;
    for (std::size_t at = page.find("_gf_web_"); at != std::string::npos; at = page.find("_gf_web_", at + 1U)) {
        std::size_t end = at + 1U;
        while (end < page.size() && (std::isalnum(static_cast<unsigned char>(page[end])) != 0 || page[end] == '_'))
            ++end;
        if (end >= page.size() || page[end] != '(') continue;
        const std::string name = page.substr(at + 1U, end - at - 1U);
        const std::map<std::string, std::size_t>::const_iterator found = declared.find(name);
        if (found == declared.end()) continue;
        ++calls;
        require(call_arity(page, end) == (*found).second, "the page calls " + name + " with its export's arguments");
    }
    require(calls > 0U, "the page's calls are read");
}

void test_dialog_rules() {
    std::vector<HostFileDialogFilter> filters(1U);
    filters[0].extensions = {"*.png", ".jpg", "gif"};
    require(web_accept_list(filters) == ".png,.jpg,.gif", "an accept list");
    filters[0].extensions.push_back("*.*");
    require(web_accept_list(filters).empty(), "every file");
    HostSaveFileDialogRequest save{};
    save.suggested_name = "../notes/plan";
    save.default_extension = "txt";
    require(web_save_name(save) == "plan.txt", "the base name with the default extension");
    save.suggested_name = "";
    require(web_save_name(save) == "untitled.txt", "untitled when empty");
}

} // namespace

int main() {
    try {
        test_key_codes_and_modifiers();
        test_actions_wheels_and_outcomes();
        test_present_rects();
        test_present_moves();
        test_page_half();
        test_dialog_rules();
    } catch (const std::exception& error) {
        std::cerr << "web host rules tests failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "web host rules tests passed\n";
    return EXIT_SUCCESS;
}
