// Build identity data used to gate native-resolution hooks.
#pragma once
#include <cstdint>

// Every profile is tied to an inspected Unity Mach-O, resolved live icalls,
// and offline setter disassembly. Unknown UUIDs never select a write layout.
// Evidence: validation/20261013-quality-final/static-review/client-163-*.txt
struct UFRNativeBuildProfile {
    const char* version;
    const char* uuidString;
    uint8_t uuid[16];
    uintptr_t screenWidth,screenHeight,screenMode,screenSet,screenSingleton,screenPlatform;
    uintptr_t resolutionPolicy;
    uintptr_t lodParentSet,lodTagSet,lodManagerSlot,lodStreamingSet;
    uint32_t managerCulling,managerStreaming,parentSquared,tagSquared,tagNegative;
    uintptr_t sceneSourceWrapper,sceneSourceNative;
};
static constexpr UFRNativeBuildProfile kUFRNativeBuildProfiles[]={
    {"1.5.3","486C6D78-0F31-3E7E-A3AE-FAC26ED52CED",
        {0x48,0x6c,0x6d,0x78,0x0f,0x31,0x3e,0x7e,0xa3,0xae,0xfa,0xc2,0x6e,0xd5,0x2c,0xed},
        0xdd270a0,0xdd270bc,0xdd27264,0xdd27330,0x1375f988,0xe1810e8,
        0x9eab820,0xdd3c8a0,0xdd3c8cc,0x1371eea0,0xdda37b8,
        0xa8,0x100,0x178,0x17c,0x57c,0,0},
    {"1.6.3","40B9C954-0207-3FD5-9E81-E387D087D480",
        {0x40,0xb9,0xc9,0x54,0x02,0x07,0x3f,0xd5,0x9e,0x81,0xe3,0x87,0xd0,0x87,0xd4,0x80},
        0x11727840,0x1172785c,0x11727a04,0x11727ad0,0x177fb0c8,0x11bc1188,
        0xcf0ed6c,0x1173ceb8,0x1173cee4,0x177ba5e0,0x117a9824,
        0xa0,0xf8,0x1b8,0x1bc,0x5bc,0x10701b20,0x117b1b70}
};
