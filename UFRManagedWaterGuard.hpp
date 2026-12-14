// Signature-gated managed water-quality guard and restore state.
#pragma once
#include <mach-o/loader.h>

// Experimental compatibility guard for this exact client build's managed
// Render path. Its water getter can return a real null resource during boot;
// Render otherwise calls Initialize(null) and aborts the remaining graph.
// Preserve ImportTexture/ShouldRender/the getter and the original non-null
// path. This does not supply water resources or prove water/MetalFX quality.
static bool g_managedWaterGuardInstalled = false;
static bool g_managedWaterGuardBlocked = false;
static void* g_managedWaterGuardIsland = nullptr;

static bool ufr_water_build_null_guard(uintptr_t island, uintptr_t continuation,
                                       uintptr_t epilogue, std::atomic<bool>* stopping,
                                       uint32_t (&code)[10])
{
    static_assert(sizeof(std::atomic<bool>) == 1 && std::atomic<bool>::is_always_lock_free,
                  "The arm64 LDARB gate requires the verified one-byte lock-free stop flag");
    if (!island || !continuation || !epilogue || !stopping || (island & 7)) return false;
    code[0] = 0xaa0003f5u; // displaced mov x21,x0
    code[1] = 0xb50000a0u; // cbnz x0, code[6]: real config -> original continuation
    code[2] = 0x580000c8u; // ldr x8, code[8]: address of stop flag
    code[3] = 0x08dffd08u; // ldarb w8,[x8]: acquire, no Foundation/managed call
    code[4] = 0x35000048u; // cbnz w8, code[6]: teardown -> original continuation
    code[5] = 0x14000002u; // b code[7]: absent config -> existing normal epilogue
    if (!ufr_arm64_branch(island + 24, continuation, &code[6]) ||
        !ufr_arm64_branch(island + 28, epilogue, &code[7])) return false;
    uintptr_t stopAddress = (uintptr_t)stopping;
    memcpy(code + 8, &stopAddress, sizeof(stopAddress));
    // Only x8 is scratch, and the next original instruction overwrites it.
    // No BL, SP/LR changes, NZCV changes, or other general/FP register changes.
    return true;
}

#define UFR_WATER_FAR_GUARD 1
static bool ufr_water_build_far_null_guard(uintptr_t continuation, uintptr_t initialize,
                                           uintptr_t nullException, uintptr_t epilogue,
                                           std::atomic<bool>* stopping, uint32_t (&code)[28])
{
    if (!continuation || !initialize || !nullException || !epilogue || !stopping ||
        ((continuation | initialize | nullException | epilogue) & 3)) return false;
    // At this post-getter-call site IP0 (x16) is caller-saved and has no live
    // value; the verified remainder of Render does not use x16/x17. Preserve
    // x8 by replaying its original load on every original continuation path.
    const uint32_t instructions[18] = {
        0xaa0003f5u, // 0: displaced mov x21,x0
        0xb50000e0u, // 1: cbnz x0, code[8]
        0x58000208u, // 2: ldr x8, stop literal code[18]
        0x08dffd08u, // 3: ldarb w8,[x8]
        0x35000088u, // 4: cbnz w8, code[8]
        0x580001f0u, // 5: ldr x16, epilogue literal code[20]
        0xd61f0200u, // 6: br x16 (not BL/BLR)
        0xd503201fu, // 7: alignment nop
        0xf9402288u, // 8: displaced ldr x8,[x20,#0x40]
        0xb5000068u, // 9: cbnz x8, code[12]
        0x58000190u, // 10: ldr x16, original initialize branch code[22]
        0xd61f0200u, // 11: br x16
        0xb5000075u, // 12: cbnz x21, code[15]
        0x58000170u, // 13: ldr x16, original null-exception branch code[24]
        0xd61f0200u, // 14: br x16 (original +512 executes its own BL helper)
        0x58000170u, // 15: ldr x16, original continuation +268 code[26]
        0xd61f0200u, // 16: br x16
        0xd503201fu  // 17: alignment nop
    };
    memcpy(code, instructions, sizeof(instructions));
    uintptr_t targets[5] = {(uintptr_t)stopping, epilogue, initialize, nullException, continuation};
    memcpy(code + 18, targets, sizeof(targets));
    return true;
}

static bool ufr_water_signature_matches(const uint32_t* getterWindow, const uint32_t* epilogue)
{
    static constexpr uint32_t expectedGetterWindow[] = {
        0xd2800000u, 0x97fcf87cu, 0xb40008c0u, 0xf9401000u,
        0xb4000880u, 0xd2800001u, 0x94029900u, 0xaa0003f5u,
        0xf9402288u, 0xb4000228u, 0xb40007d5u, 0xf9401e96u
    };
    static constexpr uint32_t expectedEpilogue[] = {
        0xa9447bfdu, 0xa9434ff4u, 0xa94257f6u,
        0x6d4123e9u, 0x6cc52bebu, 0xd65f03c0u
    };
    return getterWindow && epilogue &&
           !memcmp(getterWindow, expectedGetterWindow, sizeof(expectedGetterWindow)) &&
           !memcmp(epilogue, expectedEpilogue, sizeof(expectedEpilogue));
}

static const mach_header_64* ufr_water_known_unity_header(void)
{
    static constexpr uint8_t expectedUUID[16] = {
        0x48,0x6c,0x6d,0x78,0x0f,0x31,0x3e,0x7e,
        0xa3,0xae,0xfa,0xc2,0x6e,0xd5,0x2c,0xed
    };
    for (uint32_t i = 0; i < _dyld_image_count(); ++i) {
        const char* path = _dyld_get_image_name(i);
        if (!path || !strstr(path, "/UnityFramework.framework/UnityFramework")) continue;
        auto* header = (const mach_header_64*)_dyld_get_image_header(i);
        if (!header || header->magic != MH_MAGIC_64 || header->cputype != CPU_TYPE_ARM64) return nullptr;
        const uint8_t* cursor = (const uint8_t*)(header + 1);
        const uint8_t* end = cursor + header->sizeofcmds;
        for (uint32_t j = 0; j < header->ncmds && cursor + sizeof(load_command) <= end; ++j) {
            const auto* command = (const load_command*)cursor;
            if (command->cmdsize < sizeof(load_command) || cursor + command->cmdsize > end) return nullptr;
            if (command->cmd == LC_UUID && command->cmdsize == sizeof(uuid_command))
                return !memcmp(((const uuid_command*)command)->uuid, expectedUUID, sizeof(expectedUUID)) ? header : nullptr;
            cursor += command->cmdsize;
        }
        return nullptr;
    }
    return nullptr;
}

static void ufr_water_guard_initialize(void)
{
    if (ufr_runtime_stopping() || g_managedWaterGuardInstalled || g_managedWaterGuardBlocked ||
        cfg_observe() || !cfg_integer("UFR_HG_MANAGED_WATER_NULL", 0, 0, 1)) return;
#if !defined(__arm64__) || defined(__arm64e__)
    g_managedWaterGuardBlocked = true;
    ULog("[MANAGED] missing-water-config guard requires plain arm64");
#else
    const auto* header = ufr_water_known_unity_header();
    if (!header) {
        g_managedWaterGuardBlocked = true;
        ULog("[MANAGED] missing-water-config guard refused: Unity UUID/architecture differs");
        return;
    }
    const char* assembly = nullptr;
    Il2CppClass* cls = ufr_precision_find_class("WaterSectorRenderingPass", &assembly);
    const MethodInfo* method = ufr_precision_find_method(cls, "Render", UFR_PRECISION_VOID, true,
        {UFR_PRECISION_CLASS, UFR_PRECISION_CLASS, UFR_PRECISION_CLASS});
    if (!method) return; // Retry only while the managed metadata becomes ready.
    void* address = ufr_method_address(method, "WaterSectorRenderingPass.Render null-resource guard");
    uintptr_t base = (uintptr_t)header;
    uintptr_t render = base + 0x9dea350;
    uintptr_t mode = base + 0x135df379;
    std::vector<UFRRegion> regions;
    bool readable = ufr_regions((void*)(render + 224), 48, regions) &&
                    ufr_regions((void*)(render + 488), 24, regions) &&
                    ufr_regions((void*)mode, 1, regions);
    if ((uintptr_t)address != render || !assembly || strcmp(assembly, "HG.RenderPipelines.Runtime.dll") ||
        !readable || *(const uint8_t*)mode != 0 ||
        !ufr_water_signature_matches((const uint32_t*)(render + 224), (const uint32_t*)(render + 488))) {
        g_managedWaterGuardBlocked = true;
        ULog("[MANAGED] missing-water-config guard refused: method/opcodes/normal managed startup gate differs");
        return;
    }
    void* island = ufr_allocate_near(render + 252);
    bool far = island == nullptr;
    uint32_t nearCode[10] = {}, farCode[28] = {}, jump[4] = {}, branch = 0;
    bool ready = false;
    if (far) {
        // The current 284 MiB __TEXT plus adjacent data can fill the entire
        // +/-128 MiB range. Relocate all four displaced instructions and their
        // two conditional exits before using the existing 16-byte patch path.
        mach_vm_address_t allocation = 0;
        if (mach_vm_allocate(mach_task_self(), &allocation, getpagesize(), VM_FLAGS_ANYWHERE) == KERN_SUCCESS)
            island = (void*)allocation;
        ready = island && ufr_water_build_far_null_guard(render + 268, render + 328, render + 512,
                                                        render + 488, &g_ufrTerminating, farCode);
        jump[0] = 0x58000050u; jump[1] = 0xd61f0200u; // ldr x16,#8; br x16
        uintptr_t destination = (uintptr_t)island;
        memcpy(jump + 2, &destination, sizeof(destination));
    } else {
        ready = ufr_water_build_null_guard((uintptr_t)island, render + 256, render + 488,
                                           &g_ufrTerminating, nearCode) &&
                ufr_arm64_branch(render + 252, (uintptr_t)island, &branch);
    }
    if (ready) {
        size_t bytes = far ? sizeof(farCode) : sizeof(nearCode);
        memcpy(island, far ? farCode : nearCode, bytes); sys_icache_invalidate(island, bytes);
        ready = mprotect(island, (size_t)getpagesize(), PROT_READ | PROT_EXEC) == 0;
    }
    if (ready) ready = patch_code_bytes((void*)(render + 252), far ? jump : &branch, far ? 4 : 1);
    if (!ready) {
        if (island) mach_vm_deallocate(mach_task_self(), (mach_vm_address_t)island, getpagesize());
        g_managedWaterGuardBlocked = true;
        ULog("[MANAGED] missing-water-config guard installation refused; original branch retained");
        return;
    }
    // Process-lifetime executable island: an in-flight frame may still use it.
    // No destructor, exit-time code restore, or managed resource ownership.
    g_managedWaterGuardIsland = island;
    g_managedWaterGuardInstalled = true;
    ULog("[MANAGED] opt-in null-water branch installed site=%p continue=%p epilogue=%p island=%p patchWords=%u; water resource remains absent",
         (void*)(render + 252), (void*)(render + (far ? 268 : 256)), (void*)(render + 488), island, far ? 4u : 1u);
#endif
}
