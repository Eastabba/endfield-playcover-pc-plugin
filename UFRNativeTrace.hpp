// Mach VM patching and ARM64 trace primitives with restoration guarantees.
#pragma once

#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <mach/thread_status.h>
#include <atomic>
#include <mutex>
#include <vector>

// Patch only this process. Save every VM protection range before temporarily removing EXEC.
// Suspend other threads while writing so none executes code from the page during the RW window.
struct UFRRegion {
    mach_vm_address_t start;
    mach_vm_size_t size;
    vm_prot_t protection;
};

static bool ufr_regions(void* address, size_t bytes, std::vector<UFRRegion>& regions)
{
    if (!address || !bytes || (uintptr_t)address > UINTPTR_MAX - bytes) return false;
    const mach_vm_size_t page = (mach_vm_size_t)getpagesize();
    mach_vm_address_t cursor = (uintptr_t)address & ~(page - 1);
    mach_vm_address_t end = ((uintptr_t)address + bytes + page - 1) & ~(page - 1);
    while (cursor < end) {
        mach_vm_address_t base = cursor;
        mach_vm_size_t length = 0;
        vm_region_basic_info_data_64_t info = {};
        mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
        mach_port_t object = MACH_PORT_NULL;
        kern_return_t kr = mach_vm_region(mach_task_self(), &base, &length,
            VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &count, &object);
        if (object != MACH_PORT_NULL) mach_port_deallocate(mach_task_self(), object);
        if (kr != KERN_SUCCESS || base > cursor || length == 0 ||
            !(info.protection & VM_PROT_READ)) return false;
        mach_vm_address_t next = std::min(end, base + length);
        regions.push_back({cursor, next - cursor, info.protection});
        cursor = next;
    }
    return true;
}

static void ufr_release_patch_threads(thread_act_array_t threads, mach_msg_type_number_t count,
                                     const std::vector<bool>& suspended,
                                     decltype(&thread_resume) resumeThread,
                                     decltype(&mach_port_deallocate) releasePort)
{
    // Releasing a thread port can wait for kernel cleanup involving another
    // thread in this task. Do not enter that cleanup while any thread we
    // suspended is still stopped (observed during native Wwise hook install).
    for (mach_msg_type_number_t i = 0; i < count; ++i)
        if (suspended[i]) resumeThread(threads[i]);
    for (mach_msg_type_number_t i = 0; i < count; ++i)
        releasePort(mach_task_self(), threads[i]);
}

static bool ufr_write_memory(void* address, const void* data, size_t bytes, bool code)
{
    static std::mutex patchMutex;
    std::lock_guard<std::mutex> guard(patchMutex);
    std::vector<UFRRegion> regions;
    if (!ufr_regions(address, bytes, regions)) {
        ULog("[PATCH] unreadable range %p (%zu bytes)", address, bytes);
        return false;
    }
    std::vector<uint8_t> saved(bytes);
    memcpy(saved.data(), address, bytes);
    auto resumeThread = (decltype(&thread_resume))dlsym(RTLD_DEFAULT, "thread_resume");
    if (!resumeThread) return false;
    thread_act_array_t threads = nullptr;
    mach_msg_type_number_t threadCount = 0;
    thread_t current = mach_thread_self();
    std::vector<bool> suspended;
    bool ok = true;
    if (code) {
        // Resolve possible lazy symbol bindings before suspending other threads; do not allocate or log while suspended.
        sys_icache_invalidate(address, 0);
#if defined(__aarch64__) || defined(__arm64__)
        arm_thread_state64_t ownState = {};
        mach_msg_type_number_t ownStateCount = ARM_THREAD_STATE64_COUNT;
        thread_get_state(current, ARM_THREAD_STATE64, (thread_state_t)&ownState, &ownStateCount);
#endif
        for (const auto& region : regions)
            if (mprotect((void*)region.start, (size_t)region.size, region.protection) != 0) ok = false;
        if (ok) ok = task_threads(mach_task_self(), &threads, &threadCount) == KERN_SUCCESS;
        suspended.resize(threadCount, false);
        for (mach_msg_type_number_t i = 0; ok && i < threadCount; ++i) {
            if (threads[i] == current) continue;
            if (thread_suspend(threads[i]) != KERN_SUCCESS) { ok = false; break; }
            suspended[i] = true;
#if defined(__aarch64__) || defined(__arm64__)
            arm_thread_state64_t state = {};
            mach_msg_type_number_t stateCount = ARM_THREAD_STATE64_COUNT;
            if (thread_get_state(threads[i], ARM_THREAD_STATE64,
                    (thread_state_t)&state, &stateCount) != KERN_SUCCESS) {
                ok = false;
                break;
            }
            uintptr_t pc = (uintptr_t)arm_thread_state64_get_pc(state);
            // A multi-instruction replacement must not let a thread that entered the window execute the new ret directly.
            if (pc > (uintptr_t)address && pc < (uintptr_t)address + bytes) ok = false;
#endif
        }
    }
    size_t changed = 0;
    if (ok) {
        for (const auto& region : regions) {
            int protection = (region.protection | VM_PROT_READ | VM_PROT_WRITE) & ~VM_PROT_EXECUTE;
            if (mprotect((void*)region.start, (size_t)region.size, protection) != 0) {
                ok = false;
                break;
            }
            ++changed;
        }
    }
    bool written = ok;
    if (written) {
        if (bytes == sizeof(uint32_t) && ((uintptr_t)address & 3) == 0)
            __atomic_store_n((uint32_t*)address, *(const uint32_t*)data, __ATOMIC_RELEASE);
        else
            memcpy(address, data, bytes);
        if (code) sys_icache_invalidate(address, bytes);
    }
    // If protection restoration fails, restore the original bytes first, then restore permissions with Mach APIs.
    for (size_t i = 0; i < changed; ++i) {
        const auto& region = regions[i];
        if (mprotect((void*)region.start, (size_t)region.size, region.protection) != 0) {
            if (written) {
                for (size_t j = 0; j < changed; ++j) {
                    const auto& r = regions[j];
                    mach_vm_protect(mach_task_self(), r.start, r.size, false,
                        (r.protection | VM_PROT_READ | VM_PROT_WRITE) & ~VM_PROT_EXECUTE);
                }
                memcpy(address, saved.data(), bytes);
                if (code) sys_icache_invalidate(address, bytes);
                written = false;
            }
            ok = false;
            for (size_t j = 0; j < changed; ++j) {
                const auto& r = regions[j];
                if (mach_vm_protect(mach_task_self(), r.start, r.size, false,
                        r.protection) != KERN_SUCCESS) {
                    // Never continue on a code page that lost EXEC after restoration failed.
                    // All threads remain suspended, so callers must not treat this as a safe skip.
                    _exit(126);
                }
            }
            break;
        }
    }
    ufr_release_patch_threads(threads, threadCount, suspended, resumeThread, mach_port_deallocate);
    if (threads) vm_deallocate(mach_task_self(), (vm_address_t)threads,
                               threadCount * sizeof(thread_t));
    mach_port_deallocate(mach_task_self(), current);
    if (!ok) ULog("[PATCH] write refused/rolled back at %p; original protections restored", address);
    return ok;
}

static bool patch_code_bytes(void* address, const uint32_t* instructions, int count)
{
    if (!address || !instructions || count <= 0 || count > 16 || ((uintptr_t)address & 3)) return false;
    return ufr_write_memory(address, instructions, (size_t)count * 4, true);
}

// dyld invokes add-image callbacks while holding its image-management lock.
// This path is deliberately restricted to fixed-size stack buffers and Mach
// VM/POSIX memory operations. It does not call dlsym, dladdr, malloc-backed
// containers, Objective-C, logging, or the general tracer above.
[[maybe_unused]] static bool ufr_trace_entry_dyld_safe(void* target, void* replacement, void** original,
                                      const uint32_t expected[4])
{
#if !defined(__arm64__) || defined(__arm64e__)
    (void)target; (void)replacement; (void)original; (void)expected;
    return false;
#else
    if (!target || !replacement || !original || !expected || ((uintptr_t)target & 3) ||
        __atomic_load_n(original, __ATOMIC_ACQUIRE) || memcmp(target, expected, 16)) return false;
    const size_t pageSize = (size_t)getpagesize();
    mach_vm_address_t allocation = 0;
    if (mach_vm_allocate(mach_task_self(), &allocation, pageSize, VM_FLAGS_ANYWHERE) != KERN_SUCCESS)
        return false;
    uint32_t trampoline[8] = {};
    memcpy(trampoline, target, 16);
    trampoline[4] = 0x58000050u; // ldr x16, #8
    trampoline[5] = 0xd61f0200u; // br x16
    uintptr_t continuation = (uintptr_t)target + 16;
    memcpy(trampoline + 6, &continuation, sizeof(continuation));
    memcpy((void*)allocation, trampoline, sizeof(trampoline));
    sys_icache_invalidate((void*)allocation, sizeof(trampoline));
    if (mprotect((void*)allocation, pageSize, PROT_READ | PROT_EXEC) != 0) {
        mach_vm_deallocate(mach_task_self(), allocation, pageSize);
        return false;
    }
    uint32_t jump[4] = {0x58000050u, 0xd61f0200u, 0, 0};
    memcpy(jump + 2, &replacement, sizeof(replacement));
    const uintptr_t targetPage = (uintptr_t)target & ~(uintptr_t(pageSize) - 1);
    const uintptr_t targetEnd = ((uintptr_t)target + sizeof(jump) + pageSize - 1) & ~(uintptr_t(pageSize) - 1);
    const mach_vm_size_t patchSpan = (mach_vm_size_t)(targetEnd - targetPage);
    if (mach_vm_protect(mach_task_self(), targetPage, patchSpan, FALSE,
                        VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY) != KERN_SUCCESS &&
        mprotect((void*)targetPage, (size_t)patchSpan, PROT_READ | PROT_WRITE) != 0) {
        mach_vm_deallocate(mach_task_self(), allocation, pageSize);
        return false;
    }
    uint32_t saved[4] = {};
    memcpy(saved, target, sizeof(saved));
    __atomic_store_n(original, (void*)allocation, __ATOMIC_RELEASE);
    memcpy(target, jump, sizeof(jump));
    sys_icache_invalidate(target, sizeof(jump));
    if (mach_vm_protect(mach_task_self(), targetPage, patchSpan, FALSE,
                        VM_PROT_READ | VM_PROT_EXECUTE) != KERN_SUCCESS &&
        mprotect((void*)targetPage, (size_t)patchSpan, PROT_READ | PROT_EXEC) != 0) {
        if (mach_vm_protect(mach_task_self(), targetPage, patchSpan, FALSE,
                            VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY) == KERN_SUCCESS ||
            mprotect((void*)targetPage, (size_t)patchSpan, PROT_READ | PROT_WRITE) == 0) {
            memcpy(target, saved, sizeof(saved));
            sys_icache_invalidate(target, sizeof(saved));
            mach_vm_protect(mach_task_self(), targetPage, patchSpan, FALSE, VM_PROT_READ | VM_PROT_EXECUTE);
        }
        __atomic_store_n(original, nullptr, __ATOMIC_RELEASE);
        mach_vm_deallocate(mach_task_self(), allocation, pageSize);
        return false;
    }
    return true;
#endif
}

// For verified side-effect-free float getter diagnostics only, replace the entry with
//   ldr s0, #8; ret; <literal>
// This avoids relocating an original function containing PC-relative conditional branches.
// The caller must treat this as a one-shot experiment and not as evidence that RT changed.
// Accept only common PC-independent entry instructions. Reject ADR/ADRP, literal loads,
// branches, and unknown versions rather than guessing or falling back to an unobservable hook.
//
// Small Unity property getters often begin with ldrb/ldr instead of a standard frame prologue.
// These unsigned-immediate loads/stores have no PC-relative addressing, so relocation preserves
// the object register and offset. Exclude x16/x17 to avoid clobbering absolute-branch temporaries.
// Reject SIMD/FP variants because their register state does not fit the integer getter ABI.
static bool ufr_arm64_unsigned_immediate_loadstore(uint32_t instruction)
{
    if ((instruction & 0x3b000000u) != 0x39000000u) return false;
    if (instruction & 0x04000000u) return false; // V=1: SIMD/FP load/store
    unsigned base = (instruction >> 5) & 31;
    unsigned value = instruction & 31;
    return base != 16 && base != 17 && value != 16 && value != 17;
}

static bool ufr_relocatable_prologue(uint32_t instruction)
{
    if ((instruction & 0xffe0ffe0u) == 0xaa0003e0u) { // mov Xd,Xm
        unsigned destination = instruction & 31, source = (instruction >> 16) & 31;
        if (destination != 16 && destination != 17 && source != 16 && source != 17) return true;
    }
    return (instruction & 0xffc003e0u) == 0xa98003e0u || // stp Xn,Xm,[sp,#imm]!
           (instruction & 0xffc003e0u) == 0x6d8003e0u || // stp Dn,Dm,[sp,#imm]! (float-argument gamepad methods)
           (instruction & 0xffc003ffu) == 0xd10003ffu || // sub sp,sp,#imm
           instruction == 0xd503201fu ||                // nop
           instruction == 0xd503245fu ||                // bti c
           instruction == 0xd503233fu ||                // paciasp
           instruction == 0xd503237fu ||                // pacibsp
           ufr_arm64_unsigned_immediate_loadstore(instruction);
}

// A large UnityFramework may not have a B-branch target within ±128 MiB. Long jumps
// relocate only four strictly allow-listed instructions. x16 is the branch temporary,
// so the window must not read or write x16/x17.
static bool ufr_relocatable_window_instruction(uint32_t instruction)
{
    // Scalar FMOV Sd,Sn is a pure FP-register copy. The inspected HG parent
    // bias setter uses fmov s8,s0 as its fourth entry instruction; relocating
    // it preserves both the float argument and the saved callee register.
    // This does not admit FP memory operations or PC-relative instructions.
    if ((instruction & 0xfffffc00u) == 0x1e204000u) return true;
    // A tiny IL2CPP property getter can be just a load followed by `ret`.
    // When the near island is unavailable, copying that early return into the
    // far trampoline is still safe: the copied window returns to the caller
    // exactly as the original function did, and the branch after the window
    // remains unreachable.  Keep this explicit instead of accepting arbitrary
    // control-flow instructions.
    if (instruction == 0xd65f03c0u) return true; // ret
    if ((instruction & 0xffc003e0u) == 0x6d0003e0u ||
        (instruction & 0xffc003e0u) == 0x6d8003e0u) return true; // D-register pairs use no x16/x17.
    bool pair = (instruction & 0xffc003e0u) == 0xa98003e0u ||
                (instruction & 0xffc003e0u) == 0xa90003e0u;
    if (pair) {
        unsigned first = instruction & 31, second = (instruction >> 10) & 31;
        return first != 16 && first != 17 && second != 16 && second != 17;
    }
    if ((instruction & 0xffe0ffe0u) == 0xaa0003e0u) { // mov Xd,Xm
        unsigned destination = instruction & 31, source = (instruction >> 16) & 31;
        return destination != 16 && destination != 17 && source != 16 && source != 17;
    }
    // Plain 64-bit add/subtract immediate, excluding the two absolute-jump
    // scratch registers. The four-instruction far window needs the ADRP+ADD
    // pair used by current IL2CPP trampoline entries.
    if ((instruction & 0x7f000000u) == 0x11000000u) {
        unsigned destination = instruction & 31, source = (instruction >> 5) & 31;
        return destination != 16 && destination != 17 && source != 16 && source != 17;
    }
    // ADRP is PC-relative and must be re-encoded for the trampoline's page.
    // The caller performs the range check and relocation after the island is
    // allocated; accepting it here only means that it is a supported window
    // candidate, never that copying the raw word is safe.
    if ((instruction & 0x9f000000u) == 0x90000000u) return true;
    if (ufr_arm64_unsigned_immediate_loadstore(instruction)) return true;
    return ufr_relocatable_prologue(instruction) ||
           (instruction & 0xffc003ffu) == 0x910003fdu; // add x29,sp,#imm
}

// Re-encode an AArch64 ADRP when its containing instruction is moved to a
// trampoline.  ADRP addresses a 4 KiB page using a signed 21-bit page delta;
// copying its raw bits would silently address a page relative to the island
// instead of the original function.  Fail closed when the target is outside
// the architectural +/-4 GiB range rather than guessing or emitting a wrong
// pointer.
static bool ufr_arm64_relocate_adrp(uint32_t instruction, uintptr_t source,
                                    uintptr_t destination, uint32_t* relocated)
{
    if (!relocated || (instruction & 0x9f000000u) != 0x90000000u) return false;
    int64_t immediate = ((int64_t)((instruction >> 5) & 0x7ffffu) << 2) |
                        ((instruction >> 29) & 0x3u);
    if (immediate & (1LL << 20)) immediate |= ~((1LL << 21) - 1);
    int64_t sourcePage = (int64_t)(source & ~uintptr_t{0xfff});
    int64_t targetPage = sourcePage + (immediate << 12);
    int64_t destinationPage = (int64_t)(destination & ~uintptr_t{0xfff});
    int64_t deltaPages = (targetPage - destinationPage) >> 12;
    if (deltaPages < -(1LL << 20) || deltaPages >= (1LL << 20)) return false;
    uint32_t encoded = instruction & ~0x60ffffe0u;
    encoded |= ((uint32_t)deltaPages & 0x3u) << 29;
    encoded |= (((uint32_t)deltaPages >> 2) & 0x7ffffu) << 5;
    *relocated = encoded;
    return true;
}

static bool ufr_arm64_branch(uintptr_t source, uintptr_t destination, uint32_t* instruction)
{
    int64_t delta = (int64_t)destination - (int64_t)source;
    if ((delta & 3) || delta < -(1LL << 27) || delta >= (1LL << 27)) return false;
    *instruction = 0x14000000u | ((uint32_t)(delta / 4) & 0x03ffffffu);
    return true;
}

static void* ufr_allocate_within(uintptr_t target, mach_vm_address_t radius);

static void* ufr_allocate_near(uintptr_t target)
{
    return ufr_allocate_within(target, 1ULL << 27);
}

// Find a free executable-island page within an explicit radius.  This is the
// same VM-region walk used by the +/-128 MiB branch island allocator, but the
// wider range is needed when a copied prologue contains ADRP (whose range is
// +/-4 GiB in page units).  VM regions are skipped wholesale, so this does
// not iterate one page at a time through mapped address space.
static void* ufr_allocate_within(uintptr_t target, mach_vm_address_t radius)
{
    const mach_vm_size_t page = (mach_vm_size_t)getpagesize();
    mach_vm_address_t begin = target > radius ? target - radius + page : page;
    mach_vm_address_t limit = target > UINTPTR_MAX - radius ? UINTPTR_MAX - page : target + radius - page;
    begin = (begin + page - 1) & ~(page - 1);

    // Fast path: try VM_FLAGS_ANYWHERE once; on macOS arm64 this usually lands
    // well inside +/-4 GiB of UnityFramework in <0.01ms without scanning VM holes.
    mach_vm_address_t anywhere = 0;
    if (mach_vm_allocate(mach_task_self(), &anywhere, page, VM_FLAGS_ANYWHERE) == KERN_SUCCESS) {
        if (anywhere >= begin && anywhere <= limit) return (void*)anywhere;
        mach_vm_deallocate(mach_task_self(), anywhere, page);
    }

    // Fallback VM-region walk. When a gap's leading edge is unallocatable
    // (e.g. __PAGEZERO or reserved guard bands), probe across the gap at a
    // bounded coarse stride instead of crawling 16 KiB pages or skipping a
    // huge gap that contains allocatable space in the middle.
    const mach_vm_size_t gapStride = radius >= (1ULL << 30) ? (4ULL << 20) : (1ULL << 20);
    for (mach_vm_address_t cursor = begin; cursor < limit;) {
        mach_vm_address_t regionStart = cursor;
        mach_vm_size_t regionSize = 0;
        vm_region_basic_info_data_64_t info = {};
        mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
        mach_port_t object = MACH_PORT_NULL;
        kern_return_t kr = mach_vm_region(mach_task_self(), &regionStart, &regionSize,
            VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &count, &object);
        if (object != MACH_PORT_NULL) mach_port_deallocate(mach_task_self(), object);
        if (kr == KERN_INVALID_ADDRESS || (kr == KERN_SUCCESS && regionStart >= cursor + page)) {
            mach_vm_address_t candidate = cursor;
            if (mach_vm_allocate(mach_task_self(), &candidate, page, VM_FLAGS_FIXED) == KERN_SUCCESS)
                return (void*)candidate;
            mach_vm_address_t gapEnd = (kr == KERN_SUCCESS && regionStart < limit) ? regionStart : limit;
            for (mach_vm_address_t probe = (cursor + gapStride) & ~(page - 1);
                 probe < gapEnd && probe > cursor;
                 probe += gapStride) {
                mach_vm_address_t p = probe;
                if (mach_vm_allocate(mach_task_self(), &p, page, VM_FLAGS_FIXED) == KERN_SUCCESS)
                    return (void*)p;
                if (probe > gapEnd - gapStride) break;
            }
            if (kr == KERN_SUCCESS && regionSize) {
                if (regionStart > UINTPTR_MAX - regionSize) break;
                mach_vm_address_t next = (regionStart + regionSize + page - 1) & ~(page - 1);
                if (next <= cursor) break;
                cursor = next;
            } else break;
        } else if (kr == KERN_SUCCESS && regionSize) {
            if (regionStart > UINTPTR_MAX - regionSize) break;
            mach_vm_address_t next = (regionStart + regionSize + page - 1) & ~(page - 1);
            if (next <= cursor) break;
            cursor = next;
        } else break;
    }
    return nullptr;
}

static bool ufr_trace_entry(void* target, void* replacement, void** original, const char* label,
                            bool tryNear = true, bool allowAdrpFirst = false)
{
    if (!target || !replacement || !original || ((uintptr_t)target & 3)) return false;
#if !defined(__arm64__) || defined(__arm64e__)
    (void)tryNear;
    ULog("[RT] %s: native trace requires plain arm64", label);
    return false;
#else
    if (__atomic_load_n(original, __ATOMIC_ACQUIRE)) return true;
    std::vector<UFRRegion> regions;
    if (!ufr_regions(target, 4, regions) || !(regions.front().protection & VM_PROT_EXECUTE)) return false;
    uint32_t first = *(const uint32_t*)target;
    bool firstAdrp = (first & 0x9f000000u) == 0x90000000u;
    if (!ufr_relocatable_prologue(first) && !(allowAdrpFirst && firstAdrp)) {
        ULog("[RT] %s: native trace skipped (unsupported first instruction 0x%08X)", label, first);
        return false;
    }
    void* island = tryNear && !firstAdrp ? ufr_allocate_near((uintptr_t)target) : nullptr;
    if (!island) {
        regions.clear();
        if (!ufr_regions(target, 16, regions)) return false;
        for (const auto& region : regions) if (!(region.protection & VM_PROT_EXECUTE)) return false;
        uint32_t trampoline[8] = {};
        memcpy(trampoline, target, 16);
        bool hasAdrp = false;
        for (unsigned i = 0; i < 4; ++i) {
            if (!ufr_relocatable_window_instruction(trampoline[i])) {
                ULog("[RT] %s: far trace skipped (instruction %u = 0x%08X); entry unchanged",
                     label, i, trampoline[i]);
                return false;
            }
            hasAdrp = hasAdrp || ((trampoline[i] & 0x9f000000u) == 0x90000000u);
        }
        mach_vm_address_t allocation = 0;
        if (hasAdrp) {
            void* within = ufr_allocate_within((uintptr_t)target, 1ULL << 32);
            if (!within) {
                ULog("[RT] %s: ADRP target outside allocatable +/-4 GiB island range; entry unchanged", label);
                return false;
            }
            allocation = (mach_vm_address_t)within;
        } else if (mach_vm_allocate(mach_task_self(), &allocation, getpagesize(), VM_FLAGS_ANYWHERE) != KERN_SUCCESS) {
            return false;
        }
        island = (void*)allocation;
        for (unsigned i = 0; i < 4; ++i) {
            if ((trampoline[i] & 0x9f000000u) != 0x90000000u) continue;
            uint32_t relocated = 0;
            if (!ufr_arm64_relocate_adrp(trampoline[i], (uintptr_t)target + i * 4,
                                         (uintptr_t)island + i * 4, &relocated)) {
                mach_vm_deallocate(mach_task_self(), allocation, getpagesize());
                ULog("[RT] %s: ADRP relocation out of range; entry unchanged", label);
                return false;
            }
            trampoline[i] = relocated;
        }
        trampoline[4] = 0x58000050u; // ldr x16,#8
        trampoline[5] = 0xd61f0200u; // br x16
        uintptr_t continuation = (uintptr_t)target + 16;
        memcpy(trampoline + 6, &continuation, sizeof(continuation));
        memcpy(island, trampoline, sizeof(trampoline));
        sys_icache_invalidate(island, sizeof(trampoline));
        uint32_t jump[4] = {0x58000050u, 0xd61f0200u, 0, 0};
        memcpy(jump + 2, &replacement, sizeof(replacement));
        bool ready = mprotect(island, (size_t)getpagesize(), PROT_READ | PROT_EXEC) == 0;
        if (ready) {
            __atomic_store_n(original, island, __ATOMIC_RELEASE);
            ready = patch_code_bytes(target, jump, 4);
        }
        if (!ready) {
            __atomic_store_n(original, (void*)nullptr, __ATOMIC_RELEASE);
            mach_vm_deallocate(mach_task_self(), allocation, getpagesize());
            ULog("[RT] %s: far trace installation failed; entry unchanged", label);
            return false;
        }
        ULog("[RT] %s: native entry trace installed at %p (absolute 16-byte jump, trampoline %p)",
             label, target, *original);
        return true;
    }
    // gateway: ldr x16, literal; br x16; replacement address.
    // trampoline: original first instruction; b original+4.
    uint32_t gateway[6] = {0x58000050u, 0xd61f0200u, 0, 0, first, 0};
    memcpy(gateway + 2, &replacement, sizeof(replacement));
    uint32_t branch = 0;
    bool ready = ufr_arm64_branch((uintptr_t)island + 20, (uintptr_t)target + 4, &gateway[5]) &&
                 ufr_arm64_branch((uintptr_t)target, (uintptr_t)island, &branch);
    if (ready) {
        memcpy(island, gateway, sizeof(gateway));
        sys_icache_invalidate(island, sizeof(gateway));
        ready = mprotect(island, (size_t)getpagesize(), PROT_READ | PROT_EXEC) == 0;
    }
    if (ready) {
        __atomic_store_n(original, (void*)((uint8_t*)island + 16), __ATOMIC_RELEASE);
        ready = patch_code_bytes(target, &branch, 1);
    }
    if (!ready) {
        __atomic_store_n(original, (void*)nullptr, __ATOMIC_RELEASE);
        mach_vm_deallocate(mach_task_self(), (mach_vm_address_t)island, getpagesize());
        ULog("[RT] %s: native trace installation failed; entry unchanged", label);
        return false;
    }
    ULog("[RT] %s: native entry trace installed at %p (trampoline %p)", label, target, *original);
    return true;
#endif
}

// Wwise's iOS Motion Consume begins with two cbz checks. The generic entry
// tracer cannot copy those PC-relative branches into a far island. This
// narrowly verified relay copies the four-entry window, lowers each cbz/cbnz
// to an inverted short branch plus an absolute literal jump, and then resumes
// at the untouched continuation. It is used only for that exact PCM ABI.
[[maybe_unused]] static bool ufr_trace_entry_motion_consume(void* target, void* replacement, void** original)
{
#if !defined(__arm64__) || defined(__arm64e__)
    (void)target; (void)replacement; (void)original; return false;
#else
    if (!target || !replacement || !original || ((uintptr_t)target & 3)) return false;
    if (__atomic_load_n(original, __ATOMIC_ACQUIRE)) return true;
    const uint32_t* code = (const uint32_t*)target;
    if ((code[0] & 0xffc00000u) != 0x39400000u || (code[2] & 0xffc00000u) != 0x79400000u ||
        ((code[0] >> 5) & 31) != 1 || (code[0] & 31) != 8 ||
        ((code[2] >> 5) & 31) != 1 || (code[2] & 31) != 11 ||
        ((code[1] & 0x7f000000u) != 0x34000000u) || ((code[3] & 0x7f000000u) != 0x34000000u))
        return false;
    std::vector<UFRRegion> regions;
    if (!ufr_regions(target, 16, regions) || !(regions.front().protection & VM_PROT_EXECUTE)) return false;
    mach_vm_address_t allocation = 0;
    if (mach_vm_allocate(mach_task_self(), &allocation, getpagesize(), VM_FLAGS_ANYWHERE) != KERN_SUCCESS)
        return false;
    uint32_t trampoline[32]{};
    unsigned cursor = 0;
    auto absolute = [&](uintptr_t destination) {
        trampoline[cursor++] = 0x58000050u; // ldr x16, #8
        trampoline[cursor++] = 0xd61f0200u; // br x16
        memcpy(trampoline + cursor, &destination, sizeof(destination));
        cursor += 2;
    };
    auto branchTarget = [&](uint32_t instruction, uintptr_t source) {
        int64_t immediate = (int64_t)((instruction >> 5) & 0x7ffffu) << 2;
        if (immediate & (1LL << 20)) immediate -= 1LL << 21;
        return source + immediate;
    };
    trampoline[cursor++] = code[0];
    uintptr_t firstTarget = branchTarget(code[1], (uintptr_t)target + 4);
    trampoline[cursor++] = ((code[1] ^ 0x01000000u) & ~0x00ffffe0u) | (5u << 5);
    absolute(firstTarget);
    trampoline[cursor++] = code[2];
    uintptr_t secondTarget = branchTarget(code[3], (uintptr_t)target + 12);
    trampoline[cursor++] = ((code[3] ^ 0x01000000u) & ~0x00ffffe0u) | (5u << 5);
    absolute(secondTarget);
    absolute((uintptr_t)target + 16);
    memcpy((void*)allocation, trampoline, cursor * sizeof(uint32_t));
    sys_icache_invalidate((void*)allocation, cursor * sizeof(uint32_t));
    if (mprotect((void*)allocation, getpagesize(), PROT_READ | PROT_EXEC) != 0) {
        mach_vm_deallocate(mach_task_self(), allocation, getpagesize());
        return false;
    }
    uint32_t jump[4] = {0x58000050u, 0xd61f0200u, 0, 0};
    memcpy(jump + 2, &replacement, sizeof(replacement));
    __atomic_store_n(original, (void*)allocation, __ATOMIC_RELEASE);
    if (!patch_code_bytes(target, jump, 4)) {
        __atomic_store_n(original, (void*)nullptr, __ATOMIC_RELEASE);
        mach_vm_deallocate(mach_task_self(), allocation, getpagesize());
        return false;
    }
    ULog("[RT] Wwise Motion.Consume PCM: branch-relayed entry installed at %p (trampoline %p)", target,
         (void*)allocation);
    return true;
#endif
}

// Build only the inspected ClearBanks wrapper's relocated entry window. The
// original BL's return address is already saved by STP, so BLR may use x30; its
// return lands on a branch over the absolute target literal. The exact CBZ W0
// becomes CBNZ over an absolute jump to the original zero-result destination.
// The nonzero path resumes at the untouched LDP and original tail branch.
static bool ufr_build_wwise_clear_trampoline(const uint32_t* code, uintptr_t source,
                                             uint32_t (&trampoline)[16], uint32_t checkedCall = 0x9403f9ccu)
{
    const uint32_t inspected[] = {0xa9bf7bfdu, 0x910003fdu, checkedCall,
                                  0x34000060u, 0xa8c17bfdu};
    if (!code || !source || (source & 3) || memcmp(code, inspected, sizeof(inspected)) ||
        (code[5] & 0xfc000000u) != 0x14000000u) return false;
    int64_t callOffset = int64_t(code[2] & 0x03ffffffu) * 4;
    if (callOffset & (1LL << 27)) callOffset -= 1LL << 28;
    const uintptr_t initializer = source + 8 + callOffset;
    const uintptr_t zeroResult = source + 24; // Original CBZ at +12 branches forward 12 bytes.
    const uintptr_t continuation = source + 16;
    const uint32_t relocated[] = {
        inspected[0], inspected[1],
        0x58000070u, // ldr x16, #12: original BL target literal at +20
        0xd63f0200u, // blr x16
        0x14000003u, // b +12: skip the eight-byte literal after returning
        0, 0,
        0x350000a0u, // cbnz w0, +20: skip the zero-result absolute jump
        0x58000050u, 0xd61f0200u, 0, 0, // ldr x16,#8; br x16; zero-result target
        0x58000050u, 0xd61f0200u, 0, 0, // ldr x16,#8; br x16; original+16
    };
    memcpy(trampoline, relocated, sizeof(relocated));
    memcpy(trampoline + 5, &initializer, sizeof(initializer));
    memcpy(trampoline + 10, &zeroResult, sizeof(zeroResult));
    memcpy(trampoline + 14, &continuation, sizeof(continuation));
    return true;
}

// ClearBanks has an early BL and CBZ that the generic far-entry whitelist must
// continue rejecting. This dedicated 16-byte entry relay is used only after the
// caller verifies the resolved CSharp entry and exact UnityFramework offset.
// No near-island attempt or generic relocation policy is involved.
[[maybe_unused]] static bool ufr_trace_entry_wwise_clear(void* target, void* replacement, void** original,
                                                         uint32_t checkedCall = 0x9403f9ccu)
{
#if !defined(__arm64__) || defined(__arm64e__)
    (void)target; (void)replacement; (void)original; (void)checkedCall; return false;
#else
    if (!target || !replacement || !original || ((uintptr_t)target & 3) || ((uintptr_t)replacement & 3)) return false;
    if (__atomic_load_n(original, __ATOMIC_ACQUIRE)) return true;
    std::vector<UFRRegion> regions;
    if (!ufr_regions(target, 24, regions)) return false;
    for (const auto& region : regions) if (!(region.protection & VM_PROT_EXECUTE)) return false;
    uint32_t trampoline[16]{};
    if (!ufr_build_wwise_clear_trampoline((const uint32_t*)target, (uintptr_t)target, trampoline, checkedCall)) return false;
    mach_vm_address_t allocation = 0;
    if (mach_vm_allocate(mach_task_self(), &allocation, getpagesize(), VM_FLAGS_ANYWHERE) != KERN_SUCCESS) return false;
    memcpy((void*)allocation, trampoline, sizeof(trampoline));
    sys_icache_invalidate((void*)allocation, sizeof(trampoline));
    if (mprotect((void*)allocation, getpagesize(), PROT_READ | PROT_EXEC) != 0) {
        mach_vm_deallocate(mach_task_self(), allocation, getpagesize());
        return false;
    }
    uint32_t jump[4] = {0x58000050u, 0xd61f0200u, 0, 0};
    memcpy(jump + 2, &replacement, sizeof(replacement));
    __atomic_store_n(original, (void*)allocation, __ATOMIC_RELEASE);
    if (!patch_code_bytes(target, jump, 4)) {
        __atomic_store_n(original, (void*)nullptr, __ATOMIC_RELEASE);
        mach_vm_deallocate(mach_task_self(), allocation, getpagesize());
        return false;
    }
    ULog("[RT] Wwise ClearBanks: exact call/branch-relayed entry installed at %p (trampoline %p)", target,
         (void*)allocation);
    return true;
#endif
}

// The inspected HGRenderPath_Render tail is exactly three PC-independent
// instructions and ends at BR x6. A 16-byte patch would touch the next
// function; a 12-byte ADRP/ADD/BR only replaces this tail. The caller also
// verifies Unity UUID, resolved icall and its unique branch destination.
[[maybe_unused]] static bool ufr_trace_exact_render_tail12(void* target,void* replacement,void** original)
{
#if !defined(__arm64__) || defined(__arm64e__)
    (void)target;(void)replacement;(void)original;return false;
#else
    if(!target||!replacement||!original||((uintptr_t)target&3)||((uintptr_t)replacement&3))return false;
    if(__atomic_load_n(original,__ATOMIC_ACQUIRE))return true;
    constexpr uint32_t inspected[]={0xf9400806u,0xf9400000u,0xd61f00c0u};
    std::vector<UFRRegion> regions;
    if(!ufr_regions(target,sizeof(inspected),regions)||memcmp(target,inspected,sizeof(inspected)))return false;
    for(const auto& region:regions)if(!(region.protection&VM_PROT_EXECUTE))return false;
    // The injected dylib can be loaded more than +/-4 GiB from UnityFramework.
    // The three-instruction tail can encode only an ADRP page delta, so use a
    // process-lifetime relay near Unity and let it perform the absolute jump.
    uintptr_t jumpTarget=(uintptr_t)replacement;
    void* relay=nullptr;
    auto pageDelta=[&](uintptr_t destination)->int64_t {
        return ((int64_t)(destination&~uintptr_t{0xfff})-
                (int64_t)((uintptr_t)target&~uintptr_t{0xfff}))/4096;
    };
    int64_t pages=pageDelta(jumpTarget);
    if(pages<-(1LL<<20)||pages>=(1LL<<20)) {
        relay=ufr_allocate_within((uintptr_t)target,1ULL<<32);
        if(!relay)return false;
        uint32_t gateway[4]={0x58000050u,0xd61f0200u,0,0};
        memcpy(gateway+2,&replacement,sizeof(replacement));
        memcpy(relay,gateway,sizeof(gateway));
        sys_icache_invalidate(relay,sizeof(gateway));
        if(mprotect(relay,(size_t)getpagesize(),PROT_READ|PROT_EXEC)!=0) {
            mach_vm_deallocate(mach_task_self(),(mach_vm_address_t)relay,getpagesize());
            return false;
        }
        jumpTarget=(uintptr_t)relay;
        pages=pageDelta(jumpTarget);
    }
    if(pages<-(1LL<<20)||pages>=(1LL<<20)) {
        if(relay)mach_vm_deallocate(mach_task_self(),(mach_vm_address_t)relay,getpagesize());
        return false;
    }
    mach_vm_address_t allocation=0;
    if(mach_vm_allocate(mach_task_self(),&allocation,getpagesize(),VM_FLAGS_ANYWHERE)!=KERN_SUCCESS) {
        if(relay)mach_vm_deallocate(mach_task_self(),(mach_vm_address_t)relay,getpagesize());
        return false;
    }
    memcpy((void*)allocation,inspected,sizeof(inspected));
    sys_icache_invalidate((void*)allocation,sizeof(inspected));
    if(mprotect((void*)allocation,getpagesize(),PROT_READ|PROT_EXEC)) {
        mach_vm_deallocate(mach_task_self(),allocation,getpagesize());
        if(relay)mach_vm_deallocate(mach_task_self(),(mach_vm_address_t)relay,getpagesize());
        return false;
    }
    const uint32_t immediate=(uint32_t)pages&0x1fffffu;
    const uint32_t patch[]={0x90000010u|((immediate&3u)<<29)|((immediate>>2)<<5),
        0x91000210u|(((uint32_t)jumpTarget&0xfffu)<<10),0xd61f0200u};
    __atomic_store_n(original,(void*)allocation,__ATOMIC_RELEASE);
    if(!patch_code_bytes(target,patch,3)) {
        __atomic_store_n(original,(void*)nullptr,__ATOMIC_RELEASE);
        mach_vm_deallocate(mach_task_self(),allocation,getpagesize());
        if(relay)mach_vm_deallocate(mach_task_self(),(mach_vm_address_t)relay,getpagesize());
        return false;
    }
    ULog("[FG] exact HG render tail installed at %p (12 bytes; relay=%p original=%p)",target,relay,*original);
    return true;
#endif
}
