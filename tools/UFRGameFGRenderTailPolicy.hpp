#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace UFRGameFGRenderTailPolicy {
enum class Result { Matched, EntryOutsideText, NotBranch, TargetOutsideText, Unreadable, TailMismatch };

inline bool contains(uintptr_t start, size_t size, uintptr_t address, size_t bytes) {
    return size <= UINTPTR_MAX - start && address >= start && (address & 3) == 0 &&
        address - start <= size && bytes <= size - (address - start);
}

// Reader is called only on complete, aligned instruction ranges in __TEXT.
template<class Reader>
Result resolve(uintptr_t start, size_t size, uintptr_t entry, Reader read, uintptr_t& target) {
    target = 0;
    uint32_t instruction = 0;
    if (!contains(start, size, entry, sizeof(instruction))) return Result::EntryOutsideText;
    if (!read(entry, &instruction, sizeof(instruction))) return Result::Unreadable;
    if ((instruction & 0xFC000000u) != 0x14000000u) return Result::NotBranch;

    const uint32_t imm26 = instruction & 0x03FFFFFFu;
    const int64_t displacement = 4 * (int64_t(imm26) - ((imm26 & 0x02000000u) ? (1ll << 26) : 0));
    // Compute relative to the segment so signed displacements and pointer
    // arithmetic cannot wrap, including a backwards branch outside __TEXT.
    const uintptr_t offset = entry - start;
    if ((displacement < 0 && uint64_t(-displacement) > offset) ||
        (displacement >= 0 && uint64_t(displacement) > size - offset))
        return Result::TargetOutsideText;
    const uintptr_t address = displacement < 0 ? entry - uint64_t(-displacement) : entry + uint64_t(displacement);
    constexpr uint32_t expected[] = {0xf9400806u, 0xf9400000u, 0xd61f00c0u};
    uint32_t tail[3]{};
    if (!contains(start, size, address, sizeof(tail))) return Result::TargetOutsideText;
    if (!read(address, tail, sizeof(tail))) return Result::Unreadable;
    if (std::memcmp(tail, expected, sizeof(tail)) != 0) return Result::TailMismatch;
    target = address;
    return Result::Matched;
}
}
