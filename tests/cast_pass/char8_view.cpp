// expect: reject reads 'char' objects as 'char8_t' in place, which the aliasing rule forbids
// The cast pass: a std::string's chars handed to the standard library as
// char8_t (the theme_files.cpp shape before STXC B5).

#include <string>
#include <string_view>

namespace cast_case {

std::u8string_view as_utf8(const std::string& text) {
    return std::u8string_view(reinterpret_cast<const char8_t*>(text.data()), text.size());
}

} // namespace cast_case
