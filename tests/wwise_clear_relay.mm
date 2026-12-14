#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <sys/mman.h>
#include <unistd.h>
#include <libkern/OSCacheControl.h>

static void ULog(const char*, ...) {}
#include "../UFRNativeTrace.hpp"

static void check(bool ok, const char* reason) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", reason); std::exit(1); }
}
using Clear = int (*)();
static void* originalAddress = nullptr;
static unsigned replacementCalls = 0;
static int replacement() {
    ++replacementCalls;
    return 100 + reinterpret_cast<Clear>(originalAddress)();
}
static uintptr_t literal(const uint32_t* words, size_t index) {
    uintptr_t address = 0;
    std::memcpy(&address, words + index, sizeof(address));
    return address;
}
static constexpr uint32_t prologue[] = {
    0xa9bf7bfd, 0x910003fd, 0x9403f9cc, 0x34000060, 0xa8c17bfd, 0x1400000b,
    0x52800040, 0xa8c17bfd, 0xd65f03c0,
};

static void buildTests() {
    const uintptr_t source = 0x123456780000ULL;
    uint32_t relocated[16]{};
    check(ufr_build_wwise_clear_trampoline(prologue, source, relocated), "exact inspected ClearBanks window builds");
    check(relocated[0] == 0xa9bf7bfd && relocated[1] == 0x910003fd &&
          relocated[2] == 0x58000070 && relocated[3] == 0xd63f0200 && relocated[4] == 0x14000003,
          "trampoline preserves frame prologue and uses BLR with a branch over its target literal");
    check(literal(relocated, 5) == source + 8 + 0xfe730 && literal(relocated, 10) == source + 24 &&
          literal(relocated, 14) == source + 16, "all three absolute literals retain complete 64-bit original addresses");
    check(relocated[7] == 0x350000a0 && relocated[8] == 0x58000050 && relocated[9] == 0xd61f0200 &&
          relocated[12] == 0x58000050 && relocated[13] == 0xd61f0200,
          "CBZ lowers to short inverted CBNZ and two independent absolute continuations");
    check(!ufr_relocatable_window_instruction(0x9403f9cc) && !ufr_relocatable_window_instruction(0x34000060),
          "dedicated relay does not broaden the generic BL/CBZ whitelist");
    for (size_t i = 0; i < 6; ++i) {
        uint32_t wrong[6]; std::memcpy(wrong, prologue, sizeof(wrong));
        wrong[i] = i == 5 ? 0x9400000b : wrong[i] ^ 1;
        uint32_t output[16]; std::fill(std::begin(output), std::end(output), 0xa5a5a5a5);
        check(!ufr_build_wwise_clear_trampoline(wrong, source, output), "each mismatched inspected word rejects before relocation");
        check(std::all_of(std::begin(output), std::end(output), [](uint32_t word) { return word == 0xa5a5a5a5; }),
              "rejected relocation leaves its output buffer unchanged");
    }
    uint32_t anotherTail[6]; std::memcpy(anotherTail, prologue, sizeof(anotherTail)); anotherTail[5] = 0x14012345;
    check(ufr_build_wwise_clear_trampoline(anotherTail, source, relocated),
          "tail B must be a branch but its immediate is not guessed or hardcoded");
    check(!ufr_build_wwise_clear_trampoline(nullptr, source, relocated) &&
          !ufr_build_wwise_clear_trampoline(prologue, source + 1, relocated), "invalid builder arguments reject");
}

static void rejectionTests() {
    mach_vm_address_t page = 0;
    check(mach_vm_allocate(mach_task_self(), &page, getpagesize(), VM_FLAGS_ANYWHERE) == KERN_SUCCESS,
          "allocate rejection fixtures");
    auto* code = reinterpret_cast<uint32_t*>(page);
    for (unsigned i = 0; i < 6; ++i) {
        std::memcpy(code + i * 8, prologue, 24);
        code[i * 8 + i] = i == 5 ? 0x9400000b : code[i * 8 + i] ^ 1;
    }
    std::memcpy(code + 64, prologue, 24);
    void* rejected = nullptr;
    check(!ufr_trace_entry_wwise_clear(code + 64, reinterpret_cast<void*>(replacement), &rejected) && !rejected,
          "nonexecutable candidate cannot install a relay");
    sys_icache_invalidate(reinterpret_cast<void*>(page), getpagesize());
    check(!mprotect(reinterpret_cast<void*>(page), getpagesize(), PROT_READ | PROT_EXEC), "make rejection fixtures executable");
    for (unsigned i = 0; i < 6; ++i) {
        uint32_t saved[6]; std::memcpy(saved, code + i * 8, sizeof(saved));
        check(!ufr_trace_entry_wwise_clear(code + i * 8, reinterpret_cast<void*>(replacement), &rejected) && !rejected,
              "mismatched native wrapper cannot publish a trampoline");
        check(!std::memcmp(saved, code + i * 8, sizeof(saved)), "rejected wrapper remains completely untouched");
    }
    check(!ufr_trace_entry_wwise_clear(nullptr, reinterpret_cast<void*>(replacement), &rejected) &&
          !ufr_trace_entry_wwise_clear(code + 64, nullptr, &rejected) &&
          !ufr_trace_entry_wwise_clear(code + 64, reinterpret_cast<void*>(replacement), nullptr), "invalid relay pointers reject");
    check(mach_vm_deallocate(mach_task_self(), page, getpagesize()) == KERN_SUCCESS, "release rejection fixtures");
}

struct FixtureState {
    uint32_t initialized = 0;
    uint32_t initializerCalls = 0;
    uint32_t clearCalls = 0;
};

static void executionTests() {
    FixtureState state;
    const size_t initializerOffset = 8 + 0xfe730;
    const size_t pageSize = size_t(getpagesize());
    const size_t fixtureSize = (initializerOffset + 64 + pageSize - 1) & ~(pageSize - 1);
    mach_vm_address_t allocation = 0;
    check(mach_vm_allocate(mach_task_self(), &allocation, fixtureSize, VM_FLAGS_ANYWHERE) == KERN_SUCCESS,
          "allocate exact-BL-distance executable fixture");
    auto* entry = reinterpret_cast<uint32_t*>(allocation);
    std::memcpy(entry, prologue, sizeof(prologue));
    check(ufr_arm64_branch(allocation + 20, allocation + 64, &entry[5]), "encode fixture's independent success tail branch");
    // Initializer preserves normal AAPCS64 callee registers. Its returned flag
    // and call counter are loaded through a full 64-bit address literal.
    const uint32_t initializer[] = {
        0x58000110, // ldr x16, #32
        0xb9400211, // ldr w17, [x16]
        0xb9400600, // ldr w0, [x16,#4]
        0x11000400, // add w0,w0,#1
        0xb9000600, // str w0,[x16,#4]
        0x2a1103e0, // mov w0,w17
        0xd65f03c0, 0xd503201f,
        0, 0,
    };
    const uint32_t success[] = {
        0x580000d0, // ldr x16, #24
        0xb9400a11, // ldr w17,[x16,#8]
        0x11000631, // add w17,w17,#1
        0xb9000a11, // str w17,[x16,#8]
        0x528004a0, // mov w0,#37
        0xd65f03c0,
        0, 0,
    };
    auto* initializeCode = reinterpret_cast<uint32_t*>(allocation + initializerOffset);
    auto* successCode = reinterpret_cast<uint32_t*>(allocation + 64);
    std::memcpy(initializeCode, initializer, sizeof(initializer));
    std::memcpy(successCode, success, sizeof(success));
    const uintptr_t stateAddress = reinterpret_cast<uintptr_t>(&state);
    std::memcpy(initializeCode + 8, &stateAddress, sizeof(stateAddress));
    std::memcpy(successCode + 6, &stateAddress, sizeof(stateAddress));
    uint32_t untouchedTail[5]; std::memcpy(untouchedTail, entry + 4, sizeof(untouchedTail));
    sys_icache_invalidate(reinterpret_cast<void*>(allocation), fixtureSize);
    check(!mprotect(reinterpret_cast<void*>(allocation), fixtureSize, PROT_READ | PROT_EXEC), "make execution fixture RX");
    const auto clear = reinterpret_cast<Clear>(entry);
    check(clear() == 2 && state.initializerCalls == 1 && state.clearCalls == 0,
          "unhooked exact wrapper returns2 after one failed initializer call");
    state.initialized = 1;
    check(clear() == 37 && state.initializerCalls == 2 && state.clearCalls == 1,
          "unhooked exact wrapper restores its frame and tail-calls clear after initialization");
    check(ufr_trace_entry_wwise_clear(entry, reinterpret_cast<void*>(replacement), &originalAddress) && originalAddress,
          "dedicated ClearBanks absolute relay installs");
    check(!std::memcmp(entry + 4, untouchedTail, sizeof(untouchedTail)), "16-byte entry patch preserves original LDP and every tail instruction");
    check(entry[0] == 0x58000050 && entry[1] == 0xd61f0200 &&
          literal(entry, 2) == reinterpret_cast<uintptr_t>(replacement), "entry patch holds exact full replacement address");
    const auto* trampoline = reinterpret_cast<const uint32_t*>(originalAddress);
    check(literal(trampoline, 5) == allocation + initializerOffset && literal(trampoline, 10) == allocation + 24 &&
          literal(trampoline, 14) == allocation + 16, "installed executable trampoline targets all three original addresses exactly");
    state.initialized = 0;
    check(clear() == 102 && replacementCalls == 1 && state.initializerCalls == 3 && state.clearCalls == 1,
          "replacement invokes original trampoline once and retains initialization-failure behavior");
    state.initialized = 1;
    check(clear() == 137 && replacementCalls == 2 && state.initializerCalls == 4 && state.clearCalls == 2,
          "replacement invokes original BL once, resumes LDP and retains success tail semantics");
    const auto original = reinterpret_cast<Clear>(originalAddress);
    state.initialized = 0;
    check(original() == 2 && replacementCalls == 2 && state.initializerCalls == 5 && state.clearCalls == 2,
          "direct original trampoline preserves false path and caller return address");
    state.initialized = 1;
    check(original() == 37 && replacementCalls == 2 && state.initializerCalls == 6 && state.clearCalls == 3,
          "direct original trampoline preserves true path and caller return address");
    void* savedOriginal = originalAddress;
    check(ufr_trace_entry_wwise_clear(entry, reinterpret_cast<void*>(replacement), &originalAddress) && originalAddress == savedOriginal,
          "repeated installation retains the first published original trampoline");
    check(mach_vm_deallocate(mach_task_self(), reinterpret_cast<mach_vm_address_t>(originalAddress), getpagesize()) == KERN_SUCCESS,
          "release isolated fixture trampoline after all calls finish");
    originalAddress = nullptr;
    check(mach_vm_deallocate(mach_task_self(), allocation, fixtureSize) == KERN_SUCCESS, "release execution fixture");
}

int main() {
    buildTests();
    rejectionTests();
    executionTests();
    std::puts("PASS: exact Wwise ClearBanks relay, executed ARM64 BL/CBZ true/false paths, replacement/original calls, literals and rejection guards");
}
