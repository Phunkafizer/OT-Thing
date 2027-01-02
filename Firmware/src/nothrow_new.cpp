#include <cstdlib>
#include <new>

// The toolchain's nothrow new throws and catches internally. With an exhausted
// heap, allocating that exception fails and aborts instead of returning nullptr.
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    return std::malloc(size ? size : 1);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    return std::malloc(size ? size : 1);
}
