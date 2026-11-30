// expect: reject reads 'char16_t' objects as 'unsigned short' in place, which the aliasing rule forbids
// The cast pass: UTF-16 units read as unsigned short by subscripting the
// cast's result at once.

namespace cast_case {

unsigned short second_unit(const char16_t* units) {
    return reinterpret_cast<const unsigned short*>(units)[1];
}

} // namespace cast_case
