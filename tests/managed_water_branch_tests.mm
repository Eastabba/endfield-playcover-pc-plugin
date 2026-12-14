#define UFR_TESTING 1
#include "../UnityFPSResolutionUnlocker.mm"

// This reproduces the real Render frame and its displaced instruction. It is
// executed as arm64 machine code, including the original return epilogue.
extern "C" void ufr_test_water(void*, unsigned*, unsigned*, uint32_t*);
extern "C" char ufr_test_water_site, ufr_test_water_continue, ufr_test_water_return;
extern "C" char ufr_test_water_end;
__asm__(
    ".text\n.p2align 2\n"
    "_ufr_test_water:\n"
    "stp d11,d10,[sp,#-0x50]!\n"
    "stp d9,d8,[sp,#0x10]\n"
    "stp x22,x21,[sp,#0x20]\n"
    "stp x20,x19,[sp,#0x30]\n"
    "stp x29,x30,[sp,#0x40]\n"
    "add x29,sp,#0x40\n"
    "ldr w8,[x1]\nadd w8,w8,#1\nstr w8,[x1]\n"
    "cmp x1,x1\n"
    ".globl _ufr_test_water_site\n_ufr_test_water_site:\n"
    "mov x21,x0\n"
    ".globl _ufr_test_water_continue\n_ufr_test_water_continue:\n"
    "ldr w8,[x2]\nadd w8,w8,#1\nstr w8,[x2]\n"
    ".globl _ufr_test_water_return\n_ufr_test_water_return:\n"
    "mrs x8,nzcv\nstr w8,[x3]\n"
    "ldp x29,x30,[sp,#0x40]\n"
    "ldp x20,x19,[sp,#0x30]\n"
    "ldp x22,x21,[sp,#0x20]\n"
    "ldp d9,d8,[sp,#0x10]\n"
    "ldp d11,d10,[sp],#0x50\nret\n"
    ".globl _ufr_test_water_end\n_ufr_test_water_end:\n"
);
static void require(bool ok, const char* reason)
{
    if (!ok) { fprintf(stderr, "FAIL: %s\n", reason); exit(1); }
}
int main(void)
{
    @autoreleasepool {
        std::atomic<bool> stopping{false};
        unsigned before = 0, after = 0; uint32_t flags = 0;
        // Anonymous code has a writable maximum protection, unlike the
        // signed host's __TEXT. Do not weaken the production patch guard.
        mach_vm_address_t fixturePage = 0;
        require(mach_vm_allocate(mach_task_self(), &fixturePage, getpagesize(), VM_FLAGS_ANYWHERE) == KERN_SUCCESS,
                "fixture has a private code page");
        uintptr_t source = (uintptr_t)ufr_test_water;
        size_t bytes = (uintptr_t)&ufr_test_water_end - source;
        require(bytes < (size_t)getpagesize(), "bounded fixture code");
        memcpy((void*)fixturePage, (void*)source, bytes);
        sys_icache_invalidate((void*)fixturePage, bytes);
        require(mprotect((void*)fixturePage, getpagesize(), PROT_READ | PROT_EXEC) == 0, "fixture is RX");
        auto run = (decltype(&ufr_test_water))fixturePage;
        uintptr_t site = fixturePage + (uintptr_t)&ufr_test_water_site - source;
        uintptr_t continuation = fixturePage + (uintptr_t)&ufr_test_water_continue - source;
        uintptr_t epilogue = fixturePage + (uintptr_t)&ufr_test_water_return - source;
        require(site < continuation && continuation < epilogue, "fixture code positions are ordered");
        run(nullptr, &before, &after, &flags);
        require(before == 1 && after == 1, "unpatched baseline executes the whole pass");
        void* island = ufr_allocate_near(site);
        require(island != nullptr, "fixture has an actual arm64 near island");
        uint32_t code[10] = {};
#if __has_include("../UFRManagedWaterGuard.hpp")
        require(ufr_water_build_null_guard((uintptr_t)island,
                    continuation, epilogue,
                    &stopping, code), "production island builder accepts reachable targets");
#else
        // The prior production behavior has no null branch: preserve mov and
        // continue. This is the executable RED baseline, not a fake null fix.
        code[0] = 0xaa0003f5;
        require(ufr_arm64_branch((uintptr_t)island + 4,
                    continuation, &code[1]), "baseline continue branch");
#endif
        memcpy(island, code, sizeof(code)); sys_icache_invalidate(island, sizeof(code));
        require(mprotect(island, (size_t)getpagesize(), PROT_READ | PROT_EXEC) == 0, "island is RX");
        uint32_t branch = 0;
        require(ufr_arm64_branch(site, (uintptr_t)island, &branch) &&
                patch_code_bytes((void*)site, &branch, 1), "fixture branch installed");
        run(nullptr, &before, &after, &flags);
        require(before == 2 && after == 1,
                "missing config keeps the pass prefix and takes the existing return epilogue");
        require(flags == 0x60000000u, "null gate preserves NZCV");
        run((void*)1, &before, &after, &flags);
        require(before == 3 && after == 2 && flags == 0x60000000u,
                "non-null config follows the original continuation and preserves NZCV");
        stopping.store(true, std::memory_order_release);
        run(nullptr, &before, &after, &flags);
        require(before == 4 && after == 3 && flags == 0x60000000u,
                "termination uses the original continuation without calling managed or framework APIs");
        uint32_t original = 0xaa0003f5;
        require(patch_code_bytes((void*)site, &original, 1), "fixture rolls back exactly one instruction");
        run(nullptr, &before, &after, &flags);
        require(before == 5 && after == 4, "rollback restores the full original pass");
        mach_vm_deallocate(mach_task_self(), (mach_vm_address_t)island, getpagesize());
        mach_vm_deallocate(mach_task_self(), fixturePage, getpagesize());
        puts("PASS: real arm64 null/non-null/termination branches, prefix, original epilogue, NZCV and rollback");
    }
    return 0;
}
