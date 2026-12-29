// The touch sources every host feeds the shared touch rules from
// (touch_contact_rules.hpp), held against one another. The Linux hosts are
// handed contacts by the platform (XI2 touch ids, wl_touch ids, each
// contact its own begin, update and end); the macOS host reads HID touch
// screens and pens itself: their reports by the layout each device's own
// descriptor declares (touch_hid_descriptor.hpp, touch_digitizer.hpp),
// placed on the desktop by what the system's own pointer shows for the
// primary contact (touch_glass_mapping.hpp), and routed to the view each
// contact landed on (touch_surface_routes.hpp). No platform header and no
// device: the devices here are synthetic descriptors and their reports,
// so tested on every platform; a real panel is a hand check.
//
// Classes hunted:
//   - one sequence, every device form: every multi-contact sequence (taps,
//     double taps at the loosened touch measures, drags, holds, a hold
//     moved off, two-finger pans, spreads, turns, a second finger during a
//     drag, a third finger), under every settle and with and without
//     gestures, gives the same events through the macOS path as through
//     the contact path, compared event by event, for a hybrid-mode device
//     (one finger a report), a parallel-mode one (five slots a report,
//     padding in the unused slots) and a packed one with unusual logical
//     ranges (signed, offset, fields across byte boundaries, no report
//     IDs, two slots a report); pen sequences (hover, tip, barrel, hold)
//     likewise;
//   - descriptors: the layouts read from them are the declared ones, and a
//     malformed descriptor, or one with no touch screen or pen, is refused;
//   - identities: a contact's identity is never reused, whatever the
//     device reuses, stays the contact's to its lift, and two devices
//     never share one;
//   - scans: a contact a scan leaves out ends as lost, a device that sets
//     the contact count in every report loses nothing, a parallel report's
//     padding is never a contact, and a palm (confidence cleared) is no
//     touch;
//   - capture: a contact stays with the surface it landed on wherever it
//     moves, one that landed on none is refused to its lift, two fingers
//     on two surfaces are two single contacts, a surface that goes away
//     refuses its contacts' later reports, and a pen's hover goes where it
//     is;
//   - one source, many windows: the process's one source feeds every
//     window; each window's rules see only the contacts that landed on it;
//   - the glass on the desktop: learned from the system's pointer press
//     for the primary contact, on one display and across two, mirrored or
//     covering part of a display; a display rearranged mid-session is
//     followed at the next touch; the first contact waits for its echo,
//     within the bound, and by the last transform after it; and a panel
//     rotated 90 or 180 degrees, or mirrored, fitted whole from
//     three pairs not on a line;
//   - order of arrival: a press before its report waits the same bound and
//     places the contact as the report-first order does; with no report it
//     is the mouse's; only a press a device could have made waits (on its
//     mapped glass, or while it is active before it has a mapping), never
//     one on another display or with the devices idle;
//   - echoes: a pointer event is a touch's echo while the primary waits or
//     touches, near where it lifted just after, and where a hovering pen
//     is, never otherwise.

#include "src/host/touch/touch_contact_rules.hpp"
#include "src/host/touch/touch_digitizer.hpp"
#include "src/host/touch/touch_glass_mapping.hpp"
#include "src/host/touch/touch_hid_descriptor.hpp"
#include "src/host/touch/touch_surface_routes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;
using namespace gui_forms::host::touch_detail;

constexpr std::uint64_t millisecond = 1'000'000U;
// The surface the sequences run on: the whole display the glass covers
// (1280 x 800 desktop points, the display at the desktop's origin).
constexpr TouchSurfaceToken panel_surface = 7U;
constexpr double panel_width = 1280.0;
constexpr double panel_height = 800.0;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

bool close_to(double value, double expected) {
    return std::fabs(value - expected) < 0.001;
}

bool point_near(Point point, double x, double y) {
    return close_to(point.x, x) && close_to(point.y, y);
}

// A report descriptor written item by item (HID 1.11, 6.2.2): each short
// item sized to hold its value as a signed number.
class DescriptorWriter final {
public:
    void item(std::uint8_t type, std::uint8_t tag, std::int64_t value) {
        std::size_t size = 4U;
        std::uint8_t code = 3U;
        if (value >= -128 && value <= 127) {
            size = 1U;
            code = 1U;
        } else if (value >= -32768 && value <= 32767) {
            size = 2U;
            code = 2U;
        }
        bytes.push_back(static_cast<std::uint8_t>((tag << 4U) | (type << 2U) | code));
        const std::uint64_t raw = static_cast<std::uint64_t>(value);
        for (std::size_t index = 0U; index < size; ++index) {
            bytes.push_back(static_cast<std::uint8_t>((raw >> (8U * index)) & 0xFFU));
        }
    }

    void page(std::int64_t usage_page) { item(1U, 0x0U, usage_page); }
    void usage(std::int64_t usage) { item(2U, 0x0U, usage); }
    void usage_range(std::int64_t first, std::int64_t last) {
        item(2U, 0x1U, first);
        item(2U, 0x2U, last);
    }
    void collection(std::int64_t kind) { item(0U, 0xAU, kind); }
    void end_collection() { bytes.push_back(0xC0U); }
    void logical(std::int64_t minimum, std::int64_t maximum) {
        item(1U, 0x1U, minimum);
        item(1U, 0x2U, maximum);
    }
    void fields(std::int64_t size, std::int64_t count) {
        item(1U, 0x7U, size);
        item(1U, 0x9U, count);
    }
    void report_id(std::int64_t id) { item(1U, 0x8U, id); }
    // 0x02: data, variable, absolute; 0x03: constant (padding); 0x06:
    // relative.
    void input(std::int64_t flags) { item(0U, 0x8U, flags); }
    void feature(std::int64_t flags) { item(0U, 0xBU, flags); }

    std::vector<std::uint8_t> bytes;
};

// The device forms the sequences run through.
//   hybrid: report 1, one finger a report: Tip Switch and Confidence (bits
//     0, 1), Contact Identifier (8 to 15), X 0 to 12800 (16 to 31), Y 0 to
//     8000 (32 to 47), Contact Count (48 to 55). Its pen: report 2, Tip,
//     Barrel, Invert, Eraser (bits 0 to 3), In Range (5), X 0 to 32000
//     (8 to 23), Y 0 to 20000 (24 to 39).
//   parallel: report 3, five finger slots of 48 bits (Tip, padding,
//     Contact Identifier, X 0 to 25600, Y 0 to 16000), Scan Time (240 to
//     255), Contact Count (256 to 263); and a mouse (report 4), not read.
//   packed: no report IDs, two finger slots of 35 bits (Tip, a 5-bit
//     Contact Identifier, X -6400 to 6400 in 15 signed bits, Y 1000 to
//     9000 in 14 bits), Contact Count in 4 bits (70 to 73), padding.
enum class PanelForm : std::uint8_t { hybrid, parallel, packed };

constexpr std::array<PanelForm, 3> panel_forms{PanelForm::hybrid, PanelForm::parallel, PanelForm::packed};

std::string form_name(PanelForm form) {
    switch (form) {
    case PanelForm::hybrid:
        return "hybrid";
    case PanelForm::parallel:
        return "parallel";
    case PanelForm::packed:
        return "packed";
    default:
        break;
    }
    return "unknown form";
}

constexpr std::int64_t digitizers = 0x0D;
constexpr std::int64_t generic_desktop = 0x01;

void hybrid_descriptor(DescriptorWriter& writer) {
    writer.page(digitizers);
    writer.usage(0x04);
    writer.collection(1);
    writer.report_id(1);
    writer.usage(0x22);
    writer.collection(2);
    writer.usage(0x42);
    writer.usage(0x47);
    writer.logical(0, 1);
    writer.fields(1, 2);
    writer.input(0x02);
    writer.fields(1, 6);
    writer.input(0x03);
    writer.usage(0x51);
    writer.logical(0, 63);
    writer.fields(8, 1);
    writer.input(0x02);
    writer.page(generic_desktop);
    writer.usage(0x30);
    writer.logical(0, 12800);
    writer.fields(16, 1);
    writer.input(0x02);
    writer.usage(0x31);
    writer.logical(0, 8000);
    writer.input(0x02);
    writer.end_collection();
    writer.page(digitizers);
    writer.usage(0x54);
    writer.logical(0, 10);
    writer.fields(8, 1);
    writer.input(0x02);
    // Contact Count Maximum, a feature: no input bits.
    writer.usage(0x55);
    writer.feature(0x02);
    writer.end_collection();
    // The pen.
    writer.page(digitizers);
    writer.usage(0x02);
    writer.collection(1);
    writer.report_id(2);
    writer.usage(0x20);
    writer.collection(0);
    writer.usage(0x42);
    writer.usage(0x44);
    writer.usage(0x3C);
    writer.usage(0x45);
    writer.logical(0, 1);
    writer.fields(1, 4);
    writer.input(0x02);
    writer.fields(1, 1);
    writer.input(0x03);
    writer.usage(0x32);
    writer.fields(1, 1);
    writer.input(0x02);
    writer.fields(1, 2);
    writer.input(0x03);
    writer.page(generic_desktop);
    writer.usage(0x30);
    writer.logical(0, 32000);
    writer.fields(16, 1);
    writer.input(0x02);
    writer.usage(0x31);
    writer.logical(0, 20000);
    writer.input(0x02);
    writer.end_collection();
    writer.end_collection();
}

void parallel_descriptor(DescriptorWriter& writer) {
    writer.page(digitizers);
    writer.usage(0x04);
    writer.collection(1);
    writer.report_id(3);
    for (int slot = 0; slot < 5; ++slot) {
        writer.page(digitizers);
        writer.usage(0x22);
        writer.collection(2);
        writer.usage(0x42);
        writer.logical(0, 1);
        writer.fields(1, 1);
        writer.input(0x02);
        writer.fields(1, 7);
        writer.input(0x03);
        writer.usage(0x51);
        writer.logical(0, 255);
        writer.fields(8, 1);
        writer.input(0x02);
        writer.page(generic_desktop);
        writer.usage(0x30);
        writer.logical(0, 25600);
        writer.fields(16, 1);
        writer.input(0x02);
        writer.usage(0x31);
        writer.logical(0, 16000);
        writer.input(0x02);
        writer.end_collection();
    }
    writer.page(digitizers);
    writer.usage(0x56);
    writer.logical(0, 65535);
    writer.fields(16, 1);
    writer.input(0x02);
    writer.usage(0x54);
    writer.logical(0, 127);
    writer.fields(8, 1);
    writer.input(0x02);
    writer.end_collection();
    // A mouse beside it: three buttons (a usage range) and relative X, Y.
    writer.page(generic_desktop);
    writer.usage(0x02);
    writer.collection(1);
    writer.report_id(4);
    writer.usage(0x01);
    writer.collection(0);
    writer.page(0x09);
    writer.usage_range(1, 3);
    writer.logical(0, 1);
    writer.fields(1, 3);
    writer.input(0x02);
    writer.fields(5, 1);
    writer.input(0x03);
    writer.page(generic_desktop);
    writer.usage(0x30);
    writer.usage(0x31);
    writer.logical(-127, 127);
    writer.fields(8, 2);
    writer.input(0x06);
    writer.end_collection();
    writer.end_collection();
}

void packed_descriptor(DescriptorWriter& writer) {
    writer.page(digitizers);
    writer.usage(0x04);
    writer.collection(1);
    for (int slot = 0; slot < 2; ++slot) {
        writer.page(digitizers);
        writer.usage(0x22);
        writer.collection(2);
        writer.usage(0x42);
        writer.logical(0, 1);
        writer.fields(1, 1);
        writer.input(0x02);
        writer.usage(0x51);
        writer.logical(0, 31);
        writer.fields(5, 1);
        writer.input(0x02);
        writer.page(generic_desktop);
        writer.usage(0x30);
        writer.logical(-6400, 6400);
        writer.fields(15, 1);
        writer.input(0x02);
        writer.usage(0x31);
        writer.logical(1000, 9000);
        writer.fields(14, 1);
        writer.input(0x02);
        writer.end_collection();
    }
    writer.page(digitizers);
    writer.usage(0x54);
    writer.logical(0, 15);
    writer.fields(4, 1);
    writer.input(0x02);
    writer.fields(6, 1);
    writer.input(0x03);
    writer.end_collection();
}

std::vector<std::uint8_t> descriptor_for(PanelForm form) {
    DescriptorWriter writer;
    switch (form) {
    case PanelForm::hybrid:
        hybrid_descriptor(writer);
        break;
    case PanelForm::parallel:
        parallel_descriptor(writer);
        break;
    case PanelForm::packed:
        packed_descriptor(writer);
        break;
    default:
        break;
    }
    return writer.bytes;
}

std::size_t slots_per_report(PanelForm form) {
    switch (form) {
    case PanelForm::parallel:
        return 5U;
    case PanelForm::packed:
        return 2U;
    case PanelForm::hybrid:
    default:
        break;
    }
    return 1U;
}

std::uint32_t touch_report_of(PanelForm form) {
    switch (form) {
    case PanelForm::hybrid:
        return 1U;
    case PanelForm::parallel:
        return 3U;
    case PanelForm::packed:
    default:
        break;
    }
    return 0U;
}

// Writes the low `size` bits of `value` (two's complement) at `offset`.
void put_bits(std::vector<std::uint8_t>& bytes, std::uint32_t offset, std::uint32_t size, std::int64_t value) {
    const std::uint64_t raw = static_cast<std::uint64_t>(value);
    for (std::uint32_t bit = 0U; bit < size; ++bit) {
        const std::uint32_t at = offset + bit;
        const std::uint8_t mask = static_cast<std::uint8_t>(1U << (at % 8U));
        if (((raw >> bit) & 1U) != 0U) {
            bytes[at / 8U] = static_cast<std::uint8_t>(bytes[at / 8U] | mask);
        } else {
            bytes[at / 8U] = static_cast<std::uint8_t>(bytes[at / 8U] & ~mask);
        }
    }
}

// One finger slot of a report, in panel units (1280 x 800).
struct SlotValue final {
    bool tip{};
    bool confident{true};
    std::uint32_t contact{};
    double x{};
    double y{};
};

std::int64_t scaled(double value, double factor, std::int64_t offset) {
    return static_cast<std::int64_t>(std::llround(value * factor)) + offset;
}

// The report a form makes of `slots` (at most its slots a report; the rest
// padding, deliberately not empty) with Contact Count `count`, its report
// ID byte first where the form uses IDs.
std::vector<std::uint8_t> touch_report(PanelForm form, const std::vector<SlotValue>& slots, std::uint32_t count) {
    std::vector<std::uint8_t> data;
    switch (form) {
    case PanelForm::hybrid: {
        data.assign(7U, 0U);
        const SlotValue& slot = slots.at(0U);
        put_bits(data, 0U, 1U, slot.tip ? 1 : 0);
        put_bits(data, 1U, 1U, slot.confident ? 1 : 0);
        put_bits(data, 8U, 8U, slot.contact);
        put_bits(data, 16U, 16U, scaled(slot.x, 10.0, 0));
        put_bits(data, 32U, 16U, scaled(slot.y, 10.0, 0));
        put_bits(data, 48U, 8U, count);
        break;
    }
    case PanelForm::parallel: {
        data.assign(33U, 0U);
        for (std::uint32_t index = 0U; index < 5U; ++index) {
            const std::uint32_t base = index * 48U;
            const bool real = index < slots.size();
            // Padding past the scan: a stale finger left in the buffer.
            const SlotValue padding{true, true, 7U, 900.0, 700.0};
            const SlotValue& slot = real ? slots[index] : padding;
            put_bits(data, base, 1U, slot.tip ? 1 : 0);
            put_bits(data, base + 8U, 8U, slot.contact);
            put_bits(data, base + 16U, 16U, scaled(slot.x, 20.0, 0));
            put_bits(data, base + 32U, 16U, scaled(slot.y, 20.0, 0));
        }
        put_bits(data, 240U, 16U, 0x1234);
        put_bits(data, 256U, 8U, count);
        break;
    }
    case PanelForm::packed: {
        data.assign(10U, 0U);
        for (std::uint32_t index = 0U; index < 2U; ++index) {
            const std::uint32_t base = index * 35U;
            const bool real = index < slots.size();
            const SlotValue padding{true, true, 30U, 1000.0, 50.0};
            const SlotValue& slot = real ? slots[index] : padding;
            put_bits(data, base, 1U, slot.tip ? 1 : 0);
            put_bits(data, base + 1U, 5U, slot.contact);
            put_bits(data, base + 6U, 15U, scaled(slot.x, 10.0, -6400));
            put_bits(data, base + 21U, 14U, scaled(slot.y, 10.0, 1000));
        }
        put_bits(data, 70U, 4U, count);
        break;
    }
    default:
        break;
    }
    const std::uint32_t id = touch_report_of(form);
    if (id != 0U) {
        data.insert(data.begin(), static_cast<std::uint8_t>(id));
    }
    return data;
}

// The hybrid device's pen report, in panel units.
std::vector<std::uint8_t> pen_report(bool in_range, bool tip, bool barrel, double x, double y) {
    std::vector<std::uint8_t> data(5U, 0U);
    put_bits(data, 0U, 1U, tip ? 1 : 0);
    put_bits(data, 1U, 1U, barrel ? 1 : 0);
    put_bits(data, 5U, 1U, in_range ? 1 : 0);
    put_bits(data, 8U, 16U, scaled(x, 25.0, 0));
    put_bits(data, 24U, 16U, scaled(y, 25.0, 0));
    data.insert(data.begin(), 2U);
    return data;
}

TouchDigitizerDescriptor read_form(PanelForm form) {
    const std::vector<std::uint8_t> bytes = descriptor_for(form);
    std::optional<TouchDigitizerDescriptor> read = read_touch_hid_descriptor(bytes);
    require(read.has_value(), "the " + form_name(form) + " descriptor reads");
    return std::move(*read);
}

TouchDigitizerReading read_report(const TouchDigitizerDescriptor& descriptor, std::uint32_t report_id,
                                  const std::vector<std::uint8_t>& bytes) {
    const std::optional<TouchDigitizerReading> reading = read_touch_report(descriptor, report_id, bytes);
    require(reading.has_value(), "the report reads");
    return *reading;
}

// One finger as one scan names it: a scenario's finger number (each touch
// its own), touching or lifted, where.
struct FingerReport final {
    std::uint32_t finger{};
    bool tip{};
    double x{};
    double y{};
};

// One scan of the panel at a time, or (wake) the hold wake at that time.
struct Scan final {
    std::uint64_t milliseconds{};
    bool wake{};
    std::vector<FingerReport> fingers;
};

struct Scenario final {
    std::string name;
    std::vector<Scan> scans;
};

Scan scan(std::uint64_t milliseconds, std::vector<FingerReport> fingers) {
    Scan made{};
    made.milliseconds = milliseconds;
    made.fingers = std::move(fingers);
    return made;
}

Scan wake(std::uint64_t milliseconds) {
    Scan made{};
    made.milliseconds = milliseconds;
    made.wake = true;
    return made;
}

FingerReport at(std::uint32_t finger, double x, double y) {
    return FingerReport{finger, true, x, y};
}

FingerReport lift(std::uint32_t finger, double x, double y) {
    return FingerReport{finger, false, x, y};
}

std::vector<Scenario> scenarios() {
    std::vector<Scenario> all;
    all.push_back({"tap", {scan(0U, {at(1U, 400.0, 300.0)}), scan(40U, {at(1U, 402.0, 301.0)}),
                           scan(90U, {lift(1U, 402.0, 301.0)})}});
    // 30 units apart and 400 ms later: a double tap at the touch measures
    // (48 units, 500 ms), not at a mouse's.
    all.push_back({"double tap", {scan(0U, {at(1U, 400.0, 300.0)}), scan(60U, {lift(1U, 400.0, 300.0)}),
                                  scan(400U, {at(2U, 430.0, 330.0)}), scan(450U, {lift(2U, 430.0, 330.0)})}});
    all.push_back({"drag", {scan(0U, {at(1U, 400.0, 300.0)}), scan(50U, {at(1U, 431.0, 303.0)}),
                            scan(80U, {at(1U, 461.0, 305.0)}), scan(120U, {lift(1U, 461.0, 305.0)})}});
    all.push_back({"vertical drag", {scan(0U, {at(1U, 400.0, 300.0)}), scan(50U, {at(1U, 403.0, 331.0)}),
                                     scan(80U, {at(1U, 405.0, 371.0)}), scan(120U, {lift(1U, 405.0, 371.0)})}});
    all.push_back({"hold", {scan(0U, {at(1U, 400.0, 300.0)}), scan(300U, {at(1U, 404.0, 302.0)}), wake(800U),
                            scan(1000U, {lift(1U, 404.0, 302.0)})}});
    all.push_back({"early wake", {scan(0U, {at(1U, 400.0, 300.0)}), wake(500U), wake(800U),
                                  scan(900U, {lift(1U, 400.0, 300.0)})}});
    all.push_back({"hold moved off", {scan(0U, {at(1U, 400.0, 300.0)}), wake(800U),
                                      scan(900U, {at(1U, 441.0, 300.0)}), scan(1000U, {lift(1U, 441.0, 300.0)})}});
    all.push_back({"two-finger pan",
                   {scan(0U, {at(1U, 400.0, 300.0)}), scan(20U, {at(1U, 400.0, 300.0), at(2U, 500.0, 300.0)}),
                    scan(60U, {at(1U, 401.0, 341.0), at(2U, 501.0, 341.0)}),
                    scan(100U, {at(1U, 402.0, 381.0), at(2U, 502.0, 381.0)}),
                    scan(140U, {lift(1U, 402.0, 381.0), lift(2U, 502.0, 381.0)})}});
    all.push_back({"spread",
                   {scan(0U, {at(1U, 400.0, 300.0)}), scan(20U, {at(1U, 400.0, 300.0), at(2U, 500.0, 300.0)}),
                    scan(60U, {at(1U, 350.0, 300.0), at(2U, 550.0, 300.0)}),
                    scan(100U, {at(1U, 300.0, 300.0), at(2U, 600.0, 300.0)}),
                    scan(140U, {lift(1U, 300.0, 300.0), lift(2U, 600.0, 300.0)})}});
    all.push_back({"turn",
                   {scan(0U, {at(1U, 400.0, 300.0)}), scan(20U, {at(1U, 400.0, 300.0), at(2U, 500.0, 300.0)}),
                    scan(60U, {at(1U, 400.0, 300.0), at(2U, 497.0, 326.0)}),
                    scan(100U, {at(1U, 400.0, 300.0), at(2U, 487.0, 350.0)}),
                    scan(140U, {lift(1U, 400.0, 300.0), lift(2U, 487.0, 350.0)})}});
    // The first finger lifts while the second stays, then the second lifts.
    all.push_back({"one finger leaves",
                   {scan(0U, {at(1U, 400.0, 300.0)}), scan(20U, {at(1U, 400.0, 300.0), at(2U, 500.0, 300.0)}),
                    scan(60U, {lift(1U, 400.0, 300.0), at(2U, 500.0, 341.0)}),
                    scan(100U, {at(2U, 500.0, 381.0)}), scan(140U, {lift(2U, 500.0, 381.0)})}});
    all.push_back({"second finger during a drag",
                   {scan(0U, {at(1U, 400.0, 300.0)}), scan(50U, {at(1U, 441.0, 300.0)}),
                    scan(80U, {at(1U, 461.0, 300.0), at(2U, 600.0, 400.0)}),
                    scan(110U, {at(1U, 481.0, 300.0), at(2U, 620.0, 400.0)}),
                    scan(140U, {lift(1U, 481.0, 300.0), lift(2U, 620.0, 400.0)})}});
    all.push_back({"three fingers",
                   {scan(0U, {at(1U, 400.0, 300.0)}), scan(20U, {at(1U, 400.0, 300.0), at(2U, 500.0, 300.0)}),
                    scan(40U, {at(1U, 400.0, 300.0), at(2U, 500.0, 300.0), at(3U, 600.0, 300.0)}),
                    scan(80U, {at(1U, 401.0, 341.0), at(2U, 501.0, 341.0), at(3U, 601.0, 341.0)}),
                    scan(120U, {lift(1U, 401.0, 341.0), lift(2U, 501.0, 341.0), lift(3U, 601.0, 341.0)})}});
    // Two quick taps by two fingers in turn, each landing on the device's
    // contact 0 again.
    all.push_back({"taps in turn", {scan(0U, {at(1U, 200.0, 200.0)}), scan(50U, {lift(1U, 200.0, 200.0)}),
                                    scan(700U, {at(2U, 900.0, 600.0)}), scan(760U, {lift(2U, 900.0, 600.0)}),
                                    scan(1400U, {at(3U, 905.0, 603.0)}), scan(1450U, {lift(3U, 905.0, 603.0)})}});
    return all;
}

// A value to a thousandth, a negative zero made positive: one path's
// rounding may leave -0.000 where the other's has 0.000.
double tidy(double value) {
    const double rounded = std::round(value * 1000.0) / 1000.0;
    return rounded == 0.0 ? 0.0 : rounded;
}

// A report's events as lines, pointer identities by contact (the order
// each first appears), positions to a thousandth: the macOS path carries
// positions through a fraction of the panel and back.
class EventLog final {
public:
    void record(const TouchReport& report) {
        for (std::size_t index = 0U; index < report.pointer_count; ++index) {
            const PointerEvent& event = report.pointers[index];
            char line[200];
            static_cast<void>(std::snprintf(line, sizeof line,
                "pointer %d button %d at %.3f,%.3f wheel %.3f,%.3f unit %d phase %d contact %u source %d clicks %u t %llu",
                static_cast<int>(event.action), static_cast<int>(event.button), tidy(event.position.x), tidy(event.position.y),
                tidy(event.wheel_delta.x), tidy(event.wheel_delta.y), static_cast<int>(event.wheel_unit),
                static_cast<int>(event.wheel_phase), contact_of(event.pointer_id),
                static_cast<int>(pointer_source(event.pointer_id)), event.click_count,
                static_cast<unsigned long long>(event.timestamp_nanoseconds)));
            lines.emplace_back(line);
        }
        if (report.has_gesture) {
            const GestureEvent& gesture = report.gesture;
            char line[200];
            static_cast<void>(std::snprintf(line, sizeof line,
                "gesture %d phase %d at %.3f,%.3f scale %.3f turn %.3f moved %.3f,%.3f",
                static_cast<int>(gesture.kind), static_cast<int>(gesture.gesture_phase), tidy(gesture.position.x),
                tidy(gesture.position.y), tidy(gesture.scale), tidy(gesture.rotation_degrees),
                tidy(gesture.translation.x), tidy(gesture.translation.y)));
            lines.emplace_back(line);
        }
        if (report.ring_phase != TouchRingPhase::none) {
            char line[120];
            static_cast<void>(std::snprintf(line, sizeof line, "ring %d at %.3f,%.3f over %llu",
                                            static_cast<int>(report.ring_phase), tidy(report.ring_position.x),
                                            tidy(report.ring_position.y),
                                            static_cast<unsigned long long>(report.ring_nanoseconds)));
            lines.emplace_back(line);
        }
        if (report.has_context) {
            char line[120];
            static_cast<void>(std::snprintf(line, sizeof line, "context at %.3f,%.3f", tidy(report.context_position.x),
                                            tidy(report.context_position.y)));
            lines.emplace_back(line);
        }
        if (report.cancel_hold) {
            lines.emplace_back("cancel hold");
        }
        if (report.arm_hold) {
            char line[80];
            static_cast<void>(std::snprintf(line, sizeof line, "arm hold %llu",
                                            static_cast<unsigned long long>(report.hold_deadline_nanoseconds)));
            lines.emplace_back(line);
        }
    }

    std::vector<std::string> lines;

private:
    unsigned contact_of(std::uint32_t pointer_id) {
        const std::map<std::uint32_t, unsigned>::const_iterator found = contacts_.find(pointer_id);
        if (found != contacts_.end()) {
            return (*found).second;
        }
        const unsigned next = static_cast<unsigned>(contacts_.size());
        contacts_.emplace(pointer_id, next);
        return next;
    }

    std::map<std::uint32_t, unsigned> contacts_;
};

struct Conditions final {
    TouchAction settle{TouchAction::automatic};
    bool gestures{};
};

TouchSettings settings_for(const Conditions& conditions) {
    TouchSettings settings{};
    settings.gestures_requested = conditions.gestures;
    return settings;
}

// One sample into the rules, settled as a host settles a first contact.
void feed(TouchTracker& tracker, const Conditions& conditions, TouchSampleAction action, TouchContactSample sample,
          EventLog& log) {
    if (touch_contact_settles(tracker, action, sample)) {
        sample.touch_action = conditions.settle;
    }
    const TouchReport report = touch_sample(tracker, settings_for(conditions), action, sample, Modifier::none);
    log.record(report);
}

void feed_wake(TouchTracker& tracker, std::uint64_t milliseconds, EventLog& log) {
    if (!tracker.hold) {
        return;
    }
    const TouchReport report = touch_hold_elapsed(tracker, milliseconds * millisecond);
    log.record(report);
}

// The contact path, as the X11 and Wayland hosts read their platform's
// contacts: each finger its own id, a begin, its updates and an end.
std::vector<std::string> through_contacts(const Scenario& scenario, const Conditions& conditions) {
    EventLog log;
    TouchTracker tracker{};
    std::map<std::uint32_t, bool> touching;
    for (const Scan& step : scenario.scans) {
        if (step.wake) {
            feed_wake(tracker, step.milliseconds, log);
            continue;
        }
        for (const FingerReport& finger : step.fingers) {
            const bool known = touching.count(finger.finger) != 0U;
            if (!finger.tip && !known) {
                continue;
            }
            const TouchSampleAction action = !finger.tip ? TouchSampleAction::up
                                             : known      ? TouchSampleAction::update
                                                          : TouchSampleAction::down;
            TouchContactSample sample{};
            // An XI2 touch id: the platform's own numbering.
            sample.pointer_id = 9000U + finger.finger;
            sample.kind = TouchContactKind::touch;
            sample.in_contact = finger.tip;
            sample.position = Point{finger.x, finger.y};
            sample.timestamp_nanoseconds = step.milliseconds * millisecond;
            feed(tracker, conditions, action, sample, log);
            if (finger.tip) {
                touching[finger.finger] = true;
            } else {
                touching.erase(finger.finger);
            }
        }
    }
    return log.lines;
}

// The panel's side of a scenario: which device contact each finger holds
// (the lowest free, reused after a lift, as digitizers number them).
class PanelFingers final {
public:
    std::uint32_t device_contact(std::uint32_t finger) {
        const std::map<std::uint32_t, std::uint32_t>::const_iterator found = held_.find(finger);
        if (found != held_.end()) {
            return (*found).second;
        }
        std::uint32_t candidate = 0U;
        bool taken = true;
        while (taken) {
            taken = false;
            for (const std::pair<const std::uint32_t, std::uint32_t>& entry : held_) {
                if (entry.second == candidate) {
                    taken = true;
                    ++candidate;
                    break;
                }
            }
        }
        held_.emplace(finger, candidate);
        return candidate;
    }

    void lifted(std::uint32_t finger) { held_.erase(finger); }

private:
    std::map<std::uint32_t, std::uint32_t> held_;
};

// The one display the sequences' glass covers, at the desktop's origin.
const std::array<TouchDisplayFrame, 1> panel_display{{{0.0, 0.0, panel_width, panel_height}}};

// The macOS host's path for one device: its reports read by its own
// descriptor, its contacts tracked, mapped by what the system's pointer
// shows; the system's press for a primary contact (its echo) comes as
// soon as the report that landed it, at the primary's true place.
class MacPath final {
public:
    explicit MacPath(PanelForm form) : form_(form), descriptor_(read_form(form)) {}

    // A device whose glass is already known (an earlier touch taught it).
    void know_the_glass() {
        TouchGlassPair pair{};
        pair.x_fraction = 0.5;
        pair.y_fraction = 0.5;
        pair.desktop = Point{panel_width / 2.0, panel_height / 2.0};
        learn_touch_glass(mapping.learning, pair, panel_display, TouchDesktopAxis::y_down);
    }

    // One scan of fingers: the reports the form makes of it, in order.
    std::vector<TouchMappedSample> scan(std::uint64_t milliseconds, const std::vector<FingerReport>& fingers) {
        std::vector<TouchMappedSample> taken;
        std::optional<Point> echo{};
        std::vector<SlotValue> slots;
        for (const FingerReport& finger : fingers) {
            if (finger.tip && touching_.empty() && !echo.has_value()) {
                echo = Point{finger.x, finger.y};
            }
            SlotValue slot{};
            slot.tip = finger.tip;
            slot.contact = fingers_.device_contact(finger.finger);
            slot.x = finger.x;
            slot.y = finger.y;
            slots.push_back(slot);
            if (finger.tip) {
                touching_[finger.finger] = true;
            } else {
                touching_.erase(finger.finger);
                fingers_.lifted(finger.finger);
            }
        }
        const std::size_t per_report = slots_per_report(form_);
        for (std::size_t first = 0U; first < slots.size(); first += per_report) {
            const std::size_t last = std::min(slots.size(), first + per_report);
            const std::vector<SlotValue> part(slots.begin() + static_cast<std::ptrdiff_t>(first),
                                              slots.begin() + static_cast<std::ptrdiff_t>(last));
            const std::uint32_t count = first == 0U ? static_cast<std::uint32_t>(slots.size()) : 0U;
            const std::vector<std::uint8_t> bytes = touch_report(form_, part, count);
            take(read_report(descriptor_, touch_report_of(form_), bytes), milliseconds, echo, taken);
        }
        return taken;
    }

    // One pen report.
    std::vector<TouchMappedSample> pen(std::uint64_t milliseconds, bool in_range, bool tip, bool barrel, double x,
                                       double y) {
        std::vector<TouchMappedSample> taken;
        std::optional<Point> echo{};
        if (tip && !pen_tip_) {
            echo = Point{x, y};
        }
        pen_tip_ = tip;
        const std::vector<std::uint8_t> bytes = pen_report(in_range, tip, barrel, x, y);
        take(read_report(descriptor_, 2U, bytes), milliseconds, echo, taken);
        return taken;
    }

    TouchDeviceMapping mapping{};

private:
    void take(const TouchDigitizerReading& reading, std::uint64_t milliseconds, std::optional<Point>& echo,
              std::vector<TouchMappedSample>& taken) {
        const TouchDigitizerSamples samples = touch_digitizer_report(contacts_, identities_, reading);
        const TouchMappedSamples mapped = map_touch_samples(mapping, samples, milliseconds * millisecond);
        append(mapped, taken);
        if (echo.has_value() && mapping.waiting) {
            const TouchMappedSamples released =
                touch_mapping_echo(mapping, *echo, panel_display, TouchDesktopAxis::y_down, milliseconds * millisecond);
            append(released, taken);
            echo.reset();
        }
    }

    static void append(const TouchMappedSamples& mapped, std::vector<TouchMappedSample>& taken) {
        for (std::size_t index = 0U; index < mapped.count; ++index) {
            taken.push_back(mapped.samples[index]);
        }
    }

    PanelForm form_;
    TouchDigitizerDescriptor descriptor_;
    TouchDigitizerContacts contacts_{};
    TouchIdentities identities_{};
    PanelFingers fingers_;
    std::map<std::uint32_t, bool> touching_;
    bool pen_tip_{};
};

// The macOS path's samples into one surface's rules, as the view feeds
// them: routed (a down, or a pen's hover, lands on the surface where it
// is placed), at the desktop point, at the report's time.
void feed_mapped(const std::vector<TouchMappedSample>& taken, TouchRoutes& routes, TouchTracker& tracker,
                 const Conditions& conditions, EventLog& log) {
    for (const TouchMappedSample& entry : taken) {
        const TouchDigitizerSample& digitized = entry.sample;
        const TouchSurfaceToken landed = entry.placed ? panel_surface : 0U;
        const TouchSurfaceToken surface = route_touch_sample(routes, digitized, landed);
        if (surface != panel_surface) {
            continue;
        }
        TouchContactSample sample{};
        sample.pointer_id = digitized.identity;
        sample.kind = digitized.kind;
        sample.in_contact = digitized.in_contact && (digitized.action == TouchSampleAction::down ||
                                                     digitized.action == TouchSampleAction::update);
        sample.barrel = digitized.barrel;
        sample.position = entry.desktop;
        sample.timestamp_nanoseconds = entry.nanoseconds;
        feed(tracker, conditions, digitized.action, sample, log);
    }
}

std::vector<std::string> through_panel(const Scenario& scenario, const Conditions& conditions, PanelForm form) {
    EventLog log;
    MacPath path(form);
    TouchRoutes routes{};
    TouchTracker tracker{};
    for (const Scan& step : scenario.scans) {
        if (step.wake) {
            feed_wake(tracker, step.milliseconds, log);
            continue;
        }
        feed_mapped(path.scan(step.milliseconds, step.fingers), routes, tracker, conditions, log);
    }
    return log.lines;
}

// A pen sequence: in range or not, the tip, the barrel, where; or the
// hold wake.
struct PenStep final {
    std::uint64_t milliseconds{};
    bool wake{};
    bool in_range{};
    bool tip{};
    bool barrel{};
    double x{};
    double y{};
};

struct PenScenario final {
    std::string name;
    std::vector<PenStep> steps;
};

PenStep hover(std::uint64_t milliseconds, double x, double y) {
    return PenStep{milliseconds, false, true, false, false, x, y};
}

PenStep pen_down(std::uint64_t milliseconds, double x, double y) {
    return PenStep{milliseconds, false, true, true, false, x, y};
}

PenStep barrel_down(std::uint64_t milliseconds, double x, double y) {
    return PenStep{milliseconds, false, true, true, true, x, y};
}

PenStep pen_out(std::uint64_t milliseconds, double x, double y) {
    return PenStep{milliseconds, false, false, false, false, x, y};
}

PenStep pen_wake(std::uint64_t milliseconds) {
    PenStep step{};
    step.milliseconds = milliseconds;
    step.wake = true;
    return step;
}

std::vector<PenScenario> pen_scenarios() {
    std::vector<PenScenario> all;
    all.push_back({"pen hover and tap", {hover(0U, 100.0, 100.0), hover(10U, 110.0, 105.0), pen_down(20U, 110.0, 105.0),
                                         pen_down(40U, 111.0, 105.0), hover(60U, 111.0, 105.0),
                                         pen_out(80U, 111.0, 105.0)}});
    all.push_back({"pen barrel press", {hover(0U, 300.0, 200.0), barrel_down(20U, 300.0, 200.0),
                                        barrel_down(50U, 340.0, 220.0), hover(80U, 340.0, 220.0),
                                        pen_out(100U, 340.0, 220.0)}});
    all.push_back({"pen drag", {pen_down(0U, 500.0, 400.0), pen_down(30U, 541.0, 400.0), pen_down(60U, 600.0, 420.0),
                                pen_out(90U, 600.0, 420.0)}});
    all.push_back({"pen hold", {pen_down(0U, 700.0, 300.0), pen_wake(800U), pen_down(900U, 702.0, 301.0),
                                hover(1000U, 702.0, 301.0), pen_out(1100U, 702.0, 301.0)}});
    return all;
}

// The contact path for a pen, as a host given pen contacts reads it (a
// Windows pointer id for the pen while in range): hovering an update out
// of contact, the tip a down and an up.
std::vector<std::string> pen_through_contacts(const PenScenario& scenario, const Conditions& conditions) {
    EventLog log;
    TouchTracker tracker{};
    bool in_range = false;
    bool tip = false;
    std::uint32_t session = 0U;
    for (const PenStep& step : scenario.steps) {
        if (step.wake) {
            feed_wake(tracker, step.milliseconds, log);
            continue;
        }
        if (step.in_range && !in_range) {
            ++session;
        }
        TouchContactSample sample{};
        sample.pointer_id = 7000U + session;
        sample.kind = TouchContactKind::pen;
        sample.position = Point{step.x, step.y};
        sample.timestamp_nanoseconds = step.milliseconds * millisecond;
        if (step.tip && !tip) {
            sample.in_contact = true;
            sample.barrel = step.barrel;
            feed(tracker, conditions, TouchSampleAction::down, sample, log);
        } else if (!step.tip && tip) {
            feed(tracker, conditions, TouchSampleAction::up, sample, log);
        } else if (step.in_range) {
            sample.in_contact = step.tip;
            feed(tracker, conditions, TouchSampleAction::update, sample, log);
        }
        in_range = step.in_range;
        tip = step.tip;
    }
    return log.lines;
}

std::vector<std::string> pen_through_panel(const PenScenario& scenario, const Conditions& conditions) {
    EventLog log;
    MacPath path(PanelForm::hybrid);
    path.know_the_glass();
    TouchRoutes routes{};
    TouchTracker tracker{};
    for (const PenStep& step : scenario.steps) {
        if (step.wake) {
            feed_wake(tracker, step.milliseconds, log);
            continue;
        }
        feed_mapped(path.pen(step.milliseconds, step.in_range, step.tip, step.barrel, step.x, step.y), routes, tracker,
                    conditions, log);
    }
    return log.lines;
}

std::string describe(const Conditions& conditions) {
    return "settle " + std::to_string(static_cast<int>(conditions.settle)) +
           (conditions.gestures ? " with gestures" : " without gestures");
}

bool has_line(const std::vector<std::string>& lines, const std::string& start) {
    for (const std::string& line : lines) {
        if (line.rfind(start, 0U) == 0U) {
            return true;
        }
    }
    return false;
}

std::size_t count_lines(const std::vector<std::string>& lines, const std::string& start) {
    std::size_t count = 0U;
    for (const std::string& line : lines) {
        if (line.rfind(start, 0U) == 0U) {
            ++count;
        }
    }
    return count;
}

void compare(const std::vector<std::string>& contacts, const std::vector<std::string>& panel, const std::string& where) {
    require(!contacts.empty(), where + ": the sequence makes events");
    const std::size_t shorter = std::min(contacts.size(), panel.size());
    for (std::size_t index = 0U; index < shorter; ++index) {
        require(contacts[index] == panel[index], where + ": event " + std::to_string(index) +
                                                     " differs: contacts '" + contacts[index] + "', panel '" +
                                                     panel[index] + "'");
    }
    require(contacts.size() == panel.size(), where + ": the panel gives " + std::to_string(panel.size()) +
                                                 " events, the contacts " + std::to_string(contacts.size()));
}

constexpr std::array<TouchAction, 7> every_settle{
    TouchAction::automatic, TouchAction::none, TouchAction::pan_x, TouchAction::pan_y,
    TouchAction::pan_x | TouchAction::pan_y, TouchAction::pinch_zoom, touch_action_all};

void test_one_sequence_every_form() {
    std::size_t compared = 0U;
    for (const PanelForm form : panel_forms) {
        for (const Scenario& scenario : scenarios()) {
            for (const TouchAction settle : every_settle) {
                for (const bool gestures : {false, true}) {
                    Conditions conditions{};
                    conditions.settle = settle;
                    conditions.gestures = gestures;
                    const std::vector<std::string> contacts = through_contacts(scenario, conditions);
                    const std::vector<std::string> panel = through_panel(scenario, conditions, form);
                    compare(contacts, panel, form_name(form) + ", " + scenario.name + ", " + describe(conditions));
                    ++compared;
                }
            }
        }
    }
    require(compared == panel_forms.size() * scenarios().size() * every_settle.size() * 2U,
            "every sequence ran through every form under every condition");
}

void test_pen_sequences() {
    std::size_t compared = 0U;
    for (const PenScenario& scenario : pen_scenarios()) {
        for (const TouchAction settle : every_settle) {
            Conditions conditions{};
            conditions.settle = settle;
            const std::vector<std::string> contacts = pen_through_contacts(scenario, conditions);
            const std::vector<std::string> panel = pen_through_panel(scenario, conditions);
            compare(contacts, panel, scenario.name + ", " + describe(conditions));
            ++compared;
        }
    }
    require(compared == pen_scenarios().size() * every_settle.size(), "every pen sequence ran");
    Conditions plain{};
    const std::vector<std::string> hovered = pen_through_panel(pen_scenarios()[0], plain);
    require(has_line(hovered, "pointer 0 button 0 at 100.000,100.000"), "a hovering pen moves the pointer");
    const std::vector<std::string> barrel = pen_through_panel(pen_scenarios()[1], plain);
    require(has_line(barrel, "pointer 1 button 2 at 300.000,200.000"),
            "the barrel held as the tip touches presses the secondary button");
}

const Scenario& scenario_named(std::vector<Scenario>&& all, const std::string& name) = delete;
const Scenario& scenario_named(const std::vector<Scenario>& all, const std::string& name) {
    for (const Scenario& scenario : all) {
        if (scenario.name == name) {
            return scenario;
        }
    }
    throw std::runtime_error("no scenario " + name);
}

// What the panel's sequences become (the macOS path; the contact path is
// the same by the test above): the owner's touch rulings hold on the Mac.
void test_the_panel_follows_the_touch_rulings() {
    const std::vector<Scenario> all = scenarios();
    Conditions plain{};
    plain.settle = TouchAction::pan_x | TouchAction::pan_y;
    Conditions pinching{};
    pinching.settle = touch_action_all;
    pinching.gestures = true;

    const std::vector<std::string> tap = through_panel(scenario_named(all, "tap"), plain, PanelForm::hybrid);
    require(count_lines(tap, "pointer 1 button 1") == 1U && count_lines(tap, "pointer 2 button 1") == 1U,
            "a tap is one primary press and release");
    const std::vector<std::string> taps = through_panel(scenario_named(all, "double tap"), plain, PanelForm::hybrid);
    require(has_line(taps, "pointer 1 button 1 at 430.000,330.000"), "the second tap presses where it touched");
    bool doubled = false;
    for (const std::string& line : taps) {
        if (line.rfind("pointer 1 button 1 at 430.000,330.000", 0U) == 0U && line.find("clicks 2") != std::string::npos) {
            doubled = true;
        }
    }
    require(doubled, "two taps 30 units and 400 ms apart are a double tap at the touch measures");

    const std::vector<std::string> pan = through_panel(scenario_named(all, "two-finger pan"), plain, PanelForm::hybrid);
    require(has_line(pan, "pointer 3") && !has_line(pan, "gesture"),
            "two fingers pan by default: wheels, never a magnify");
    const std::vector<std::string> spread = through_panel(scenario_named(all, "spread"), plain, PanelForm::hybrid);
    require(!has_line(spread, "gesture"), "a spread where nothing declares the pinch is no pinch");
    const std::vector<std::string> pinch = through_panel(scenario_named(all, "spread"), pinching, PanelForm::hybrid);
    require(has_line(pinch, "gesture"), "a spread on a control that takes gestures and declares the pinch pinches");
    const std::vector<std::string> turn = through_panel(scenario_named(all, "turn"), pinching, PanelForm::hybrid);
    require(has_line(turn, "gesture"), "and so does a turn");

    const std::vector<std::string> hold = through_panel(scenario_named(all, "hold"), plain, PanelForm::hybrid);
    require(has_line(hold, "ring 1 at 400.000,300.000 over 800000000"), "a contact shows the growing ring");
    require(has_line(hold, "ring 2"), "held still to the hold time, the ring completes");
    require(has_line(hold, "context at 404.000,302.000") && !has_line(hold, "pointer"),
            "and the lift is the context request, with no press");
    const std::vector<std::string> moved = through_panel(scenario_named(all, "hold moved off"), plain, PanelForm::hybrid);
    require(has_line(moved, "ring 3") && !has_line(moved, "context"),
            "moving past the slop after the ring completed closes it and makes no request");
}

// Descriptors: each form's layout is the one declared, and what is not a
// touch screen or pen, or not well formed, is refused.
void test_descriptors_are_read() {
    const TouchDigitizerDescriptor hybrid = read_form(PanelForm::hybrid);
    require(hybrid.report_ids && hybrid.touch_reports.size() == 1U && hybrid.pens.size() == 1U,
            "the hybrid device: one touch report and a pen, by report IDs");
    const TouchReportLayout& one = hybrid.touch_reports[0];
    require(one.report_id == 1U && one.length_bits == 56U && one.fingers.size() == 1U,
            "one finger a report, 56 bits");
    const TouchFingerFields& finger = one.fingers[0];
    require(finger.tip.bit_offset == 0U && finger.confidence.bit_offset == 1U && finger.contact.bit_offset == 8U &&
                finger.x.bit_offset == 16U && finger.x.bit_size == 16U && finger.x.logical_maximum == 12800 &&
                finger.y.bit_offset == 32U && finger.y.logical_maximum == 8000,
            "the finger's fields where the descriptor puts them, padding counted");
    require(one.contact_count.bit_offset == 48U && one.contact_count.bit_size == 8U,
            "the contact count outside the finger, a feature item taking no input bits");
    const TouchPenFields& pen = hybrid.pens[0].fields;
    require(hybrid.pens[0].report_id == 2U && pen.tip.bit_offset == 0U && pen.barrel.bit_offset == 1U &&
                pen.in_range.bit_offset == 5U && pen.x.bit_offset == 8U && pen.y.bit_offset == 24U &&
                pen.y.logical_maximum == 20000,
            "the pen's fields, inside its stylus collection");

    const TouchDigitizerDescriptor parallel = read_form(PanelForm::parallel);
    require(parallel.touch_reports.size() == 1U && parallel.pens.empty(), "the parallel device's mouse is not read");
    const TouchReportLayout& five = parallel.touch_reports[0];
    require(five.report_id == 3U && five.fingers.size() == 5U && five.fingers[4].x.bit_offset == 4U * 48U + 16U &&
                five.contact_count.bit_offset == 256U && five.length_bits == 264U,
            "five slots a report, the scan time skipped, the count last");

    const TouchDigitizerDescriptor packed = read_form(PanelForm::packed);
    require(!packed.report_ids && packed.touch_reports.size() == 1U && packed.touch_reports[0].report_id == 0U,
            "the packed device uses no report IDs");
    const TouchFingerFields& second = packed.touch_reports[0].fingers.at(1U);
    require(second.contact.bit_offset == 36U && second.contact.bit_size == 5U && second.x.bit_offset == 41U &&
                second.x.logical_minimum == -6400 && second.y.bit_offset == 56U && second.y.bit_size == 14U &&
                second.y.logical_minimum == 1000,
            "fields across byte boundaries, a signed range and an offset one");
    const std::vector<std::uint8_t> bytes = touch_report(PanelForm::packed, {SlotValue{true, true, 3U, 0.0, 800.0}}, 1U);
    const TouchDigitizerReading low = read_report(packed, 0U, bytes);
    require(low.slot_count == 2U && low.slots[0].tip && low.slots[0].device_contact == 3U &&
                close_to(low.slots[0].x_fraction, 0.0) && close_to(low.slots[0].y_fraction, 1.0) && low.counted &&
                low.contact_count == 1U,
            "a signed minimum reads as the glass's left edge, the offset maximum as its bottom");

    // Refused: a touch pad (Digitizers 0x05), a mouse alone, a truncated
    // descriptor, an unclosed or unopened collection, a zero report ID, one
    // past the size bound.
    DescriptorWriter pad;
    pad.page(digitizers);
    pad.usage(0x05);
    pad.collection(1);
    pad.usage(0x22);
    pad.collection(2);
    pad.usage(0x42);
    pad.logical(0, 1);
    pad.fields(1, 1);
    pad.input(0x02);
    pad.page(generic_desktop);
    pad.usage(0x30);
    pad.usage(0x31);
    pad.logical(0, 1000);
    pad.fields(16, 2);
    pad.input(0x02);
    pad.end_collection();
    pad.end_collection();
    require(!read_touch_hid_descriptor(pad.bytes).has_value(), "a touch pad is no touch screen");
    DescriptorWriter mouse;
    mouse.page(generic_desktop);
    mouse.usage(0x02);
    mouse.collection(1);
    mouse.usage(0x30);
    mouse.logical(-127, 127);
    mouse.fields(8, 1);
    mouse.input(0x06);
    mouse.end_collection();
    require(!read_touch_hid_descriptor(mouse.bytes).has_value(), "a mouse is not read");
    std::vector<std::uint8_t> truncated = descriptor_for(PanelForm::hybrid);
    truncated.pop_back();
    require(!read_touch_hid_descriptor(truncated).has_value(), "a descriptor missing its last end is refused");
    std::vector<std::uint8_t> cut = descriptor_for(PanelForm::hybrid);
    cut.resize(cut.size() / 2U);
    cut.push_back(0x26U);
    require(!read_touch_hid_descriptor(cut).has_value(), "an item cut short is refused");
    std::vector<std::uint8_t> unopened = descriptor_for(PanelForm::hybrid);
    unopened.insert(unopened.begin(), 0xC0U);
    require(!read_touch_hid_descriptor(unopened).has_value(), "an end before any collection is refused");
    DescriptorWriter zero;
    zero.report_id(0);
    std::vector<std::uint8_t> zero_id = zero.bytes;
    const std::vector<std::uint8_t> rest = descriptor_for(PanelForm::hybrid);
    zero_id.insert(zero_id.end(), rest.begin(), rest.end());
    require(!read_touch_hid_descriptor(zero_id).has_value(), "report ID 0 is refused");
    std::vector<std::uint8_t> huge = descriptor_for(PanelForm::hybrid);
    huge.resize(hid_descriptor_byte_limit + 1U, 0x00U);
    require(!read_touch_hid_descriptor(huge).has_value(), "a descriptor past the size bound is refused");
}

TouchDigitizerSamples hybrid_finger(TouchDigitizerContacts& contacts, TouchIdentities& identities,
                                    std::uint32_t device_contact, bool tip, std::uint32_t count) {
    static const TouchDigitizerDescriptor descriptor = read_form(PanelForm::hybrid);
    SlotValue slot{};
    slot.tip = tip;
    slot.contact = device_contact;
    slot.x = 100.0 + 100.0 * static_cast<double>(device_contact);
    slot.y = 200.0;
    const std::vector<std::uint8_t> bytes = touch_report(PanelForm::hybrid, {slot}, count);
    return touch_digitizer_report(contacts, identities, read_report(descriptor, 1U, bytes));
}

// Identities: never reused, whatever the device reuses, kept to the lift,
// unique across devices.
void test_identities_are_never_reused() {
    TouchDigitizerContacts contacts{};
    TouchIdentities identities{};
    std::uint32_t last = 0U;
    for (std::uint32_t touch = 0U; touch < 1000U; ++touch) {
        const TouchDigitizerSamples landed = hybrid_finger(contacts, identities, 0U, true, 1U);
        require(landed.samples.count() == 1U && landed.samples.view()[0].action == TouchSampleAction::down,
                "each touch of the device's contact 0 lands a contact");
        require(landed.samples.view()[0].identity > last, "its identity is new, never one issued before");
        last = landed.samples.view()[0].identity;
        const TouchDigitizerSamples moved = hybrid_finger(contacts, identities, 0U, true, 1U);
        require(moved.samples.count() == 1U && moved.samples.view()[0].identity == last,
                "and the contact keeps it while it moves");
        const TouchDigitizerSamples lifted = hybrid_finger(contacts, identities, 0U, false, 1U);
        require(lifted.samples.count() == 1U && lifted.samples.view()[0].action == TouchSampleAction::up &&
                    lifted.samples.view()[0].identity == last,
                "and to its lift");
    }
    TouchDigitizerContacts spent{};
    TouchIdentities none_left{};
    none_left.next = contact_identity_mask + 1U;
    require(hybrid_finger(spent, none_left, 0U, true, 1U).samples.count() == 0U,
            "spent identities take no contact rather than wrap");
    TouchDigitizerContacts many{};
    TouchIdentities enough{};
    for (std::uint32_t finger = 0U; finger < 11U; ++finger) {
        const TouchDigitizerSamples samples = hybrid_finger(many, enough, finger, true, finger == 0U ? 11U : 0U);
        require(samples.samples.count() == (finger < touch_digitizer_contact_capacity ? 1U : 0U),
                "ten fingers land, an eleventh is ignored");
    }
    // Two devices, one process: each device's contact 0 is a contact of its
    // own.
    TouchIdentities shared{};
    TouchDigitizerContacts first{};
    TouchDigitizerContacts second{};
    const TouchDigitizerSamples on_first = hybrid_finger(first, shared, 0U, true, 1U);
    const TouchDigitizerSamples on_second = hybrid_finger(second, shared, 0U, true, 1U);
    require(on_first.samples.count() == 1U && on_second.samples.count() == 1U &&
                on_first.samples.view()[0].identity != on_second.samples.view()[0].identity,
            "two devices' contacts never share an identity");
}

// Scans: a contact a whole scan leaves out ends as lost; a device that sets
// the count in every report loses nothing; padding and palms are no touch.
void test_scans_find_lost_contacts() {
    {
        TouchDigitizerContacts contacts{};
        TouchIdentities identities{};
        static_cast<void>(hybrid_finger(contacts, identities, 0U, true, 2U));
        static_cast<void>(hybrid_finger(contacts, identities, 1U, true, 0U));
        // The next scan names only contact 0: contact 1's lift was lost.
        static_cast<void>(hybrid_finger(contacts, identities, 0U, true, 1U));
        const TouchDigitizerSamples next = hybrid_finger(contacts, identities, 0U, true, 1U);
        require(next.samples.count() == 2U && next.samples.view()[0].action == TouchSampleAction::capture_lost &&
                    next.samples.view()[1].action == TouchSampleAction::update,
                "a contact a whole scan left out ends as lost before the next scan's report");
    }
    {
        TouchDigitizerContacts contacts{};
        TouchIdentities identities{};
        for (std::uint32_t round = 0U; round < 20U; ++round) {
            const TouchDigitizerSamples first = hybrid_finger(contacts, identities, 0U, true, 2U);
            const TouchDigitizerSamples second = hybrid_finger(contacts, identities, 1U, true, 2U);
            require(first.samples.count() == 1U && second.samples.count() == 1U &&
                        first.samples.view()[0].action != TouchSampleAction::capture_lost &&
                        second.samples.view()[0].action != TouchSampleAction::capture_lost,
                    "a device that sets the count in every report of a scan loses no contact");
        }
    }
    {
        TouchDigitizerContacts contacts{};
        TouchIdentities identities{};
        static_cast<void>(hybrid_finger(contacts, identities, 0U, true, 2U));
        static_cast<void>(hybrid_finger(contacts, identities, 1U, true, 0U));
        const TouchDigitizerSamples gone = touch_digitizer_lost(contacts);
        require(gone.samples.count() == 2U && gone.samples.view()[0].action == TouchSampleAction::capture_lost &&
                    gone.samples.view()[1].action == TouchSampleAction::capture_lost,
                "a device that goes away ends every contact as lost");
    }
    {
        // A parallel report of two fingers: its three padding slots, which
        // hold a stale finger, are no contacts; a zero count outside a scan
        // holds none.
        const TouchDigitizerDescriptor descriptor = read_form(PanelForm::parallel);
        TouchDigitizerContacts contacts{};
        TouchIdentities identities{};
        const std::vector<SlotValue> two{SlotValue{true, true, 0U, 10.0, 10.0}, SlotValue{true, true, 1U, 20.0, 20.0}};
        const TouchDigitizerSamples landed =
            touch_digitizer_report(contacts, identities, read_report(descriptor, 3U, touch_report(PanelForm::parallel, two, 2U)));
        require(landed.samples.count() == 2U, "two fingers, not the padding's stale one");
        const TouchDigitizerSamples empty =
            touch_digitizer_report(contacts, identities, read_report(descriptor, 3U, touch_report(PanelForm::parallel, {}, 0U)));
        require(empty.samples.count() == 0U, "a report counting none holds no contact");
    }
    {
        // A palm: confidence cleared.
        const TouchDigitizerDescriptor descriptor = read_form(PanelForm::hybrid);
        TouchDigitizerContacts contacts{};
        TouchIdentities identities{};
        const std::vector<SlotValue> palm{SlotValue{true, false, 0U, 10.0, 10.0}};
        require(touch_digitizer_report(contacts, identities,
                                       read_report(descriptor, 1U, touch_report(PanelForm::hybrid, palm, 1U)))
                        .samples.count() == 0U,
                "a palm landing is not taken");
        const std::vector<SlotValue> finger{SlotValue{true, true, 0U, 10.0, 10.0}};
        static_cast<void>(touch_digitizer_report(contacts, identities,
                                                 read_report(descriptor, 1U, touch_report(PanelForm::hybrid, finger, 1U))));
        const TouchDigitizerSamples rejected = touch_digitizer_report(
            contacts, identities, read_report(descriptor, 1U, touch_report(PanelForm::hybrid, palm, 1U)));
        require(rejected.samples.count() == 1U && rejected.samples.view()[0].action == TouchSampleAction::capture_lost,
                "a contact turned palm ends as lost, not as a lift");
    }
    // A lost contact through the rules: a pressed button is released, so
    // nothing stays pressed.
    {
        TouchDigitizerContacts contacts{};
        TouchIdentities identities{};
        TouchTracker tracker{};
        const TouchSettings settings{};
        TouchDigitizerSamples samples = hybrid_finger(contacts, identities, 0U, true, 1U);
        TouchContactSample sample{};
        sample.pointer_id = samples.samples.view()[0].identity;
        sample.in_contact = true;
        sample.touch_action = TouchAction::none;
        sample.position = Point{100.0, 200.0};
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, sample, Modifier::none));
        sample.position = Point{160.0, 200.0};
        const TouchReport pressed = touch_sample(tracker, settings, TouchSampleAction::update, sample, Modifier::none);
        require(pressed.pointer_count == 2U && pressed.pointers[0].action == PointerAction::down, "a drag presses");
        samples = touch_digitizer_lost(contacts);
        require(samples.samples.count() == 1U, "the device loses the contact");
        const TouchReport released =
            touch_sample(tracker, settings, samples.samples.view()[0].action, sample, Modifier::none);
        require(released.pointer_count == 1U && released.pointers[0].action == PointerAction::up,
                "and the rules release its button");
    }
}

TouchDigitizerSample digitizer_sample(TouchSampleAction action, std::uint32_t identity) {
    TouchDigitizerSample sample{};
    sample.action = action;
    sample.identity = identity;
    return sample;
}

// Capture: a contact belongs to the surface it landed on, to its lift.
void test_contacts_stay_with_their_surface() {
    constexpr TouchSurfaceToken left = 11U;
    constexpr TouchSurfaceToken right = 12U;
    TouchRoutes routes{};
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::down, 1U), left) == left,
            "a contact goes to the surface it landed on");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::update, 1U), right) == left,
            "moved over another surface, it stays with its own: the landing surface is not read again");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::down, 2U), right) == right,
            "a second finger on another surface goes there");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::up, 1U), right) == left,
            "the lift goes where the contact landed");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::update, 1U), left) == 0U,
            "and the route is forgotten after it");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::down, 3U), 0U) == 0U,
            "a contact that landed on no surface goes nowhere");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::update, 3U), left) == 0U,
            "even when it moves onto one");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::up, 3U), left) == 0U,
            "to its lift");
    TouchDigitizerSample hovering = digitizer_sample(TouchSampleAction::update, 4U);
    hovering.kind = TouchContactKind::pen;
    hovering.in_contact = false;
    require(route_touch_sample(routes, hovering, left) == left && route_touch_sample(routes, hovering, right) == right,
            "a hovering pen goes to the surface under it, with no capture");
    require(withdraw_touch_routes(routes, right) == 1U, "a surface that goes away withdraws its contact");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::update, 2U), right) == 0U &&
                route_touch_sample(routes, digitizer_sample(TouchSampleAction::up, 2U), right) == 0U,
            "whose later reports then go nowhere");

    // Two fingers on two surfaces are two single contacts: each surface's
    // rules see one finger and tap; neither sees a manipulation.
    TouchRoutes split{};
    TouchTracker on_left{};
    TouchTracker on_right{};
    const TouchSettings settings{};
    std::size_t taps = 0U;
    const std::array<std::pair<TouchSampleAction, std::uint32_t>, 4> sequence{{
        {TouchSampleAction::down, 1U}, {TouchSampleAction::down, 2U}, {TouchSampleAction::up, 1U},
        {TouchSampleAction::up, 2U}}};
    for (const std::pair<TouchSampleAction, std::uint32_t>& step : sequence) {
        const TouchSurfaceToken landed = step.second == 1U ? left : right;
        const TouchSurfaceToken surface = route_touch_sample(split, digitizer_sample(step.first, step.second), landed);
        TouchTracker& tracker = surface == left ? on_left : on_right;
        TouchContactSample sample{};
        sample.pointer_id = step.second;
        sample.in_contact = step.first == TouchSampleAction::down;
        sample.position = Point{50.0, 50.0};
        sample.timestamp_nanoseconds = 10U * millisecond;
        const TouchReport report = touch_sample(tracker, settings, step.first, sample, Modifier::none);
        require(!tracker.manipulating, "no surface makes a manipulation of fingers on two surfaces");
        if (report.pointer_count == 2U && report.pointers[1].action == PointerAction::up) {
            ++taps;
        }
    }
    require(taps == 2U, "each surface's finger taps");
}

// One process-wide source feeding two windows: the left half of the
// display is window A, the right half window B. Hybrid reports (the count
// in each scan's first report) carry fingers on both at once.
struct TwoWindows final {
    static constexpr TouchSurfaceToken a = 21U;
    static constexpr TouchSurfaceToken b = 22U;
    MacPath path{PanelForm::hybrid};
    TouchRoutes routes{};
    TouchTracker on_a{};
    TouchTracker on_b{};
    bool b_open{true};
    EventLog log_a;
    EventLog log_b;
};

TouchSurfaceToken window_under(const TwoWindows& windows, double x) {
    if (x < panel_width / 2.0) {
        return TwoWindows::a;
    }
    return windows.b_open ? TwoWindows::b : 0U;
}

void two_window_scan(TwoWindows& windows, std::uint64_t milliseconds, const std::vector<FingerReport>& fingers) {
    Conditions conditions{};
    conditions.settle = TouchAction::pan_x | TouchAction::pan_y;
    for (const TouchMappedSample& entry : windows.path.scan(milliseconds, fingers)) {
        const TouchDigitizerSample& taken = entry.sample;
        const TouchSurfaceToken under = entry.placed ? window_under(windows, entry.desktop.x) : 0U;
        const TouchSurfaceToken surface = route_touch_sample(windows.routes, taken, under);
        if (surface == 0U) {
            continue;
        }
        require(surface == TwoWindows::a || windows.b_open, "nothing reaches a window that went away");
        TouchContactSample sample{};
        sample.pointer_id = taken.identity;
        sample.in_contact = taken.action == TouchSampleAction::down || taken.action == TouchSampleAction::update;
        // Each window's own coordinates: B's origin is the display's middle.
        const double origin = surface == TwoWindows::a ? 0.0 : panel_width / 2.0;
        sample.position = Point{entry.desktop.x - origin, entry.desktop.y};
        sample.timestamp_nanoseconds = entry.nanoseconds;
        TouchTracker& tracker = surface == TwoWindows::a ? windows.on_a : windows.on_b;
        EventLog& log = surface == TwoWindows::a ? windows.log_a : windows.log_b;
        feed(tracker, conditions, taken.action, sample, log);
    }
}

void test_one_source_feeds_every_window() {
    {
        // A finger on each window at once: each window's finger taps; no
        // window sees a manipulation.
        TwoWindows windows;
        two_window_scan(windows, 0U, {at(0U, 300.0, 300.0), at(1U, 900.0, 300.0)});
        require(!windows.on_a.manipulating && !windows.on_b.manipulating,
                "two fingers on two windows are no manipulation");
        two_window_scan(windows, 60U, {lift(0U, 300.0, 300.0), lift(1U, 900.0, 300.0)});
        require(count_lines(windows.log_a.lines, "pointer 2 button 1") == 1U &&
                    count_lines(windows.log_b.lines, "pointer 2 button 1") == 1U,
                "each window's finger taps");
        require(has_line(windows.log_b.lines, "pointer 1 button 1 at 260.000,300.000"),
                "in that window's own coordinates");
    }
    {
        // A finger dragged from A across onto B stays with A, to its lift.
        TwoWindows windows;
        two_window_scan(windows, 0U, {at(0U, 500.0, 300.0)});
        two_window_scan(windows, 50U, {at(0U, 700.0, 300.0)});
        two_window_scan(windows, 90U, {at(0U, 900.0, 300.0)});
        two_window_scan(windows, 130U, {lift(0U, 900.0, 300.0)});
        require(windows.log_b.lines.empty(), "the window the finger crossed onto hears nothing of it");
        require(has_line(windows.log_a.lines, "pointer 3"), "the window it landed on pans with it");
        bool ended_there = false;
        for (const std::string& line : windows.log_a.lines) {
            if (line.rfind("pointer 3", 0U) == 0U && line.find("at 900.000,300.000") != std::string::npos) {
                ended_there = true;
            }
        }
        require(ended_there, "in its own coordinates, past its own edge");
    }
    {
        // Two fingers on A pan A while a finger rests on B.
        TwoWindows windows;
        two_window_scan(windows, 0U, {at(2U, 900.0, 300.0)});
        two_window_scan(windows, 20U, {at(2U, 900.0, 300.0), at(0U, 200.0, 300.0)});
        two_window_scan(windows, 40U, {at(2U, 900.0, 300.0), at(0U, 200.0, 300.0), at(1U, 300.0, 300.0)});
        require(windows.on_a.manipulating && !windows.on_b.manipulating,
                "the window with two fingers makes its manipulation; the other keeps its single finger");
        two_window_scan(windows, 80U, {at(2U, 900.0, 300.0), at(0U, 200.0, 341.0), at(1U, 300.0, 341.0)});
        require(has_line(windows.log_a.lines, "pointer 3"), "and the two fingers pan it");
    }
    {
        // A window that goes away mid-contact: its finger's later reports go
        // nowhere, the other window's go on.
        TwoWindows windows;
        two_window_scan(windows, 0U, {at(0U, 300.0, 300.0), at(1U, 900.0, 300.0)});
        require(withdraw_touch_routes(windows.routes, TwoWindows::b) == 1U, "B's contact is withdrawn with it");
        windows.b_open = false;
        windows.on_b = TouchTracker{};
        const std::size_t heard = windows.log_b.lines.size();
        two_window_scan(windows, 40U, {at(0U, 341.0, 300.0), at(1U, 941.0, 300.0)});
        two_window_scan(windows, 80U, {lift(0U, 341.0, 300.0), lift(1U, 941.0, 300.0)});
        require(windows.log_b.lines.size() == heard, "nothing more reaches the window that went away");
        require(has_line(windows.log_a.lines, "pointer 3"), "and A's finger goes on panning A");
        two_window_scan(windows, 120U, {at(1U, 900.0, 300.0)});
        require(windows.log_b.lines.size() == heard, "a new finger where B was lands on nothing");
    }
}

TouchDigitizerSample glass_sample(TouchSampleAction action, std::uint32_t identity, double x, double y) {
    TouchDigitizerSample sample{};
    sample.action = action;
    sample.identity = identity;
    sample.in_contact = action == TouchSampleAction::down || action == TouchSampleAction::update;
    sample.x_fraction = x;
    sample.y_fraction = y;
    return sample;
}

TouchDigitizerSamples samples_of(std::initializer_list<TouchDigitizerSample> list) {
    TouchDigitizerSamples samples{};
    for (const TouchDigitizerSample& sample : list) {
        require(samples.samples.push(sample), "the samples hold the list");
    }
    return samples;
}

TouchGlassPair glass_pair(double x, double y, double desktop_x, double desktop_y) {
    TouchGlassPair pair{};
    pair.x_fraction = x;
    pair.y_fraction = y;
    pair.desktop = Point{desktop_x, desktop_y};
    return pair;
}

// The glass on the desktop, learned from the system's pointer.
void test_the_glass_is_learned_from_echoes() {
    {
        // One display: one pair places the whole glass.
        TouchGlassLearning learning{};
        learn_touch_glass(learning, glass_pair(0.25, 0.5, 320.0, 400.0), panel_display, TouchDesktopAxis::y_down);
        require(learning.transform.known, "one pair teaches the transform");
        require(point_near(touch_glass_point(learning.transform, 0.0, 0.0), 0.0, 0.0) &&
                    point_near(touch_glass_point(learning.transform, 1.0, 1.0), 1280.0, 800.0) &&
                    point_near(touch_glass_point(learning.transform, 0.75, 0.25), 960.0, 200.0),
                "the glass covers the display the echo was on");
    }
    {
        // Two displays: the glass is the one the echo landed on.
        const std::array<TouchDisplayFrame, 2> displays{{{0.0, 0.0, 1920.0, 1080.0}, {1920.0, 0.0, 1280.0, 800.0}}};
        TouchGlassLearning learning{};
        learn_touch_glass(learning, glass_pair(0.5, 0.5, 2560.0, 400.0), displays, TouchDesktopAxis::y_down);
        require(point_near(touch_glass_point(learning.transform, 0.0, 0.0), 1920.0, 0.0) &&
                    point_near(touch_glass_point(learning.transform, 1.0, 1.0), 3200.0, 800.0),
                "across two displays, the second display's rectangle");
        // AppKit's desktop: y up, the second display's bottom at 280.
        const std::array<TouchDisplayFrame, 2> appkit{{{0.0, 0.0, 1920.0, 1080.0}, {1920.0, 280.0, 1280.0, 800.0}}};
        TouchGlassLearning upward{};
        learn_touch_glass(upward, glass_pair(0.5, 0.5, 2560.0, 680.0), appkit, TouchDesktopAxis::y_up);
        require(point_near(touch_glass_point(upward.transform, 0.0, 0.0), 1920.0, 1080.0) &&
                    point_near(touch_glass_point(upward.transform, 1.0, 1.0), 3200.0, 280.0),
                "with y up, the glass's top-left is the display's top-left");
    }
    {
        // A glass over the right half of its display: two pairs apart on
        // both axes measure it.
        TouchGlassLearning learning{};
        learn_touch_glass(learning, glass_pair(0.1, 0.1, 704.0, 80.0), panel_display, TouchDesktopAxis::y_down);
        learn_touch_glass(learning, glass_pair(0.9, 0.9, 1216.0, 720.0), panel_display, TouchDesktopAxis::y_down);
        require(point_near(touch_glass_point(learning.transform, 0.0, 0.0), 640.0, 0.0) &&
                    point_near(touch_glass_point(learning.transform, 1.0, 1.0), 1280.0, 800.0),
                "two pairs measure a glass covering part of its display");
        learn_touch_glass(learning, glass_pair(0.5, 0.5, 960.0, 400.0), panel_display, TouchDesktopAxis::y_down);
        require(point_near(touch_glass_point(learning.transform, 0.0, 0.0), 640.0, 0.0),
                "and a later pair agrees with the measured scale");
    }
    {
        TouchGlassLearning learning{};
        learn_touch_glass(learning, glass_pair(0.5, 0.5, -500.0, -500.0), panel_display, TouchDesktopAxis::y_down);
        require(!learning.transform.known, "an echo on no display teaches nothing yet");
    }
}

// Desktop points for glass fractions under a given panel orientation.
struct Orientation final {
    std::string name;
    TouchDisplayFrame display{};
    // desktop x = xx * fx + xy * fy + x0, y = yx * fx + yy * fy + y0.
    double xx{};
    double xy{};
    double x0{};
    double yx{};
    double yy{};
    double y0{};
};

Point oriented(const Orientation& orientation, double x, double y) {
    return Point{orientation.xx * x + orientation.xy * y + orientation.x0,
                 orientation.yx * x + orientation.yy * y + orientation.y0};
}

// A panel rotated, flipped or mirrored against its display: three pairs,
// not collinear, fit it whole; collinear ones do not.
void test_the_glass_fits_rotation_and_mirroring() {
    const std::vector<Orientation> orientations{
        {"rotated 90 degrees", {0.0, 0.0, 800.0, 1280.0}, 0.0, -800.0, 800.0, 1280.0, 0.0, 0.0},
        {"rotated 180 degrees", {0.0, 0.0, 1280.0, 800.0}, -1280.0, 0.0, 1280.0, 0.0, -800.0, 800.0},
        {"mirrored", {0.0, 0.0, 1280.0, 800.0}, -1280.0, 0.0, 1280.0, 0.0, 800.0, 0.0},
        {"upright", {0.0, 0.0, 1280.0, 800.0}, 1280.0, 0.0, 0.0, 0.0, 800.0, 0.0},
    };
    const std::array<std::pair<double, double>, 3> glass{{{0.1, 0.1}, {0.9, 0.2}, {0.3, 0.8}}};
    for (const Orientation& orientation : orientations) {
        const std::array<TouchDisplayFrame, 1> displays{orientation.display};
        TouchGlassLearning learning{};
        for (const std::pair<double, double>& place : glass) {
            const Point desktop = oriented(orientation, place.first, place.second);
            learn_touch_glass(learning, glass_pair(place.first, place.second, desktop.x, desktop.y), displays,
                              TouchDesktopAxis::y_down);
        }
        require(learning.transform.affine, orientation.name + ": three pairs fit the whole transform");
        for (const std::pair<double, double>& probe :
             std::array<std::pair<double, double>, 4>{{{0.0, 0.0}, {1.0, 1.0}, {0.5, 0.25}, {0.0, 1.0}}}) {
            const Point expected = oriented(orientation, probe.first, probe.second);
            require(point_near(touch_glass_point(learning.transform, probe.first, probe.second), expected.x, expected.y),
                    orientation.name + ": every point of the glass lands where the panel shows it");
        }
    }
    // Collinear pairs fit no rotation; a fourth off their line does.
    const Orientation& mirrored = orientations[2];
    const std::array<TouchDisplayFrame, 1> displays{mirrored.display};
    TouchGlassLearning learning{};
    for (const std::pair<double, double>& place :
         std::array<std::pair<double, double>, 3>{{{0.1, 0.1}, {0.5, 0.5}, {0.9, 0.9}}}) {
        const Point desktop = oriented(mirrored, place.first, place.second);
        learn_touch_glass(learning, glass_pair(place.first, place.second, desktop.x, desktop.y), displays,
                          TouchDesktopAxis::y_down);
    }
    require(!learning.transform.affine && learning.transform.known,
            "collinear pairs leave translation and scale");
    const Point off_line = oriented(mirrored, 0.2, 0.8);
    learn_touch_glass(learning, glass_pair(0.2, 0.8, off_line.x, off_line.y), displays, TouchDesktopAxis::y_down);
    require(learning.transform.affine && point_near(touch_glass_point(learning.transform, 0.0, 0.0), 1280.0, 0.0),
            "a pair off their line fits the mirror");
}

// A display rearranged mid-session: followed at the next touch, the first
// contact after it held for its echo and placed by it.
void test_a_rearranged_display_is_followed() {
    std::array<TouchDisplayFrame, 2> displays{{{0.0, 0.0, 1920.0, 1080.0}, {1920.0, 0.0, 1280.0, 800.0}}};
    TouchDeviceMapping mapping{};
    const std::uint64_t start = 1'000U * millisecond;
    static_cast<void>(map_touch_samples(mapping, samples_of({glass_sample(TouchSampleAction::down, 1U, 0.5, 0.5)}), start));
    TouchMappedSamples released =
        touch_mapping_echo(mapping, Point{2560.0, 400.0}, displays, TouchDesktopAxis::y_down, start + millisecond);
    require(released.count == 1U && released.samples[0].placed && point_near(released.samples[0].desktop, 2560.0, 400.0),
            "the first contact is placed by its own echo");
    static_cast<void>(map_touch_samples(mapping, samples_of({glass_sample(TouchSampleAction::up, 1U, 0.5, 0.5)}),
                                        start + 50U * millisecond));
    // The touch display moves to the left of the main one.
    displays[1] = TouchDisplayFrame{-1280.0, 100.0, 1280.0, 800.0};
    const std::uint64_t later = 5'000U * millisecond;
    const TouchMappedSamples held =
        map_touch_samples(mapping, samples_of({glass_sample(TouchSampleAction::down, 2U, 0.25, 0.25)}), later);
    require(held.count == 0U, "the next primary waits for its echo, though a transform is known");
    released =
        touch_mapping_echo(mapping, Point{-960.0, 300.0}, displays, TouchDesktopAxis::y_down, later + millisecond);
    require(released.count == 1U && point_near(released.samples[0].desktop, -960.0, 300.0),
            "it lands where the display now is, not where it was");
    const TouchMappedSamples second = map_touch_samples(
        mapping, samples_of({glass_sample(TouchSampleAction::down, 3U, 0.75, 0.75)}), later + 10U * millisecond);
    require(second.count == 1U && second.samples[0].placed && point_near(second.samples[0].desktop, -320.0, 700.0),
            "and another finger is mapped through the refreshed transform");
}

// The first contact waits for its echo, within the bound.
void test_the_first_contact_waits_for_its_echo() {
    const std::uint64_t start = 2'000U * millisecond;
    {
        TouchDeviceMapping mapping{};
        const TouchMappedSamples first =
            map_touch_samples(mapping, samples_of({glass_sample(TouchSampleAction::down, 1U, 0.5, 0.5)}), start);
        require(first.count == 0U, "a first contact is held");
        const std::optional<std::uint64_t> deadline = touch_mapping_deadline(mapping);
        require(deadline.has_value() && *deadline == start + touch_echo_wait_nanoseconds,
                "for at most the wait bound");
        require(touch_echo_wait_nanoseconds <= 20U * millisecond, "the bound is a few milliseconds");
        const TouchMappedSamples with_it = map_touch_samples(
            mapping, samples_of({glass_sample(TouchSampleAction::down, 2U, 0.75, 0.5)}), start + 5U * millisecond);
        require(with_it.count == 0U, "a finger landing with it waits too");
        require(touch_mapping_wait_elapsed(mapping, start + 8U * millisecond).count == 0U,
                "nothing is released before the bound");
        const TouchMappedSamples released =
            touch_mapping_echo(mapping, Point{640.0, 400.0}, panel_display, TouchDesktopAxis::y_down,
                               start + 8U * millisecond);
        require(released.count == 2U && released.samples[0].placed && released.samples[1].placed,
                "the echo releases both, placed");
        require(point_near(released.samples[1].desktop, 960.0, 400.0), "the second through the transform");
        require(released.samples[0].nanoseconds == start && released.samples[1].nanoseconds == start + 5U * millisecond,
                "each at its own report's time");
        require(!touch_mapping_deadline(mapping).has_value(), "and nothing waits any more");
    }
    {
        // No echo (the contact landed outside this program's windows) and
        // no transform yet: released at the bound, not placed.
        TouchDeviceMapping mapping{};
        static_cast<void>(
            map_touch_samples(mapping, samples_of({glass_sample(TouchSampleAction::down, 1U, 0.5, 0.5)}), start));
        require(touch_mapping_wait_elapsed(mapping, start + touch_echo_wait_nanoseconds - 1U).count == 0U,
                "held to the bound");
        const TouchMappedSamples timed_out = touch_mapping_wait_elapsed(mapping, start + touch_echo_wait_nanoseconds);
        require(timed_out.count == 1U && !timed_out.samples[0].placed, "then released, unplaced, with no transform");
        TouchRoutes routes{};
        require(route_touch_sample(routes, timed_out.samples[0].sample, 0U) == 0U, "so it lands on nothing");
        const TouchMappedSamples moved = map_touch_samples(
            mapping, samples_of({glass_sample(TouchSampleAction::update, 1U, 0.6, 0.5)}), start + 20U * millisecond);
        require(moved.count == 1U && route_touch_sample(routes, moved.samples[0].sample, panel_surface) == 0U,
                "and stays refused to its lift");
        // Its late echo still teaches the next contact.
        static_cast<void>(touch_mapping_echo(mapping, Point{640.0, 400.0}, panel_display, TouchDesktopAxis::y_down,
                                             start + 25U * millisecond));
        require(mapping.learning.transform.known, "a late echo still teaches the transform");
    }
    {
        // No echo, a transform known: released at the bound by it.
        TouchDeviceMapping mapping{};
        learn_touch_glass(mapping.learning, glass_pair(0.5, 0.5, 640.0, 400.0), panel_display,
                          TouchDesktopAxis::y_down);
        static_cast<void>(
            map_touch_samples(mapping, samples_of({glass_sample(TouchSampleAction::down, 1U, 0.25, 0.5)}), start));
        const TouchMappedSamples timed_out = touch_mapping_wait_elapsed(mapping, start + touch_echo_wait_nanoseconds);
        require(timed_out.count == 1U && timed_out.samples[0].placed &&
                    point_near(timed_out.samples[0].desktop, 320.0, 400.0),
                "by the device's last transform");
    }
    {
        // A press with no primary, or long after one, teaches nothing.
        TouchDeviceMapping mapping{};
        static_cast<void>(touch_mapping_echo(mapping, Point{640.0, 400.0}, panel_display, TouchDesktopAxis::y_down, start));
        require(!mapping.learning.transform.known, "a mouse press with no touch is no pair");
        static_cast<void>(map_touch_samples(mapping,
                                            samples_of({glass_sample(TouchSampleAction::down, 1U, 0.5, 0.5),
                                                        glass_sample(TouchSampleAction::up, 1U, 0.5, 0.5)}),
                                            start));
        static_cast<void>(touch_mapping_wait_elapsed(mapping, start + touch_echo_wait_nanoseconds));
        static_cast<void>(touch_mapping_echo(mapping, Point{10.0, 10.0}, panel_display, TouchDesktopAxis::y_down,
                                             start + touch_mouse_echo_nanoseconds + 50U * millisecond));
        require(!mapping.learning.transform.known, "nor is a press long after the contact lifted");
    }
}

// A press before the report it echoes: held for the bound, then an echo
// if a primary lands, the mouse's if none does. Either order places the
// contact the same.
void test_a_press_waits_for_its_report() {
    const std::uint64_t start = 3'000U * millisecond;
    const TouchDigitizerSamples landing = samples_of({glass_sample(TouchSampleAction::down, 1U, 0.25, 0.5)});
    TouchDeviceMapping report_first{};
    static_cast<void>(map_touch_samples(report_first, landing, start));
    const TouchMappedSamples by_echo = touch_mapping_echo(report_first, Point{320.0, 400.0}, panel_display,
                                                          TouchDesktopAxis::y_down, start + 5U * millisecond);
    TouchPressWait press{};
    TouchDeviceMapping press_first{};
    hold_touch_press(press, Point{320.0, 400.0}, start);
    const std::optional<std::uint64_t> deadline = touch_press_deadline(press);
    require(deadline.has_value() && *deadline == start + touch_echo_wait_nanoseconds, "a press waits the same bound");
    static_cast<void>(map_touch_samples(press_first, landing, start + 5U * millisecond));
    const std::optional<Point> claimed = claim_touch_press(press, start + 5U * millisecond);
    require(claimed.has_value() && press_first.waiting, "a primary landing within it claims the press as its echo");
    const TouchMappedSamples by_press = touch_mapping_echo(press_first, *claimed, panel_display,
                                                           TouchDesktopAxis::y_down, start + 5U * millisecond);
    require(by_echo.count == 1U && by_press.count == 1U && by_press.samples[0].placed &&
                point_near(by_press.samples[0].desktop, by_echo.samples[0].desktop.x, by_echo.samples[0].desktop.y),
            "and the contact is placed as when the report came first");
    require(!touch_press_deadline(press).has_value(), "the claimed press waits no more");

    TouchPressWait mouse{};
    hold_touch_press(mouse, Point{100.0, 100.0}, start);
    require(!touch_press_elapsed(mouse, start + touch_echo_wait_nanoseconds - 1U), "held to the bound");
    require(touch_press_elapsed(mouse, start + touch_echo_wait_nanoseconds) && !mouse.pending,
            "then, with no report, it is the mouse's");
    TouchPressWait stale{};
    hold_touch_press(stale, Point{100.0, 100.0}, start);
    require(!claim_touch_press(stale, start + touch_echo_wait_nanoseconds + 1U).has_value(),
            "a report after the bound does not claim the press");
}

// Only a press a device could have made is held: inside its mapped glass
// once it has one, or while it is active before; a press on another
// display, or with the device idle, goes through at once.
void test_only_possible_echoes_are_held() {
    const std::uint64_t start = 10'000U * millisecond;
    const std::array<TouchDisplayFrame, 2> displays{{{0.0, 0.0, 1920.0, 1080.0}, {1920.0, 0.0, 1280.0, 800.0}}};
    TouchDeviceMapping mapped{};
    learn_touch_glass(mapped.learning, glass_pair(0.5, 0.5, 2560.0, 400.0), displays, TouchDesktopAxis::y_down);
    require(touch_press_may_echo(mapped, Point{2000.0, 700.0}, start), "a press on the device's glass may be its echo");
    require(!touch_press_may_echo(mapped, Point{900.0, 500.0}, start) &&
                !touch_press_may_echo(mapped, Point{1880.0, 10.0}, start),
            "a press on another display is never held");
    // A rotated glass: the area is the transform's, not the display's
    // rectangle on its axes.
    TouchGlassLearning rotated{};
    const std::array<TouchDisplayFrame, 1> tall{{{0.0, 0.0, 800.0, 1280.0}}};
    for (const std::pair<double, double>& place :
         std::array<std::pair<double, double>, 3>{{{0.1, 0.1}, {0.9, 0.2}, {0.3, 0.8}}}) {
        learn_touch_glass(rotated, glass_pair(place.first, place.second, 800.0 - 800.0 * place.second, 1280.0 * place.first),
                          tall, TouchDesktopAxis::y_down);
    }
    TouchDeviceMapping turned{};
    turned.learning = rotated;
    require(touch_press_may_echo(turned, Point{100.0, 1200.0}, start) &&
                !touch_press_may_echo(turned, Point{900.0, 100.0}, start),
            "a rotated glass holds presses on itself only");

    TouchDeviceMapping idle{};
    require(!touch_press_may_echo(idle, Point{100.0, 100.0}, start), "a device that never reported holds nothing");
    note_touch_report(idle, start);
    require(touch_press_may_echo(idle, Point{100.0, 100.0}, start + 500U * millisecond),
            "with no mapping yet, a device active in the last second holds a press anywhere");
    require(!touch_press_may_echo(idle, Point{100.0, 100.0}, start + touch_device_active_nanoseconds + 1U),
            "an idle device holds nothing");
    TouchDeviceMapping reporting{};
    static_cast<void>(map_touch_samples(reporting, TouchDigitizerSamples{}, start));
    require(reporting.reported && reporting.last_report_nanoseconds == start,
            "every report counts as activity, samples or not");
}

// Echoes: consumed while the primary waits or touches, and near where it
// lifted just after; the mouse otherwise.
void test_mouse_echoes() {
    const std::uint64_t start = 5'000U * millisecond;
    TouchDeviceMapping mapping{};
    require(!touch_mapping_echoes_mouse(mapping, Point{100.0, 100.0}, start), "with no contact, the mouse is the mouse");
    static_cast<void>(
        map_touch_samples(mapping, samples_of({glass_sample(TouchSampleAction::down, 1U, 0.25, 0.25)}), start));
    require(touch_mapping_echoes_mouse(mapping, Point{900.0, 700.0}, start + millisecond),
            "while the primary waits, a pointer event anywhere is its echo");
    static_cast<void>(touch_mapping_echo(mapping, Point{320.0, 200.0}, panel_display, TouchDesktopAxis::y_down,
                                         start + millisecond));
    require(touch_mapping_echoes_mouse(mapping, Point{500.0, 500.0}, start + 2'000U * millisecond),
            "and while it touches, however long it has been held");
    static_cast<void>(map_touch_samples(mapping, samples_of({glass_sample(TouchSampleAction::up, 1U, 0.25, 0.25)}),
                                        start + 3'000U * millisecond));
    const std::uint64_t lifted = start + 3'000U * millisecond;
    require(touch_mapping_echoes_mouse(mapping, Point{325.0, 196.0}, lifted + touch_mouse_echo_nanoseconds),
            "near where it lifted, just after the lift");
    require(!touch_mapping_echoes_mouse(mapping, Point{400.0, 200.0}, lifted + millisecond),
            "but not far from it");
    require(!touch_mapping_echoes_mouse(mapping, Point{320.0, 200.0}, lifted + touch_mouse_echo_nanoseconds + 1U),
            "nor after the echo time");

    // A hovering pen: moves where its reports put it are its echoes.
    TouchDigitizerSample hovering = glass_sample(TouchSampleAction::update, 9U, 0.5, 0.5);
    hovering.kind = TouchContactKind::pen;
    hovering.in_contact = false;
    TouchDeviceMapping unknown{};
    static_cast<void>(map_touch_samples(unknown, samples_of({hovering}), start));
    require(touch_mapping_echoes_mouse(unknown, Point{1000.0, 10.0}, start + millisecond),
            "while a hovering pen's place is unknown, a move is taken as its echo");
    TouchDeviceMapping known{};
    learn_touch_glass(known.learning, glass_pair(0.5, 0.5, 640.0, 400.0), panel_display, TouchDesktopAxis::y_down);
    static_cast<void>(map_touch_samples(known, samples_of({hovering}), start));
    require(touch_mapping_echoes_mouse(known, Point{646.0, 395.0}, start + 10U * millisecond),
            "a move where the hovering pen is, is its echo");
    require(!touch_mapping_echoes_mouse(known, Point{900.0, 400.0}, start + 10U * millisecond),
            "a move elsewhere is the mouse's");
    require(!touch_mapping_echoes_mouse(known, Point{640.0, 400.0}, start + touch_mouse_echo_nanoseconds + 1U),
            "and so is one after the pen's reports stopped");
}

} // namespace

int main() {
    try {
        test_one_sequence_every_form();
        test_pen_sequences();
        test_the_panel_follows_the_touch_rulings();
        test_descriptors_are_read();
        test_identities_are_never_reused();
        test_scans_find_lost_contacts();
        test_contacts_stay_with_their_surface();
        test_one_source_feeds_every_window();
        test_the_glass_is_learned_from_echoes();
        test_the_glass_fits_rotation_and_mirroring();
        test_a_rearranged_display_is_followed();
        test_the_first_contact_waits_for_its_echo();
        test_a_press_waits_for_its_report();
        test_only_possible_echoes_are_held();
        test_mouse_echoes();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "touch sources tests passed\n";
    return EXIT_SUCCESS;
}
