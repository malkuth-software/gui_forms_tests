// expect: accept
// The cast pass admits: any object read as char or unsigned char; UTF-8
// units read as char; a reinterpreted pointer kept in a variable but never
// read through it, or handed to memcpy (bytes only; the smell triggers in
// gui_forms tools/cast_smells.py see the rest); const removed without a
// write.

#include <cstring>

namespace cast_case {

unsigned sum_bytes(const int& value) {
    const unsigned char* const bytes = reinterpret_cast<const unsigned char*>(&value);
    unsigned sum = 0U;
    for (unsigned index = 0U; index < sizeof(value); ++index) sum += bytes[index];
    return sum;
}

char first_char(const char8_t* text) {
    return *reinterpret_cast<const char*>(text);
}

bool kept(const char16_t* units) {
    const unsigned short* const shorts = reinterpret_cast<const unsigned short*>(units);
    return shorts != nullptr;
}

void copy_units(unsigned short* out, const char16_t* units, const unsigned count) {
    std::memcpy(out, reinterpret_cast<const unsigned short*>(units), count * sizeof(unsigned short));
}

int read_through(const int* value) {
    int* const writable = const_cast<int*>(value);
    return *writable;
}

} // namespace cast_case
