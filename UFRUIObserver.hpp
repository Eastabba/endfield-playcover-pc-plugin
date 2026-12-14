// Read-only UI observation hooks and bounded lifecycle state.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

// Explicitly enabled, read-only observation of live Beyond.UI.UIImage objects.
// The scan runs on Unity's main thread in bounded slices and never calls a
// Sprite/Image setter or changes atlas state. Its purpose is to establish the
// live Image -> Sprite -> Texture mapping before any reversible UI binding is
// attempted.
namespace UFRUIObserverV1 {

struct RectValue {
    float x = 0, y = 0, width = 0, height = 0;
};
struct Vector2Value { float x = 0, y = 0; };
struct Vector4Value { float x = 0, y = 0, z = 0, w = 0; };

struct API {
    Il2CppClass* image = nullptr;
    Il2CppClass* unityImage = nullptr;
    Il2CppClass* graphic = nullptr;
    Il2CppClass* behaviour = nullptr;
    Il2CppClass* component = nullptr;
    Il2CppClass* gameObject = nullptr;
    Il2CppClass* sprite = nullptr;
    Il2CppClass* texture = nullptr;
    Il2CppClass* texture2D = nullptr;
    Il2CppClass* object = nullptr;
    Il2CppClass* resources = nullptr;

    const Il2CppType* (*classType)(Il2CppClass*) = nullptr;
    Il2CppObject* (*typeObject)(const Il2CppType*) = nullptr;
    uintptr_t (*arrayLength)(Il2CppObject*) = nullptr;
    uint32_t (*arrayHeader)(void) = nullptr;
    uint32_t (*hold)(Il2CppObject*, bool) = nullptr;
    Il2CppObject* (*held)(uint32_t) = nullptr;
    void (*release)(uint32_t) = nullptr;
    char* (*typeName)(const Il2CppType*) = nullptr;
    void (*freeName)(void*) = nullptr;
    bool (*typeIsByref)(const Il2CppType*) = nullptr;
    Il2CppClass* (*objectGetClass)(Il2CppObject*) = nullptr;
    bool (*classIsAssignableFrom)(Il2CppClass*, Il2CppClass*) = nullptr;
    const char* (*className)(Il2CppClass*) = nullptr;
    const char* (*classNamespace)(Il2CppClass*) = nullptr;

    const MethodInfo* find = nullptr;
    const MethodInfo* activeSprite = nullptr;
    const MethodInfo* overrideSprite = nullptr;
    const MethodInfo* spriteGetter = nullptr;
    const MethodInfo* mainTexture = nullptr;
    const MethodInfo* packIntoRuntimeAtlas = nullptr;
    const MethodInfo* atlasHandleId = nullptr;
    const MethodInfo* enableRuntimeAtlas = nullptr;
    const MethodInfo* runtimeAtlasTexture = nullptr;
    const MethodInfo* isActiveAndEnabled = nullptr;
    const MethodInfo* enabled = nullptr;
    const MethodInfo* getGameObject = nullptr;
    const MethodInfo* activeInHierarchy = nullptr;
    const MethodInfo* name = nullptr;
    const MethodInfo* spriteTexture = nullptr;
    const MethodInfo* spriteRect = nullptr;
    const MethodInfo* spriteTextureRect = nullptr;
    const MethodInfo* spritePivot = nullptr;
    const MethodInfo* spriteBorder = nullptr;
    const MethodInfo* spritePixelsPerUnit = nullptr;
    const MethodInfo* textureWidth = nullptr;
    const MethodInfo* textureHeight = nullptr;
    const MethodInfo* textureMips = nullptr;
    const MethodInfo* textureLoadedMip = nullptr;
};
static API api;

struct State {
    bool initialized = false;
    bool scanning = false;
    bool enabled = false;
    bool everEnabled = false;
    bool stopped = false;
    bool limitReached = false;
    bool objectLimitReached = false;
    uint32_t arrayRoot = 0;
    uintptr_t arrayHeader = 0;
    uintptr_t totalObjects = 0;
    uintptr_t cursor = 0;
    uintptr_t objectLimit = 0;
    uintptr_t rowLimit = 0;
    uint64_t scanNumber = 0;
    uint64_t completedScans = 0;
    uint64_t inspectedObjects = 0;
    uint64_t inactiveObjects = 0;
    uint64_t readErrors = 0;
    uint64_t pcCandidateReferences = 0;
    uint64_t statusWrites = 0;
    double scanStarted = 0;
    double lastScanFinished = 0;
    double nextScan = 0;
    double lastStatusWrite = -1000;
    NSString* initializationError = nil;
    NSString* lastError = nil;
    NSArray* rows = @[];
    NSArray* pcEntries = @[];
};
static State state;
static NSString* const statusFilename = @"ufr-ui.status.json";
#if defined(UFR_TESTING)
static bool fixtureAPIProvided = false;
#endif

static bool UIEnabled(void) {
    return cfg_integer("UFR_UI", 0, 0, 1) != 0;
}
static double UIScanInterval(void) {
    return cfg_number("UFR_UI_SCAN_INTERVAL", 60.0, 10.0, 900.0);
}
static double UIStatusInterval(void) {
    return cfg_number("UFR_UI_STATUS_INTERVAL", 5.0, 1.0, 60.0);
}
static uintptr_t UIScanSlice(void) {
    return (uintptr_t)cfg_integer("UFR_UI_SCAN_SLICE", 16, 1, 128);
}
static double UIScanBudgetMS(void) {
    return cfg_number("UFR_UI_SCAN_BUDGET_MS", 3.0, 1.0, 12.0);
}

static bool UIFinite(float value) { return std::isfinite(value); }
static id UIFloat(float value) { return UIFinite(value) ? (id)@(value) : (id)[NSNull null]; }

static bool UITypeIs(const Il2CppType* type, const char* expected) {
    if (!type || !api.typeName || !api.freeName) return false;
    char* value = api.typeName(type);
    const bool matches = value && expected && !strcmp(value, expected);
    if (value) api.freeName(value);
    return matches;
}

static const MethodInfo* UIMethod(Il2CppClass* cls, const char* name, bool isStatic,
                                  const char* returned,
                                  std::initializer_list<const char*> parameters = {}) {
    if (!cls || !name || !returned || !f_class_get_methods || !f_method_get_name ||
        !f_method_get_flags || !f_method_get_param_count || !f_method_get_return_type ||
        !f_method_get_param || !api.typeIsByref) return nullptr;
    void* iterator = nullptr;
    const MethodInfo* result = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        if (strcmp(f_method_get_name(method), name) ||
            f_method_get_param_count(method) != parameters.size()) continue;
        uint32_t implementation = 0;
        const bool methodStatic = (f_method_get_flags(method, &implementation) & 0x10) != 0;
        const Il2CppType* returnType = f_method_get_return_type(method);
        if (methodStatic != isStatic || !returnType || api.typeIsByref(returnType) ||
            !UITypeIs(returnType, returned)) continue;
        bool parametersMatch = true;
        uint32_t index = 0;
        for (const char* parameter : parameters) {
            const Il2CppType* type = f_method_get_param(method, index++);
            if (!type || api.typeIsByref(type) || !UITypeIs(type, parameter)) {
                parametersMatch = false;
                break;
            }
        }
        if (!parametersMatch) continue;
        if (result && result != method) return nullptr;
        result = method;
    }
    return result;
}

static NSString* UIClassValue(Il2CppClass* cls) {
    if (!cls || !api.className) return @"unknown";
    const char* name = api.className(cls);
    if (!name) return @"unknown";
    const char* namespc = api.classNamespace ? api.classNamespace(cls) : nullptr;
    if (namespc && *namespc)
        return [NSString stringWithFormat:@"%s.%s", namespc, name];
    return @(name);
}

static NSString* UIStringValue(Il2CppObject* object, NSUInteger maximum = 256) {
    if (!object || !f_string_length || !f_string_chars) return nil;
    const int32_t length = f_string_length(object);
    if (length <= 0) return @"";
    const NSUInteger bounded = std::min<NSUInteger>((NSUInteger)length, maximum);
    const uint16_t* chars = f_string_chars(object);
    if (!chars) return nil;
    NSString* value = [[NSString alloc] initWithCharacters:chars length:bounded];
    if (!value) return nil;
    return (NSUInteger)length > bounded ? [value stringByAppendingString:@"…"] : value;
}

static Il2CppObject* UIInvokeObject(const MethodInfo* method, Il2CppObject* self, bool& success) {
    success = false;
    if (!method || !f_runtime_invoke) return nullptr;
    Il2CppObject* exception = nullptr;
    Il2CppObject* result = f_runtime_invoke(method, self, nullptr, &exception);
    if (exception) {
        if (state.scanning || state.everEnabled) ++state.readErrors;
        return nullptr;
    }
    success = true;
    return result;
}

template <typename T>
static bool UIInvokeValue(const MethodInfo* method, Il2CppObject* self, T& value) {
    bool success = false;
    Il2CppObject* boxed = UIInvokeObject(method, self, success);
    if (!success || !boxed || !f_object_unbox) return false;
    memcpy(&value, f_object_unbox(boxed), sizeof(value));
    return true;
}

static id UIBooleanValue(const MethodInfo* method, Il2CppObject* self) {
    bool value = false;
    return UIInvokeValue(method, self, value) ? (id)@(value) : (id)[NSNull null];
}
static id UIObjectName(Il2CppObject* object) {
    if (!object) return [NSNull null];
    bool success = false;
    Il2CppObject* value = UIInvokeObject(api.name, object, success);
    NSString* name = success ? UIStringValue(value) : nil;
    return name ?: (id)[NSNull null];
}

static NSDictionary* UIPcCandidate(NSString* textureName) {
    if (!textureName.length) return nil;
    NSString* original = [textureName hasPrefix:@"UFR_PC_"]
        ? [textureName substringFromIndex:7] : textureName;
    for (NSDictionary* entry in state.pcEntries) {
        if (![entry isKindOfClass:NSDictionary.class] ||
            ![entry[@"name"] isKindOfClass:NSString.class]) continue;
        if (![entry[@"name"] isEqualToString:original]) continue;
        NSMutableDictionary* mapped = [NSMutableDictionary dictionaryWithDictionary:@{
            @"name": entry[@"name"],
            @"packOrigin": [(NSString*)textureName hasPrefix:@"UFR_PC_"]
                ? @"plugin-replacement" : @"game-texture"
        }];
        for (NSString* key in @[@"width", @"height", @"mip_count", @"format", @"linear"])
            if (entry[key]) mapped[key] = entry[key];
        return mapped;
    }
    return nil;
}

static id UITextureValue(const MethodInfo* method, Il2CppObject* object) {
    bool success = false;
    Il2CppObject* texture = UIInvokeObject(method, object, success);
    if (!success || !texture) return [NSNull null];
    NSMutableDictionary* value = [NSMutableDictionary dictionaryWithDictionary:@{@"name": UIObjectName(texture)}];
    int32_t width = 0, height = 0, mips = 0, loadedMip = 0;
    value[@"width"] = UIInvokeValue(api.textureWidth, texture, width) ? (id)@(width) : (id)[NSNull null];
    value[@"height"] = UIInvokeValue(api.textureHeight, texture, height) ? (id)@(height) : (id)[NSNull null];
    value[@"mipCount"] = UIInvokeValue(api.textureMips, texture, mips) ? (id)@(mips) : (id)[NSNull null];
    Il2CppClass* runtimeClass = api.objectGetClass ? api.objectGetClass(texture) : nullptr;
    const bool isTexture2D = runtimeClass &&
        ((api.classIsAssignableFrom && api.classIsAssignableFrom(api.texture2D, runtimeClass)) ||
         runtimeClass == api.texture2D);
    value[@"loadedMipmapLevel"] = isTexture2D &&
        UIInvokeValue(api.textureLoadedMip, texture, loadedMip)
        ? (id)@(loadedMip) : (id)[NSNull null];
    NSString* name = value[@"name"];
    id candidate = [name isKindOfClass:NSString.class] ? UIPcCandidate(name) : nil;
    if (candidate) value[@"pcCandidate"] = candidate;
    return value;
}

static id UIRectValue(const MethodInfo* method, Il2CppObject* object) {
    RectValue rect;
    if (!UIInvokeValue(method, object, rect)) return [NSNull null];
    return @{@"x":UIFloat(rect.x), @"y":UIFloat(rect.y),
             @"width":UIFloat(rect.width), @"height":UIFloat(rect.height)};
}
static id UIVector2Value(const MethodInfo* method, Il2CppObject* object) {
    Vector2Value value;
    if (!UIInvokeValue(method, object, value)) return [NSNull null];
    return @{@"x":UIFloat(value.x), @"y":UIFloat(value.y)};
}
static id UIVector4Value(const MethodInfo* method, Il2CppObject* object) {
    Vector4Value value;
    if (!UIInvokeValue(method, object, value)) return [NSNull null];
    return @{@"x":UIFloat(value.x), @"y":UIFloat(value.y),
             @"z":UIFloat(value.z), @"w":UIFloat(value.w)};
}

static id UISpriteValue(const MethodInfo* method, Il2CppObject* image) {
    bool success = false;
    Il2CppObject* sprite = UIInvokeObject(method, image, success);
    if (!success || !sprite) return [NSNull null];
    NSMutableDictionary* value = [NSMutableDictionary dictionaryWithDictionary:@{
        @"name": UIObjectName(sprite),
        @"texture": UITextureValue(api.spriteTexture, sprite),
        @"rect": UIRectValue(api.spriteRect, sprite),
        @"textureRect": UIRectValue(api.spriteTextureRect, sprite),
        @"pivot": UIVector2Value(api.spritePivot, sprite),
        @"border": UIVector4Value(api.spriteBorder, sprite)
    }];
    float pixelsPerUnit = 0;
    value[@"pixelsPerUnit"] = UIInvokeValue(api.spritePixelsPerUnit, sprite, pixelsPerUnit)
        ? UIFloat(pixelsPerUnit) : (id)[NSNull null];
    id texture = value[@"texture"];
    if ([texture isKindOfClass:NSDictionary.class] && texture[@"pcCandidate"])
        value[@"pcCandidate"] = texture[@"pcCandidate"];
    return value;
}

static NSDictionary* UIRow(Il2CppObject* image, uintptr_t index) {
    NSMutableDictionary* row = [NSMutableDictionary dictionaryWithDictionary:@{
        @"index": @(index),
        @"runtimeClass": UIClassValue(api.objectGetClass ? api.objectGetClass(image) : api.image),
        @"objectName": UIObjectName(image),
        @"isActiveAndEnabled": UIBooleanValue(api.isActiveAndEnabled, image),
        @"enabled": UIBooleanValue(api.enabled, image),
        @"activeSprite": UISpriteValue(api.activeSprite, image),
        @"overrideSprite": UISpriteValue(api.overrideSprite, image),
        @"sprite": UISpriteValue(api.spriteGetter, image),
        @"mainTexture": UITextureValue(api.mainTexture, image),
        @"packIntoRuntimeAtlas": UIBooleanValue(api.packIntoRuntimeAtlas, image),
        @"enableRuntimeAtlas": UIBooleanValue(api.enableRuntimeAtlas, image),
        @"runtimeAtlasTexture": UITextureValue(api.runtimeAtlasTexture, image)
    }];
    int32_t atlasHandleId = 0;
    row[@"atlasHandleId"] = UIInvokeValue(api.atlasHandleId, image, atlasHandleId)
        ? (id)@(atlasHandleId) : (id)[NSNull null];

    bool objectSuccess = false;
    Il2CppObject* gameObject = UIInvokeObject(api.getGameObject, image, objectSuccess);
    row[@"gameObjectName"] = objectSuccess && gameObject ? UIObjectName(gameObject) : (id)[NSNull null];
    row[@"activeInHierarchy"] = objectSuccess && gameObject
        ? UIBooleanValue(api.activeInHierarchy, gameObject) : (id)[NSNull null];

    NSMutableDictionary* candidates = [NSMutableDictionary dictionary];
    for (NSString* slot in @[@"activeSprite", @"mainTexture", @"runtimeAtlasTexture"]) {
        id value = row[slot];
        id candidate = nil;
        if ([value isKindOfClass:NSDictionary.class]) candidate = value[@"pcCandidate"];
        if (candidate) {
            candidates[slot] = candidate;
            ++state.pcCandidateReferences;
        }
    }
    if (candidates.count) row[@"pcCandidates"] = candidates;
    return row;
}

static void UIReleaseArray(void) {
    if (state.arrayRoot && api.release) api.release(state.arrayRoot);
    state.arrayRoot = 0;
    state.arrayHeader = 0;
}

static void UIWriteStatus(bool force = false) {
    const double now = since_start();
    if (!force && state.lastStatusWrite >= 0 && now - state.lastStatusWrite < UIStatusInterval()) return;
    NSMutableSet* methodNames = [NSMutableSet set];
    const std::pair<const char*, const MethodInfo*> methods[] = {
        {"find", api.find}, {"activeSprite", api.activeSprite}, {"overrideSprite", api.overrideSprite},
        {"sprite", api.spriteGetter}, {"mainTexture", api.mainTexture},
        {"packIntoRuntimeAtlas", api.packIntoRuntimeAtlas}, {"atlasHandleId", api.atlasHandleId},
        {"enableRuntimeAtlas", api.enableRuntimeAtlas}, {"runtimeAtlasTexture", api.runtimeAtlasTexture},
        {"isActiveAndEnabled", api.isActiveAndEnabled}, {"enabled", api.enabled},
        {"gameObject", api.getGameObject}, {"activeInHierarchy", api.activeInHierarchy},
        {"objectName", api.name}, {"spriteTexture", api.spriteTexture},
        {"spriteRect", api.spriteRect}, {"spriteTextureRect", api.spriteTextureRect},
        {"spritePivot", api.spritePivot}, {"spriteBorder", api.spriteBorder},
        {"spritePixelsPerUnit", api.spritePixelsPerUnit}, {"textureWidth", api.textureWidth},
        {"textureHeight", api.textureHeight}, {"textureMips", api.textureMips},
        {"textureLoadedMip", api.textureLoadedMip}
    };
    for (const auto& method : methods) if (method.second) [methodNames addObject:@(method.first)];
    NSDictionary* status = @{
        @"schema": @"ufr.ui-observer.status.v1",
        @"pid": @(getpid()),
        @"sourceSHA256": @UFR_BUILD_SOURCE_SHA,
        @"enabled": @(state.enabled),
        @"initialized": @(state.initialized),
        @"scanning": @(state.scanning),
        @"initializationError": state.initializationError ?: @"",
        @"lastError": state.lastError ?: @"",
        @"reader": @{
            @"availableMethods": methodNames.allObjects,
            @"readErrors": @(state.readErrors),
            @"scanSliceObjects": @(UIScanSlice()),
            @"scanBudgetMilliseconds": @(UIScanBudgetMS()),
            @"rowLimit": @(state.rowLimit),
            @"objectLimit": @(state.objectLimit)
        },
        @"scan": @{
            @"number": @(state.scanNumber), @"completedScans": @(state.completedScans),
            @"startedAtSeconds": @(state.scanStarted),
            @"lastFinishedAtSeconds": @(state.lastScanFinished),
            @"nextAtSeconds": @(state.nextScan),
            @"intervalSeconds": @(UIScanInterval()),
            @"totalObjects": @(state.totalObjects), @"cursor": @(state.cursor),
            @"inspectedObjects": @(state.inspectedObjects),
            @"inactiveObjects": @(state.inactiveObjects),
            @"rows": @(state.rows.count),
            @"pcCandidateReferences": @(state.pcCandidateReferences),
            @"limitReached": @(state.limitReached),
            @"objectLimitReached": @(state.objectLimitReached)
        },
        @"objects": state.rows,
        @"interpretation": @"Read-only live Beyond.UI.UIImage observations. Active Sprite, override Sprite, Sprite geometry, main texture and atlas facts are recorded without mutation. A texture name match maps to the currently loaded PC pack entry but does not prove a UI bind, shader sampling, GPU draw, visibility or pixel improvement."
    };
    NSData* json = [NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nullptr];
    if (!json) {
        state.lastError = @"ui-status-json-serialization-failed";
        return;
    }
    NSDataWritingOptions options = NSDataWritingAtomic;
    NSURL* directory = [NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES];
    NSURL* target = [directory URLByAppendingPathComponent:statusFilename isDirectory:NO];
    NSError* error = nil;
    if (![json writeToURL:target options:options error:&error]) {
        state.lastError = error.localizedDescription ?: @"ui-status-write-failed";
        return;
    }
    state.lastStatusWrite = now;
    ++state.statusWrites;
}

static void UIFinishScan(NSString* error = nil) {
    UIReleaseArray();
    state.scanning = false;
    state.lastScanFinished = since_start();
    state.nextScan = state.lastScanFinished + UIScanInterval();
    if (error) state.lastError = [error copy];
    else { state.lastError = nil; ++state.completedScans; }
    UIWriteStatus(true);
}

static void UIBeginScan(void) {
    state.scanning = true;
    state.scanStarted = since_start();
    state.totalObjects = 0;
    state.cursor = 0;
    state.inspectedObjects = 0;
    state.inactiveObjects = 0;
    state.readErrors = 0;
    state.pcCandidateReferences = 0;
    state.limitReached = false;
    state.objectLimitReached = false;
    state.rows = @[];
    state.lastError = nil;
    ++state.scanNumber;
    state.objectLimit = (uintptr_t)cfg_integer("UFR_UI_MAX_OBJECTS", 4096, 1, 100000);
    state.rowLimit = (uintptr_t)cfg_integer("UFR_UI_ROW_LIMIT", 512, 1, 4096);

    const Il2CppType* imageType = api.classType ? api.classType(api.image) : nullptr;
    Il2CppObject* typeObject = imageType && api.typeObject ? api.typeObject(imageType) : nullptr;
    if (!typeObject) { UIFinishScan(@"UIImage-type-object-unavailable"); return; }
    void* arguments[] = {typeObject};
    Il2CppObject* exception = nullptr;
    Il2CppObject* array = f_runtime_invoke(api.find, nullptr, arguments, &exception);
    if (exception || !array) { UIFinishScan(@"UIImage-enumeration-failed"); return; }
    const uintptr_t count = api.arrayLength(array);
    const uintptr_t header = api.arrayHeader();
    std::vector<UFRRegion> regions;
    if (count > 100000 || header < 16 || header > 256 || header % alignof(void*) ||
        reinterpret_cast<uintptr_t>(array) % alignof(void*) ||
        !ufr_regions(array, header + count * sizeof(void*), regions)) {
        UIFinishScan(@"invalid-UIImage-array");
        return;
    }
    const uint32_t root = api.hold(array, true);
    if (!root) { UIFinishScan(@"UIImage-array-root-failed"); return; }
    state.arrayRoot = root;
    state.arrayHeader = header;
    state.totalObjects = count;
    UIWriteStatus(true);
    if (!count) UIFinishScan();
}

static void UIReadSlice(void) {
    if (!state.scanning) return;
    Il2CppObject* array = api.held(state.arrayRoot);
    if (!array) { UIFinishScan(@"UIImage-array-root-lost"); return; }
    auto objects = reinterpret_cast<Il2CppObject**>(reinterpret_cast<uint8_t*>(array) + state.arrayHeader);
    const double started = CFAbsoluteTimeGetCurrent();
    uintptr_t processed = 0;
    const uintptr_t slice = UIScanSlice();
    NSMutableArray* rows = [state.rows mutableCopy] ?: [NSMutableArray array];
    while (state.cursor < state.totalObjects && processed < slice &&
           state.inspectedObjects < state.objectLimit) {
        const uintptr_t index = state.cursor++;
        ++processed;
        ++state.inspectedObjects;
        Il2CppObject* image = objects[index];
        if (!image) { ++state.inactiveObjects; continue; }
        bool active = true;
        const bool activeKnown = UIInvokeValue(api.isActiveAndEnabled, image, active);
        if (activeKnown && !active) { ++state.inactiveObjects; continue; }
        if (rows.count < state.rowLimit) [rows addObject:UIRow(image, index)];
        else state.limitReached = true;
        if ((CFAbsoluteTimeGetCurrent() - started) * 1000.0 >= UIScanBudgetMS()) break;
    }
    state.rows = rows;
    if (state.inspectedObjects >= state.objectLimit && state.cursor < state.totalObjects)
        state.objectLimitReached = true;
    if (state.cursor >= state.totalObjects || state.objectLimitReached) {
        UIFinishScan();
        return;
    }
    UIWriteStatus();
}

static void UIStop(void) {
    if (!state.everEnabled && !state.arrayRoot && !state.scanning) return;
    UIReleaseArray();
    state.scanning = false;
    state.enabled = false;
    state.stopped = true;
    state.nextScan = since_start() + UIScanInterval();
}

static bool UIInitialize(void) {
#if defined(UFR_TESTING)
    if (fixtureAPIProvided) {
        state.initialized = true;
        state.initializationError = nil;
        state.lastError = nil;
        state.nextScan = since_start();
        return true;
    }
#endif
    api.classType = (decltype(api.classType))dlsym(RTLD_DEFAULT, "il2cpp_class_get_type");
    api.typeObject = (decltype(api.typeObject))dlsym(RTLD_DEFAULT, "il2cpp_type_get_object");
    api.arrayLength = (decltype(api.arrayLength))dlsym(RTLD_DEFAULT, "il2cpp_array_length");
    api.arrayHeader = (decltype(api.arrayHeader))dlsym(RTLD_DEFAULT, "il2cpp_array_object_header_size");
    api.hold = (decltype(api.hold))dlsym(RTLD_DEFAULT, "il2cpp_gchandle_new");
    api.held = (decltype(api.held))dlsym(RTLD_DEFAULT, "il2cpp_gchandle_get_target");
    api.release = (decltype(api.release))dlsym(RTLD_DEFAULT, "il2cpp_gchandle_free");
    api.typeName = (decltype(api.typeName))dlsym(RTLD_DEFAULT, "il2cpp_type_get_name");
    api.freeName = (decltype(api.freeName))dlsym(RTLD_DEFAULT, "il2cpp_free");
    api.typeIsByref = (decltype(api.typeIsByref))dlsym(RTLD_DEFAULT, "il2cpp_type_is_byref");
    api.objectGetClass = (decltype(api.objectGetClass))dlsym(RTLD_DEFAULT, "il2cpp_object_get_class");
    api.classIsAssignableFrom = (decltype(api.classIsAssignableFrom))dlsym(RTLD_DEFAULT, "il2cpp_class_is_assignable_from");
    api.className = (decltype(api.className))dlsym(RTLD_DEFAULT, "il2cpp_class_get_name");
    api.classNamespace = (decltype(api.classNamespace))dlsym(RTLD_DEFAULT, "il2cpp_class_get_namespace");

    const char* assembly = "?";
    api.image = ufr_find_loaded_class("Beyond.UI", "UIImage", &assembly);
    api.unityImage = ufr_find_loaded_class("UnityEngine.UI", "Image", &assembly);
    api.graphic = ufr_find_loaded_class("UnityEngine.UI", "Graphic", &assembly);
    api.behaviour = ufr_find_loaded_class("UnityEngine", "Behaviour", &assembly);
    api.component = ufr_find_loaded_class("UnityEngine", "Component", &assembly);
    api.gameObject = ufr_find_loaded_class("UnityEngine", "GameObject", &assembly);
    api.sprite = ufr_find_loaded_class("UnityEngine", "Sprite", &assembly);
    api.texture = ufr_find_loaded_class("UnityEngine", "Texture", &assembly);
    api.texture2D = ufr_find_loaded_class("UnityEngine", "Texture2D", &assembly);
    api.object = ufr_find_loaded_class("UnityEngine", "Object", &assembly);
    api.resources = ufr_find_loaded_class("UnityEngine", "Resources", &assembly);

    api.find = UIMethod(api.resources, "FindObjectsOfTypeAll", true, "UnityEngine.Object[]", {"System.Type"});
    api.activeSprite = UIMethod(api.unityImage, "get_activeSprite", false, "UnityEngine.Sprite");
    api.overrideSprite = UIMethod(api.unityImage, "get_overrideSprite", false, "UnityEngine.Sprite");
    api.spriteGetter = UIMethod(api.unityImage, "get_sprite", false, "UnityEngine.Sprite");
    api.mainTexture = UIMethod(api.image, "get_mainTexture", false, "UnityEngine.Texture");
    api.packIntoRuntimeAtlas = UIMethod(api.image, "get_packIntoRuntimeAtlas", false, "System.Boolean");
    api.atlasHandleId = UIMethod(api.image, "get_atlasHandleId", false, "System.Int32");
    api.enableRuntimeAtlas = UIMethod(api.graphic, "get_enableRuntimeAtlas", false, "System.Boolean");
    api.runtimeAtlasTexture = UIMethod(api.graphic, "get_runtimeAtlasTexture", false, "UnityEngine.Texture");
    api.isActiveAndEnabled = UIMethod(api.behaviour, "get_isActiveAndEnabled", false, "System.Boolean");
    api.enabled = UIMethod(api.behaviour, "get_enabled", false, "System.Boolean");
    api.getGameObject = UIMethod(api.component, "get_gameObject", false, "UnityEngine.GameObject");
    api.activeInHierarchy = UIMethod(api.gameObject, "get_activeInHierarchy", false, "System.Boolean");
    api.name = UIMethod(api.object, "get_name", false, "System.String");
    api.spriteTexture = UIMethod(api.sprite, "get_texture", false, "UnityEngine.Texture2D");
    api.spriteRect = UIMethod(api.sprite, "get_rect", false, "UnityEngine.Rect");
    api.spriteTextureRect = UIMethod(api.sprite, "get_textureRect", false, "UnityEngine.Rect");
    api.spritePivot = UIMethod(api.sprite, "get_pivot", false, "UnityEngine.Vector2");
    api.spriteBorder = UIMethod(api.sprite, "get_border", false, "UnityEngine.Vector4");
    api.spritePixelsPerUnit = UIMethod(api.sprite, "get_pixelsPerUnit", false, "System.Single");
    api.textureWidth = UIMethod(api.texture, "get_width", false, "System.Int32");
    api.textureHeight = UIMethod(api.texture, "get_height", false, "System.Int32");
    api.textureMips = UIMethod(api.texture, "get_mipmapCount", false, "System.Int32");
    api.textureLoadedMip = UIMethod(api.texture2D, "get_loadedMipmapLevel", false, "System.Int32");

    NSMutableArray* missing = [NSMutableArray array];
    const std::pair<const char*, bool> required[] = {
        {"Beyond.UI.UIImage", api.image != nullptr}, {"UnityEngine.Resources", api.resources != nullptr},
        {"FindObjectsOfTypeAll(System.Type)", api.find != nullptr},
        {"Image.activeSprite", api.activeSprite != nullptr}, {"Image.overrideSprite", api.overrideSprite != nullptr},
        {"Image.sprite", api.spriteGetter != nullptr}, {"UIImage.mainTexture", api.mainTexture != nullptr},
        {"UIImage.packIntoRuntimeAtlas", api.packIntoRuntimeAtlas != nullptr},
        {"UIImage.atlasHandleId", api.atlasHandleId != nullptr},
        {"Graphic.enableRuntimeAtlas", api.enableRuntimeAtlas != nullptr},
        {"Graphic.runtimeAtlasTexture", api.runtimeAtlasTexture != nullptr},
        {"Behaviour.isActiveAndEnabled", api.isActiveAndEnabled != nullptr},
        {"Component.gameObject", api.getGameObject != nullptr},
        {"GameObject.activeInHierarchy", api.activeInHierarchy != nullptr},
        {"Object.name", api.name != nullptr}, {"Sprite.texture", api.spriteTexture != nullptr},
        {"Sprite.rect", api.spriteRect != nullptr}, {"Sprite.textureRect", api.spriteTextureRect != nullptr},
        {"Sprite.pivot", api.spritePivot != nullptr}, {"Sprite.border", api.spriteBorder != nullptr},
        {"Sprite.pixelsPerUnit", api.spritePixelsPerUnit != nullptr},
        {"Texture.width", api.textureWidth != nullptr}, {"Texture.height", api.textureHeight != nullptr},
        {"Texture.mipmapCount", api.textureMips != nullptr},
        {"IL2CPP class/type factory", api.classType && api.typeObject},
        {"IL2CPP array access", api.arrayLength && api.arrayHeader},
        {"IL2CPP GC handles", api.hold && api.held && api.release},
        {"IL2CPP metadata names", api.typeName && api.freeName && api.typeIsByref}
    };
    for (const auto& item : required) if (!item.second) [missing addObject:@(item.first)];
    if (missing.count) {
        state.initializationError = [missing componentsJoinedByString:@", "];
        state.initialized = false;
        state.lastError = state.initializationError;
        return false;
    }
    state.initialized = true;
    state.initializationError = nil;
    state.lastError = nil;
    state.nextScan = since_start();
    return true;
}

static void SetPCEntries(NSArray* entries) {
    state.pcEntries = entries ?: @[];
}

static void Tick(void) {
    const bool enabled = UIEnabled();
    state.enabled = enabled;
    if (!enabled) {
        if (state.everEnabled) UIStop();
        return;
    }
    state.everEnabled = true;
    state.stopped = false;
#if !defined(UFR_TESTING)
    if (ufr_runtime_stopping() || since_start() < 10.0) return;
#else
    if (ufr_runtime_stopping()) return;
#endif
    if (!state.initialized && !UIInitialize()) {
        if (state.nextScan <= since_start()) {
            UIWriteStatus(true);
            state.nextScan = since_start() + UIScanInterval();
        }
        return;
    }
    if (state.scanning) UIReadSlice();
    else if (since_start() >= state.nextScan) UIBeginScan();
}

static void Stop(void) { UIStop(); }

} // namespace UFRUIObserverV1

static void ufr_ui_observer_tick(void) {
    UFRUIObserverV1::SetPCEntries(UFRPCTexturesV1::pack.entries);
    UFRUIObserverV1::Tick();
}
