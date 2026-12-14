#include "../tools/UFRGameFGRenderTailPolicy.hpp"
#include <cassert>
#include <cstring>

namespace Tail = UFRGameFGRenderTailPolicy;

int main() {
    constexpr uintptr_t base = 0x100000000;
    const auto check = [&](uintptr_t entryOffset, uintptr_t targetOffset, uint32_t insn,
                           size_t textSize, bool wrongTail, Tail::Result expected) {
        const uintptr_t entry = base + entryOffset;
        const uintptr_t wanted = base + targetOffset;
        uint32_t tail[] = {0xf9400806u, 0xf9400000u, 0xd61f00c0u};
        if (wrongTail) tail[2] ^= 1;
        unsigned reads = 0;
        auto reader = [&](uintptr_t address, void* destination, size_t length) {
            ++reads;
            assert(address >= base && address - base <= textSize);
            assert(length <= textSize - (address - base));
            if (address == entry && length == sizeof(insn)) {
                std::memcpy(destination, &insn, length);
                return true;
            }
            if (address == wanted && length == sizeof(tail)) {
                std::memcpy(destination, tail, length);
                return true;
            }
            return false;
        };
        uintptr_t actual = 1;
        assert(Tail::resolve(base, textSize, entry, reader, actual) == expected);
        assert(actual == (expected == Tail::Result::Matched ? wanted : 0));
        if (expected == Tail::Result::EntryOutsideText) assert(reads == 0);
        if (expected == Tail::Result::TargetOutsideText || expected == Tail::Result::NotBranch)
            assert(reads == 1);
    };
    check(0x117d3418, 0x126ae344, 0x143b6bcb, 0x13000000, false, Tail::Result::Matched);
    check(0xfb48fb0, 0x10a359ec, 0x143bb28f, 0x11000000, false, Tail::Result::Matched);
    check(0x240, 0x200, 0x17fffff0, 0x1000, false, Tail::Result::Matched);
    check(0x100, 0x200, 0x94000040, 0x1000, false, Tail::Result::NotBranch);
    check(0x100, 0x200, 0x14000040, 0x208, false, Tail::Result::TargetOutsideText);
    check(0x10, 0, 0x17fffff0, 0x1000, false, Tail::Result::TargetOutsideText);
    check(0x100, 0x200, 0x14000040, 0x100, false, Tail::Result::EntryOutsideText);
    check(0x101, 0x200, 0x14000040, 0x1000, false, Tail::Result::EntryOutsideText);
    check(0x100, 0x200, 0x14000040, 0x1000, true, Tail::Result::TailMismatch);

    uintptr_t target = 0;
    const auto unreadable = [](uintptr_t, void*, size_t) { return false; };
    assert(Tail::resolve(base, 0x1000, base + 0x100, unreadable, target) == Tail::Result::Unreadable);
    assert(Tail::resolve(UINTPTR_MAX - 3, 8, UINTPTR_MAX - 3, unreadable, target) ==
           Tail::Result::EntryOutsideText);
}
