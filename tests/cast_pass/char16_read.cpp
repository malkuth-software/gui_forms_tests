// expect: reject reads 'char16_t' objects as 'unsigned short' in place, which the aliasing rule forbids
// The cast pass (gui_forms tools/localizable_plugin/cast_pass.hpp, STXC
// G3): UTF-16 units read in place as unsigned short, through a local
// variable the cast initialises.

namespace cast_case {

unsigned short first_unit(const char16_t* units) {
    const unsigned short* const shorts = reinterpret_cast<const unsigned short*>(units);
    return shorts[0];
}

} // namespace cast_case
