// Read-only extraction of server-authored Discord profile fields.
#pragma once

#include <cstring>
#include <string>

namespace UFRDiscordProfileV1 {

// Server-authored fields copied into the Discord activity snapshot.
struct Profile {
    char name[256] = {};
    char server[128] = {};
    int64_t level = 0;
};

static bool PlausiblePointer(const void* pointer)
{
    const uintptr_t value = (uintptr_t)pointer;
    return value >= 0x100000000ULL && value < 0x800000000000ULL &&
           (value & (alignof(void*) - 1)) == 0;
}

static Il2CppObject* LoadPointerAt(Il2CppObject* object, size_t offset)
{
    if (!PlausiblePointer(object) || offset > 4096) return nullptr;
    Il2CppObject* value = nullptr;
    memcpy(&value, reinterpret_cast<const char*>(object) + offset, sizeof(value));
    return PlausiblePointer(value) ? value : nullptr;
}

static bool LoadInt64At(Il2CppObject* object, size_t offset, int64_t& output)
{
    if (!PlausiblePointer(object) || offset > 4096) return false;
    memcpy(&output, reinterpret_cast<const char*>(object) + offset, sizeof(output));
    return true;
}

static bool LoadStringAt(Il2CppObject* object, size_t offset, char* output, size_t capacity)
{
    if (!output || !capacity) return false;
    output[0] = '\0';
    Il2CppObject* string = LoadPointerAt(object, offset);
    if (!string) return true;
    if (!f_string_length || !f_string_chars) return false;
    int32_t length = f_string_length(string);
    uint16_t* characters = f_string_chars(string);
    if (length <= 0 || !characters || length > 4096) return true;
    NSString* value = [[NSString alloc] initWithCharacters:(const unichar*)characters
                                                    length:(NSUInteger)length];
    if (!value) return false;
    if (![value getCString:output maxLength:capacity encoding:NSUTF8StringEncoding]) {
        output[0] = '\0';
        return false;
    }
    return true;
}

struct Layout {
    Il2CppClass* gameInstanceClass = nullptr;
    Il2CppClass* serverZoneManagerClass = nullptr;
    Il2CppClass* serverZoneDataClass = nullptr;
    Il2CppClass* gamePlayerClass = nullptr;
    Il2CppClass* playerInfoClass = nullptr;
    void* instanceField = nullptr;
    void* serverZoneManagerStaticField = nullptr;
    size_t playerOffset = 0;
    size_t currentServerOffset = 0;
    size_t serverNameOffset = 0;
    size_t nickNameOffset = 0;
    size_t levelOffset = 0;
    size_t playerInfoOffset = 0;
    size_t playerNameOffset = 0;
};

static bool ResolveLayout(Layout& layout)
{
    using ClassGetField = void* (*)(Il2CppClass*, const char*);
    using ParseFieldType = Il2CppClass* (*)(const Il2CppType*);
    using FieldType = const Il2CppType* (*)(void*);
    using FieldOffset = size_t (*)(void*);
    using FieldStaticGet = void (*)(void*, void*);
    static ClassGetField getField = nullptr;
    static ParseFieldType classFromType = nullptr;
    static FieldType fieldType = nullptr;
    static FieldOffset fieldOffset = nullptr;
    static FieldStaticGet staticGet = nullptr;
    static bool resolved = false;
    static Layout cached;

    if (resolved) { layout = cached; return true; }
    if (!getField) getField = (ClassGetField)dlsym(RTLD_DEFAULT, "il2cpp_class_get_field_from_name");
    if (!classFromType) classFromType = (ParseFieldType)dlsym(RTLD_DEFAULT, "il2cpp_class_from_type");
    if (!fieldType) fieldType = (FieldType)dlsym(RTLD_DEFAULT, "il2cpp_field_get_type");
    if (!fieldOffset) fieldOffset = (FieldOffset)dlsym(RTLD_DEFAULT, "il2cpp_field_get_offset");
    if (!staticGet) staticGet = (FieldStaticGet)dlsym(RTLD_DEFAULT, "il2cpp_field_static_get_value");
    if (!getField || !classFromType || !fieldType || !fieldOffset || !staticGet ||
        !f_string_length || !f_string_chars) return false;

    layout.gameInstanceClass = get_class("Gameplay.Beyond", "Beyond.Gameplay", "GameInstance");
    if (!layout.gameInstanceClass) return false;
    layout.instanceField = getField(layout.gameInstanceClass, "<instance>k__BackingField");
    void* serverManagerField = getField(layout.gameInstanceClass, "serverZoneManager");
    void* playerField = getField(layout.gameInstanceClass, "m_player");
    if (!layout.instanceField || !serverManagerField || !playerField) return false;
    layout.serverZoneManagerStaticField = serverManagerField;
    layout.playerOffset = fieldOffset(playerField);

    const Il2CppType* serverManagerType = fieldType(serverManagerField);
    layout.serverZoneManagerClass = serverManagerType ? classFromType(serverManagerType) : nullptr;
    if (!layout.serverZoneManagerClass) return false;
    void* currentField = getField(layout.serverZoneManagerClass, "m_curServerZoneData");
    if (!currentField) return false;
    layout.currentServerOffset = fieldOffset(currentField);

    const Il2CppType* currentType = fieldType(currentField);
    layout.serverZoneDataClass = currentType ? classFromType(currentType) : nullptr;
    if (!layout.serverZoneDataClass) return false;
    void* serverNameField = getField(layout.serverZoneDataClass, "m_serverName");
    void* nickNameField = getField(layout.serverZoneDataClass, "m_nickName");
    void* levelField = getField(layout.serverZoneDataClass, "m_level");
    if (!serverNameField || !nickNameField || !levelField) return false;
    layout.serverNameOffset = fieldOffset(serverNameField);
    layout.nickNameOffset = fieldOffset(nickNameField);
    layout.levelOffset = fieldOffset(levelField);

    const Il2CppType* playerType = fieldType(playerField);
    layout.gamePlayerClass = playerType ? classFromType(playerType) : nullptr;
    if (!layout.gamePlayerClass) return false;
    void* playerInfoField = getField(layout.gamePlayerClass, "playerInfoSystem");
    if (!playerInfoField) return false;
    layout.playerInfoOffset = fieldOffset(playerInfoField);

    const Il2CppType* infoType = fieldType(playerInfoField);
    layout.playerInfoClass = infoType ? classFromType(infoType) : nullptr;
    if (!layout.playerInfoClass) return false;
    void* playerNameField = getField(layout.playerInfoClass, "m_playername");
    if (!playerNameField) return false;
    layout.playerNameOffset = fieldOffset(playerNameField);

    if (layout.playerOffset != 24 ||
        layout.currentServerOffset != 112 || layout.serverNameOffset != 24 ||
        layout.nickNameOffset != 56 || layout.levelOffset != 64 ||
        layout.playerInfoOffset != 280 || layout.playerNameOffset != 104) {
        ULog("[DISCORD-profile] unsupported layout offsets player=%zu current=%zu server=%zu nick=%zu level=%zu info=%zu name=%zu",
             layout.playerOffset, layout.currentServerOffset,
             layout.serverNameOffset, layout.nickNameOffset, layout.levelOffset,
             layout.playerInfoOffset, layout.playerNameOffset);
        return false;
    }

    cached = layout;
    resolved = true;
    return true;
}

static bool ReadProfile(Profile& profile)
{
    using FieldStaticGet = void (*)(void*, void*);
    static FieldStaticGet staticGet = nullptr;
    if (!staticGet) staticGet = (FieldStaticGet)dlsym(RTLD_DEFAULT, "il2cpp_field_static_get_value");
    Layout layout;
    if (!staticGet || !ResolveLayout(layout)) return false;

    Il2CppObject* instance = nullptr;
    staticGet(layout.instanceField, &instance);
    if (!PlausiblePointer(instance)) return false;

    Il2CppObject* manager = nullptr;
    staticGet(layout.serverZoneManagerStaticField, &manager);
    if (!PlausiblePointer(manager)) manager = nullptr;
    Il2CppObject* player = LoadPointerAt(instance, layout.playerOffset);

    if (manager) {
        Il2CppObject* current = LoadPointerAt(manager, layout.currentServerOffset);
        if (current) {
            char nickName[256] = {};
            char serverName[128] = {};
            int64_t level = 0;
            if (LoadStringAt(current, layout.nickNameOffset, nickName, sizeof(nickName)) &&
                LoadStringAt(current, layout.serverNameOffset, serverName, sizeof(serverName)) &&
                LoadInt64At(current, layout.levelOffset, level) &&
                nickName[0] && serverName[0] && level > 0 && level <= 10000) {
                snprintf(profile.name, sizeof(profile.name), "%s", nickName);
                snprintf(profile.server, sizeof(profile.server), "%s", serverName);
                profile.level = level;
                return true;
            }
        }
    }

    if (player) {
        Il2CppObject* info = LoadPointerAt(player, layout.playerInfoOffset);
        if (info) {
            char name[256] = {};
            if (LoadStringAt(info, layout.playerNameOffset, name, sizeof(name)) && name[0]) {
                snprintf(profile.name, sizeof(profile.name), "%s", name);
            }
        }
    }
    return false;
}

static void Tick(void)
{
    static double nextCheck = 0;
    static std::string lastDetails;
    static std::string lastState;
    const double now = since_start();
    if (now < nextCheck) return;
    nextCheck = now + cfg_number("UFR_DISCORD_PROFILE_INTERVAL", 5.0, 2.0, 60.0);

    Profile profile;
    if (!ReadProfile(profile)) return;
    std::string state = UFRDiscordPresenceV1::ComposeState(std::to_string(profile.level), profile.server);
    if (profile.name == lastDetails && state == lastState) return;
    lastDetails = profile.name;
    lastState = state;
    ULog("[DISCORD-profile] live role=%s level=%lld server=%s",
         profile.name, (long long)profile.level, profile.server);
    UFRDiscordPresenceV1::UpdateActivity(profile.name, state);
}

} // namespace UFRDiscordProfileV1
