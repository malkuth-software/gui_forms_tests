// The drawing C API's entry boundary (src/abi/drawing_c_api.cpp, ApiGate):
// every slot of gd_api_v0 runs its whole entry behind translate, so a C++
// exception thrown anywhere under an entry, including work the entry does
// before its own translate, comes back as the entry's gd_result and the
// thread's last error, and never unwinds into the C caller.
//
// The throw comes from a raster service this program installs
// (raster_service_install; drawing_raster_service.h): bitmap_decode_png calls
// the service's decode_png directly, outside any translate of its own, so
// before the boundary its exception left the entry. measure_string's call
// sits under the entry's own translate and is checked as well. A standard
// exception gives its documented code (std::invalid_argument
// GD_ERROR_INVALID_ARGUMENT, std::bad_alloc GD_ERROR_OUT_OF_MEMORY, any
// other std::exception GD_ERROR_INTERNAL); a non-standard one gives
// GD_ERROR_INTERNAL (translate's catch (...)). The process keeps running.

#include "gui_forms/drawing_c_api.h"
#include "drawing_raster_service.h"

#include <cstdint>
#include <iostream>
#include <new>
#include <stdexcept>
#include <string_view>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

enum class Throw : std::uint8_t {
    invalid_argument,
    bad_alloc,
    runtime_error,
    non_standard,
};

// The kind the service throws next (one test thread).
Throw next_throw = Throw::invalid_argument;

// Thrown for Throw::non_standard: derives from nothing.
struct NonStandard final {
    int code{};
};

[[noreturn]] void raise_next() {
    switch (next_throw) {
    case Throw::invalid_argument:
        throw std::invalid_argument("boundary test: invalid argument");
    case Throw::bad_alloc:
        throw std::bad_alloc();
    case Throw::runtime_error:
        throw std::runtime_error("boundary test: runtime error");
    case Throw::non_standard:
        throw NonStandard{7};
    }
    throw NonStandard{0};
}

gd_result throwing_execute(const void* recorder, void* bitmap, std::uint64_t first_command,
                           std::uint64_t* commands_executed) {
    static_cast<void>(recorder);
    static_cast<void>(bitmap);
    static_cast<void>(first_command);
    static_cast<void>(commands_executed);
    raise_next();
}

gd_result throwing_encode_png(const void* bitmap, void* buffer, std::uint64_t capacity,
                              std::uint64_t* required_size) {
    static_cast<void>(bitmap);
    static_cast<void>(buffer);
    static_cast<void>(capacity);
    static_cast<void>(required_size);
    raise_next();
}

gd_result throwing_decode_png(const void* data, std::uint64_t size, void** bitmap) {
    static_cast<void>(data);
    static_cast<void>(size);
    static_cast<void>(bitmap);
    raise_next();
}

gd_result throwing_measure_string(const void* font, const void* format, gd_string_view text,
                                  double layout_width, gd_size* measured) {
    static_cast<void>(font);
    static_cast<void>(format);
    static_cast<void>(text);
    static_cast<void>(layout_width);
    static_cast<void>(measured);
    raise_next();
}

gd_result throwing_resolve_font(const void* font, gd_font_resolution* resolution) {
    static_cast<void>(font);
    static_cast<void>(resolution);
    raise_next();
}

struct Expectation final {
    Throw thrown{};
    gd_result code{};
    std::string_view message{};
};

// decode_png through the entry: the code, and the last error that names it.
void check_decode(const gd_api_v0& api, const Expectation& expected) {
    next_throw = expected.thrown;
    const std::uint8_t bytes[4] = {0x89U, 0x50U, 0x4EU, 0x47U};
    gd_handle decoded{};
    const gd_result result = api.bitmap_decode_png(bytes, sizeof(bytes), &decoded);
    require(result == expected.code, "bitmap_decode_png returns the exception's code");
    gd_error_view error{};
    require(api.last_error(&error) == GD_OK, "last_error reads after the caught exception");
    require(error.code == static_cast<std::uint32_t>(expected.code), "the last error carries the code");
    const std::string_view message(error.message.data, static_cast<std::size_t>(error.message.size));
    require(expected.message.empty() || message == expected.message, "the last error carries the exception's text");
    require(decoded.slot == 0U && decoded.generation == 0U, "no handle is handed out");
}

} // namespace

int main() {
    try {
        gd_api_v0 api{};
        api.struct_size = sizeof(api);
        require(gd_get_api_v0(GD_ABI_VERSION_1_1, &api) == GD_OK, "the drawing table loads");

        gd_raster_service_v0 service{};
        service.struct_size = sizeof(service);
        service.abi_version = GD_ABI_VERSION_0_1;
        service.execute = &throwing_execute;
        service.encode_png = &throwing_encode_png;
        service.decode_png = &throwing_decode_png;
        service.measure_string = &throwing_measure_string;
        service.resolve_font = &throwing_resolve_font;
        require(api.raster_service_install(&service) == GD_OK, "the throwing raster service installs");

        check_decode(api, Expectation{Throw::invalid_argument, GD_ERROR_INVALID_ARGUMENT,
                                      "boundary test: invalid argument"});
        check_decode(api, Expectation{Throw::bad_alloc, GD_ERROR_OUT_OF_MEMORY, {}});
        check_decode(api, Expectation{Throw::runtime_error, GD_ERROR_INTERNAL, "boundary test: runtime error"});
        check_decode(api, Expectation{Throw::non_standard, GD_ERROR_INTERNAL,
                                      "GUI.Drawing ABI caught a non-standard exception"});

        // measure_string: the service is called under the entry's own
        // translate, after the font handle is checked.
        gd_handle font{};
        const gd_string_view family{"Lucida Grande", 13U};
        require(api.font_create(family, 12.0, 0U, GD_FONT_UNIT_POINT, 1U, &font) == GD_OK, "a font is created");
        next_throw = Throw::non_standard;
        gd_size measured{};
        const gd_string_view text{"text", 4U};
        const gd_handle no_format{};
        require(api.measure_string(text, font, no_format, 100.0, &measured) == GD_ERROR_INTERNAL,
                "measure_string returns GD_ERROR_INTERNAL for a non-standard exception");
        next_throw = Throw::invalid_argument;
        require(api.measure_string(text, font, no_format, 100.0, &measured) == GD_ERROR_INVALID_ARGUMENT,
                "measure_string returns the standard exception's code");
        require(api.release(font) == GD_OK, "the font is released");
    } catch (const std::exception& error) {
        std::cerr << "drawing entry boundary test failed: " << error.what() << '\n';
        return 1;
    } catch (const NonStandard&) {
        std::cerr << "drawing entry boundary test failed: a non-standard exception left an entry\n";
        return 1;
    }
    std::cout << "drawing entry boundary tests passed\n";
    return 0;
}
