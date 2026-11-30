// expect: reject removes const and the result is written through
// The cast pass: const removed from a reference and the member written at
// once.

namespace cast_case {

struct Counter final {
    int count;
};

void bump(const Counter& counter) {
    ++const_cast<Counter&>(counter).count;
}

} // namespace cast_case
