// Wwise build identities and address deltas for supported packages.
#pragma once
#include <mach-o/loader.h>

// Address deltas and entry points validated against one supported Wwise image.
struct UFRWwiseBuild {
    uint8_t uuid[16];
    uintptr_t bankDelta;
    uint32_t clearBanksCall;
    uintptr_t sinkFrames, sinkRate;
    uintptr_t speakerVtable, speakerInit, speakerConsume;
    uintptr_t mediaDelta, mediaManager, mediaInitialized;

    constexpr uintptr_t bankRva(uintptr_t rva) const { return rva - bankDelta; }
    constexpr uintptr_t mediaRva(uintptr_t rva) const { return rva - mediaDelta; }
};

static constexpr UFRWwiseBuild kUFRWwise163{
    {0x40,0xb9,0xc9,0x54,0x02,0x07,0x3f,0xd5,0x9e,0x81,0xe3,0x87,0xd0,0x87,0xd4,0x80},
    0, 0x9403f9cc, 0x1152efec, 0x1152effc, 0x166a34e8, 0x115b5770, 0x115b5884,
    0, 0x17868338, 0x17868390
};
static constexpr UFRWwiseBuild kUFRWwise172{
    {0x0f,0x92,0x77,0x0a,0x69,0x38,0x39,0x7f,0xa0,0xf2,0x27,0x2e,0x99,0x4b,0xa2,0x86},
    0x1c8dfb4, 0x940408f3, 0xf8a4cd4, 0xf8a4ce4, 0x147e0fd8, 0xf92b458, 0xf92b56c,
    0x1c8a318, 0x1586cbc8, 0x1586cc20
};

static const UFRWwiseBuild* ufr_wwise_build(const void* base)
{
    const auto* header = static_cast<const mach_header_64*>(base);
    if (header->magic != MH_MAGIC_64 || header->cputype != CPU_TYPE_ARM64 ||
        header->ncmds > 4096 || header->sizeofcmds > 16u * 1024u * 1024u) return nullptr;
    const auto* cursor = reinterpret_cast<const uint8_t*>(header + 1);
    const auto* end = cursor + header->sizeofcmds;
    for (uint32_t i = 0; i < header->ncmds; ++i) {
        if (size_t(end - cursor) < sizeof(load_command)) return nullptr;
        const auto* load = reinterpret_cast<const load_command*>(cursor);
        if (load->cmdsize < sizeof(*load) || load->cmdsize > size_t(end - cursor)) return nullptr;
        if (load->cmd == LC_UUID && load->cmdsize == sizeof(uuid_command)) {
            const auto* uuid = reinterpret_cast<const uuid_command*>(load)->uuid;
            if (!memcmp(uuid, kUFRWwise163.uuid, sizeof(kUFRWwise163.uuid))) return &kUFRWwise163;
            if (!memcmp(uuid, kUFRWwise172.uuid, sizeof(kUFRWwise172.uuid))) return &kUFRWwise172;
            return nullptr;
        }
        cursor += load->cmdsize;
    }
    return nullptr;
}
