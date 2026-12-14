// Build-gated CSM quality selection and native signature checks.
#pragma once
#include "UFRCSMPolicy.hpp"
#include <mach-o/loader.h>
#include <unordered_set>

enum class UFRCSMBuild { Unsupported, Endfield163, Endfield172 };

static UFRCSMBuild ufr_csm_image_build(const mach_header_64* header, size_t available = SIZE_MAX)
{
    static constexpr uint8_t uuid163[] = {
        0x40,0xb9,0xc9,0x54,0x02,0x07,0x3f,0xd5,0x9e,0x81,0xe3,0x87,0xd0,0x87,0xd4,0x80
    };
    static constexpr uint8_t uuid172[] = {
        0x0f,0x92,0x77,0x0a,0x69,0x38,0x39,0x7f,0xa0,0xf2,0x27,0x2e,0x99,0x4b,0xa2,0x86
    };
    if (!header || available < sizeof(*header) || header->magic != MH_MAGIC_64 ||
        header->cputype != CPU_TYPE_ARM64 || header->ncmds > 4096 ||
        header->sizeofcmds > 16 * 1024 * 1024 || header->sizeofcmds > available - sizeof(*header))
        return UFRCSMBuild::Unsupported;

    const uint8_t* uuid = nullptr;
    const segment_command_64* text = nullptr;
    const uint8_t* cursor = reinterpret_cast<const uint8_t*>(header + 1);
    const uint8_t* end = cursor + header->sizeofcmds;
    for (uint32_t j = 0; j < header->ncmds; ++j) {
        if (size_t(end - cursor) < sizeof(load_command)) return UFRCSMBuild::Unsupported;
        const auto* command = reinterpret_cast<const load_command*>(cursor);
        if (command->cmdsize < sizeof(load_command) || command->cmdsize > size_t(end - cursor) ||
            command->cmdsize % 8 != 0)
            return UFRCSMBuild::Unsupported;
        if (command->cmd == LC_UUID && command->cmdsize == sizeof(uuid_command))
            uuid = reinterpret_cast<const uuid_command*>(command)->uuid;
        if (command->cmd == LC_SEGMENT_64 && command->cmdsize >= sizeof(segment_command_64)) {
            const auto* segment = reinterpret_cast<const segment_command_64*>(command);
            if (!strncmp(segment->segname, "__TEXT", sizeof(segment->segname))) text = segment;
        }
        cursor += command->cmdsize;
    }
    if (!uuid) return UFRCSMBuild::Unsupported;
    if (!memcmp(uuid, uuid163, sizeof(uuid163))) return UFRCSMBuild::Endfield163;
    if (memcmp(uuid, uuid172, sizeof(uuid172)) || !text || text->fileoff || text->vmaddr ||
        (text->initprot & (VM_PROT_READ | VM_PROT_EXECUTE)) != (VM_PROT_READ | VM_PROT_EXECUTE))
        return UFRCSMBuild::Unsupported;

    // HGSettingParameters managed reference getters. The IL2CPP wrapper
    // layouts are verified at runtime before using Override/MarkFeatureDirty.
    static constexpr struct { size_t offset; uint32_t load; } getters[] = {
        {0x0b3a3e5c, 0xf9411c00}, // CSM tile reference +0x238
        {0x0b3a3e6c, 0xf9412400}, // CSM range reference +0x248
        {0x0b3a3e74, 0xf9412800}, // CSM inner fade reference +0x250
        {0x0b3a3fcc, 0xf941d400}, // ASM tile reference +0x3a8
    };
    const size_t textSize = std::min({available, size_t(text->filesize), size_t(text->vmsize)});
    for (const auto& getter : getters) {
        const uint32_t expected[] = {getter.load, 0xd65f03c0}; // ldr x0,[x0,#field]; ret
        if (textSize < getter.offset + sizeof(expected) ||
            memcmp(reinterpret_cast<const uint8_t*>(header) + getter.offset, expected, sizeof(expected)))
            return UFRCSMBuild::Unsupported;
    }
    return UFRCSMBuild::Endfield172;
}

static UFRCSMBuild ufr_csm_build()
{
    static UFRCSMBuild verified = UFRCSMBuild::Unsupported;
    if (verified != UFRCSMBuild::Unsupported) return verified;
    for (uint32_t i = 0; i < _dyld_image_count(); ++i) {
        const char* name = _dyld_get_image_name(i);
        if (!name || !strstr(name, "/UnityFramework.framework/UnityFramework")) continue;
        verified = ufr_csm_image_build(reinterpret_cast<const mach_header_64*>(_dyld_get_image_header(i)));
        break;
    }
    return verified;
}

static bool ufr_csm_build_supported()
{
    return ufr_csm_build() != UFRCSMBuild::Unsupported;
}

// Accessed on the Unity main thread with the existing lighting/distance ticks.
// Failed or changed wrapper reads invalidate readiness before any retry.
static UFRCSMTileObservation g_csmTileObservation;
static UFRCSMTileObservation g_characterShadowObservation;
static float g_csmRangeReadback = NAN;
static float g_csmInnerFadeReadback = NAN;
static bool g_csmTileOverrideTouched = false;
static bool g_csmFadeOverrideTouched = false;
// A success on another pipeline wrapper must not clear an older failure.
static std::unordered_set<void*> g_csmDirtyFailedWrappers;
static bool ufr_csm_dirty_ready(void* wrapper)
{
    return g_csmDirtyFailedWrappers.count(wrapper) == 0;
}
static int cfg_csm_quality(void)
{
    const int runtime = g_ufrPCRuntimeCSMProfile.load(std::memory_order_acquire);
    if (runtime >= 0 && runtime <= 2) return runtime;
    return cfg_integer("UFR_CSM_QUALITY", 2, 0, 2);
}
static bool ufr_csm_force_enabled(void)
{
    return !cfg_observe() && cfg_distance() == 2 && g_precisionLiveHGCamera;
}
static UFRCSMProfile ufr_csm_build_profile(UFRCSMBuild build, int quality)
{
    auto profile = ufr_csm_profile(quality);
    // Desktop @3500 uses the @3000 PC tile with the same 80 m range
    // as mobile @6000. Do not expand the 1.7.2 cascade range.
    if (build == UFRCSMBuild::Endfield172)
        return {std::min(profile.tile, 2048), 80.0f};
    return profile;
}

static float ufr_csm_selected_distance(void)
{
    const auto build = ufr_csm_build();
    return ufr_csm_distance(ufr_csm_build_profile(build, cfg_csm_quality()),
                            build != UFRCSMBuild::Unsupported, ufr_csm_force_enabled(),
                            g_csmTileObservation, since_start());
}
