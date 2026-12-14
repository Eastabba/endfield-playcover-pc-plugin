// Fixed, read-only Lua inspection chunk for gamepad UI diagnostics.
#pragma once

// Inspect the existing game's Lua environment on its Unity thread. The request
// runs only this fixed, read-only chunk; it never accepts arbitrary Lua code.
static const char* const kUFRGachaLuaInspection = R"ufrlua(
local out, seen = {}, {}
local function emit(s) if #out < 1400 then out[#out + 1] = s end end
local function related(s)
    if type(s) ~= 'string' then return false end
    s = string.lower(s)
    return string.find(s, 'gacha', 1, true) or string.find(s, 'recruit', 1, true)
end
local function describe(label, value)
    if seen[value] then return end
    seen[value] = true
    if type(value) == 'function' and debug and debug.getinfo then
        local info = debug.getinfo(value, 'S')
        if info then emit('FUNCTION\t' .. label .. '\t' .. (info.source or '') .. '\t' .. (info.linedefined or -1)) end
    elseif type(value) == 'table' then
        for key, item in next, value do
            if type(key) == 'string' and type(item) == 'function' and debug and debug.getinfo then
                local info = debug.getinfo(item, 'S')
                if info then emit('FUNCTION\t' .. label .. '.' .. key .. '\t' .. (info.source or '') .. '\t' .. (info.linedefined or -1)) end
            elseif type(key) == 'string' and (type(item) == 'boolean' or type(item) == 'number') then
                local k = string.lower(key)
                if string.find(k, 'trigger', 1, true) or string.find(k, 'input', 1, true) or string.find(k, 'stage', 1, true) then
                    emit('STATE\t' .. label .. '.' .. key .. '\t' .. tostring(item))
                end
            end
        end
    end
end
emit('VERSION\t' .. tostring(_VERSION))
local loaded = package and package.loaded
if type(loaded) == 'table' then
    for name, value in next, loaded do
        if related(name) then emit('MODULE\t' .. name); describe(name, value) end
    end
end
for name, value in next, _G do
    if related(name) then emit('GLOBAL\t' .. name); describe(name, value) end
end
return table.concat(out, '\n')
)ufrlua";

static NSString* ufr_gamepad_managed_string(Il2CppObject* object, int maximum = 1024 * 1024)
{
    if (!object || !f_string_length || !f_string_chars) return nil;
    int length = f_string_length(object);
    uint16_t* chars = f_string_chars(object);
    if (length < 0 || length > maximum || (!chars && length)) return nil;
    return [[NSString alloc] initWithCharacters:(const unichar*)chars length:(NSUInteger)length];
}
static NSData* ufr_gamepad_managed_bytes(Il2CppObject* object)
{
    auto objectClass = (Il2CppClass*(*)(Il2CppObject*))dlsym(RTLD_DEFAULT, "il2cpp_object_get_class");
    auto length = (uintptr_t(*)(Il2CppObject*))dlsym(RTLD_DEFAULT, "il2cpp_array_length");
    auto elementSize = (int32_t(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_array_element_size");
    auto header = (uintptr_t(*)(void))dlsym(RTLD_DEFAULT, "il2cpp_array_object_header_size");
    if (!object || !objectClass || !length || !elementSize || !header || elementSize(objectClass(object)) != 1) return nil;
    uintptr_t bytes = length(object), offset = header();
    if (!bytes || bytes > 4 * 1024 * 1024 || offset < 16 || offset > 256) return nil;
    std::vector<UFRRegion> regions;
    if (!ufr_regions(object, offset + bytes, regions)) return nil;
    return [NSData dataWithBytes:(uint8_t*)object + offset length:bytes];
}
static bool ufr_gamepad_gacha_module(NSString* path)
{
    if (!path || path.length > 512) return false;
    NSString* lower = path.lowercaseString;
    return [lower containsString:@"gacha"] || [lower containsString:@"recruit"];
}
using UFRLuaReader = const char*(*)(void*, void*, size_t*);
using UFRLuaLoadNative = int(*)(void*, UFRLuaReader, void*, const char*, const char*);
static UFRLuaLoadNative g_dsOriginalLuaLoadNative = nullptr;
static thread_local unsigned g_dsFixedLuaInspection = 0;
struct UFRLuaReadObservation {
    UFRLuaReader reader;
    void* data;
    NSMutableData* bytes;
    bool tooLarge = false;
};
static const char* ufr_gamepad_lua_observe_reader(void* state, void* data, size_t* length)
{
    auto* observation = (UFRLuaReadObservation*)data;
    const char* bytes = observation->reader(state, observation->data, length);
    if (bytes && *length && !observation->tooLarge) {
        if (*length > 4 * 1024 * 1024 || observation->bytes.length > 4 * 1024 * 1024 - *length)
            observation->tooLarge = true;
        else [observation->bytes appendBytes:bytes length:*length];
    }
    return bytes;
}
static const char* ufr_gamepad_lua_fixed_reader(void*, void* data, size_t* length)
{
    bool* supplied = (bool*)data;
    if (*supplied) { *length = 0; return nullptr; }
    *supplied = true;
    *length = strlen(kUFRGachaLuaInspection);
    return kUFRGachaLuaInspection;
}
static int ufr_gamepad_lua_native_load(void* state, UFRLuaReader reader, void* data, const char* name, const char* mode)
{
    // This client's generic buffer reader runs every chunk through its asset
    // decoder. Supply only our compiled, fixed inspection chunk directly while
    // inside its managed DoString call. All game chunks keep their own reader.
    if (g_dsFixedLuaInspection && name && !strcmp(name, "@ufr-readonly-gacha-inspect")) {
        bool supplied = false;
        return g_dsOriginalLuaLoadNative(state, ufr_gamepad_lua_fixed_reader, &supplied, name, mode);
    }
    NSString* module = name ? [[NSString alloc] initWithBytes:name length:strnlen(name, 513) encoding:NSUTF8StringEncoding] : nil;
    if (!reader || !ufr_gamepad_gacha_module(module)) return g_dsOriginalLuaLoadNative(state, reader, data, name, mode);
    UFRLuaReadObservation observation{reader, data, [NSMutableData data]};
    int result = g_dsOriginalLuaLoadNative(state, ufr_gamepad_lua_observe_reader, &observation, name, mode);
    static std::atomic<unsigned> next{0};
    if (!observation.tooLarge && observation.bytes.length) {
        unsigned index = next.fetch_add(1);
        if (index < 64) {
            NSString* base = [NSString stringWithFormat:@"ufr-gacha-decoded-%03u", index];
            NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:[base stringByAppendingString:@".bytes"]];
            [observation.bytes writeToFile:path atomically:YES];
            [module writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:[base stringByAppendingString:@".name.txt"]]
                    atomically:YES encoding:NSUTF8StringEncoding error:nullptr];
            ULog("[HID-lua] decoded observation source=%s bytes=%zu loadResult=%d saved=%s", module.UTF8String,
                 (size_t)observation.bytes.length, result, path.UTF8String);
        }
    }
    return result;
}
static void ufr_gamepad_capture_lua(Il2CppObject* module, Il2CppObject* bytes)
{
    NSString* name = ufr_gamepad_managed_string(module, 512);
    if (!ufr_gamepad_gacha_module(name)) return;
    NSData* data = ufr_gamepad_managed_bytes(bytes);
    if (!data) return;
    static std::atomic<unsigned> next{0};
    unsigned index = next.fetch_add(1);
    if (index >= 64) return;
    NSString* base = [NSString stringWithFormat:@"ufr-gacha-source-%03u", index];
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:[base stringByAppendingString:@".bytes"]];
    [data writeToFile:path atomically:YES];
    [name writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:[base stringByAppendingString:@".name.txt"]]
           atomically:YES encoding:NSUTF8StringEncoding error:nullptr];
    ULog("[HID-lua] read-only source=%s bytes=%zu saved=%s", name.UTF8String, (size_t)data.length, path.UTF8String);
}
using UFRLuaLoad = Il2CppObject*(*)(void*, Il2CppObject*, const MethodInfo*);
static UFRLuaLoad g_dsOriginalLuaLoad = nullptr;
static Il2CppObject* ufr_gamepad_lua_load(void* instance, Il2CppObject* module, const MethodInfo* method)
{
    Il2CppObject* bytes = g_dsOriginalLuaLoad(instance, module, method);
    ufr_gamepad_capture_lua(module, bytes);
    return bytes;
}
static void ufr_gamepad_lua_probe_install()
{
    if (!g_dsDesktopCompat) return;
    if (g_dsOriginalLuaLoad && g_dsOriginalLuaLoadNative) return;
    const char* assembly = "?";
    Il2CppClass* manager = ufr_find_loaded_class("Beyond.Lua", "LuaManager", &assembly);
    if (!g_dsOriginalLuaLoad)
        ufr_gamepad_hook(ufr_gamepad_method(manager, "LoadLua", 29, {14}), (void*)ufr_gamepad_lua_load,
                         (void**)&g_dsOriginalLuaLoad, "LuaManager.LoadLua (gacha source observation)");
    void* native = dlsym(RTLD_DEFAULT, "lua_load");
    if (native && !g_dsOriginalLuaLoadNative)
        ufr_trace_entry(native, (void*)ufr_gamepad_lua_native_load, (void**)&g_dsOriginalLuaLoadNative,
                        "lua_load (decoded gacha observation)");
}
static void ufr_gamepad_inspect_lua()
{
    if (!g_dsLuaInspectRequested.exchange(false, std::memory_order_acq_rel)) return;
    // Source observation belongs to the explicit diagnostic request. Normal
    // controller support must not hook Lua loading or keep creating dump files.
    ufr_gamepad_lua_probe_install();
    const char* assembly = "?";
    Il2CppClass* managerClass = ufr_find_loaded_class("Beyond.Lua", "LuaManager", &assembly);
    Il2CppClass* envClass = ufr_find_loaded_class("XLua", "LuaEnv", &assembly);
    auto stringNew = (Il2CppObject*(*)(const char*))dlsym(RTLD_DEFAULT, "il2cpp_string_new");
    Il2CppObject* manager = ufr_gamepad_invoke(ufr_gamepad_method(managerClass, "get_instance", 18, {}, true), nullptr);
    Il2CppObject* env = manager ? ufr_gamepad_invoke(ufr_gamepad_method(managerClass, "get_luaEnv", 18, {}), manager) : nullptr;
    const MethodInfo* run = ufr_gamepad_method(envClass, "DoString", 29, {14,14,18});
    if (!env || !run || !stringNew) { ULog("[HID-lua] existing Lua environment / verified DoString signature unavailable"); return; }
    Il2CppObject* chunk = stringNew(kUFRGachaLuaInspection);
    Il2CppObject* name = stringNew("@ufr-readonly-gacha-inspect");
    void* arguments[] = {chunk, name, nullptr};
    Il2CppObject* exception = nullptr;
    ++g_dsFixedLuaInspection;
    Il2CppObject* result = f_runtime_invoke(run, env, arguments, &exception);
    --g_dsFixedLuaInspection;
    if (!result || exception) {
        char message[2048]{};
        auto format = (void(*)(Il2CppObject*, char*, int))dlsym(RTLD_DEFAULT, "il2cpp_format_exception");
        if (exception && format) format(exception, message, sizeof(message));
        ULog("[HID-lua] read-only inspection failed result=%p exception=%p detail=%s", result, exception, message);
        return;
    }
    const MethodInfo* getValue = ufr_gamepad_method(ufr_find_loaded_class("System", "Array", &assembly), "GetValue", 28, {8});
    if (!getValue) { ULog("[HID-lua] result array accessor unavailable"); return; }
    int32_t index = 0; void* valueArguments[] = {&index};
    Il2CppObject* text = f_runtime_invoke(getValue, result, valueArguments, &exception);
    auto objectClass = (Il2CppClass*(*)(Il2CppObject*))dlsym(RTLD_DEFAULT, "il2cpp_object_get_class");
    if (!text || exception || !objectClass || objectClass(text) != ufr_find_loaded_class("System", "String", &assembly)) {
        ULog("[HID-lua] result is not a managed string"); return;
    }
    NSString* report = ufr_gamepad_managed_string(text);
    if (!report) return;
    [report writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-gacha-lua.txt"]
            atomically:YES encoding:NSUTF8StringEncoding error:nullptr];
    ULog("[HID-lua] read-only module/function inspection saved bytes=%zu", (size_t)[report lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
    const MethodInfo* exists = ufr_gamepad_method(managerClass, "IsLuaFileExist", 2, {14});
    const MethodInfo* load = ufr_gamepad_method(managerClass, "LoadLua", 29, {14});
    if (!exists || !load) return;
    unsigned files = 0;
    NSMutableSet<NSString*>* paths = [NSMutableSet set];
    for (NSString* line in [report componentsSeparatedByString:@"\n"]) {
        NSArray<NSString*>* columns = [line componentsSeparatedByString:@"\t"];
        if (columns.count == 2 && [columns[0] isEqualToString:@"MODULE"]) [paths addObject:columns[1]];
        if (columns.count >= 3 && [columns[0] isEqualToString:@"FUNCTION"] && [columns[2] hasPrefix:@"@"]) [paths addObject:[columns[2] substringFromIndex:1]];
    }
    for (NSString* path in paths) {
        if (files >= 24 || !ufr_gamepad_gacha_module(path)) continue;
        Il2CppObject* argument = stringNew(path.UTF8String); void* parameters[] = {argument};
        Il2CppObject* found = f_runtime_invoke(exists, manager, parameters, &exception);
        void* value = found && !exception && f_object_unbox ? f_object_unbox(found) : nullptr;
        if (!value || !*(bool*)value) continue;
        Il2CppObject* bytes = f_runtime_invoke(load, manager, parameters, &exception);
        if (bytes && !exception) { if (!g_dsOriginalLuaLoad) ufr_gamepad_capture_lua(argument, bytes); ++files; }
    }
    ULog("[HID-lua] read-only existing gacha sources loaded=%u", files);
}
