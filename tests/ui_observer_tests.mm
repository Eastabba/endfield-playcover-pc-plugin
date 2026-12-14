#define UFR_TESTING 1
#include "../UnityFPSResolutionUnlocker.mm"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <type_traits>

using namespace UFRUIObserverV1;

static void Check(bool condition, const char* message) {
    if (condition) return;
    fprintf(stderr, "FAIL %s\n", message);
    exit(1);
}
static const MethodInfo* MethodInfoFixture(uintptr_t value) {
    return reinterpret_cast<const MethodInfo*>(value);
}
static uintptr_t MethodID(const MethodInfo* method) {
    return reinterpret_cast<uintptr_t>(method);
}

struct FakeString {
    int32_t length = 0;
    std::array<uint16_t, 128> chars{};
};
static FakeString MakeString(const char* value) {
    FakeString result;
    if (!value) return result;
    result.length = (int32_t)strlen(value);
    const int32_t bounded = std::min<int32_t>(result.length, (int32_t)result.chars.size() - 1);
    for (int32_t i = 0; i < bounded; ++i) result.chars[(size_t)i] = (uint8_t)value[i];
    return result;
}

enum class Kind : uintptr_t { Image = 1, Sprite = 2, Texture = 3, GameObject = 4, Type = 5 };
struct FakeHeader {
    Kind kind = Kind::Image;
    FakeString name;
};
struct FakeTexture {
    FakeHeader header;
    int32_t width = 0, height = 0, mips = 1, loadedMip = 0;
};
struct FakeSprite {
    FakeHeader header;
    FakeTexture* texture = nullptr;
    RectValue rect{};
    RectValue textureRect{};
    Vector2Value pivot{0.5f, 0.5f};
    Vector4Value border{};
    float pixelsPerUnit = 100;
};
struct FakeGameObject {
    FakeHeader header;
    bool activeInHierarchy = true;
};
struct FakeImage {
    FakeHeader header;
    FakeSprite* sprite = nullptr;
    FakeSprite* overrideSprite = nullptr;
    FakeSprite* activeSprite = nullptr;
    FakeTexture* mainTexture = nullptr;
    FakeTexture* runtimeAtlasTexture = nullptr;
    FakeGameObject* gameObject = nullptr;
    bool activeAndEnabled = true;
    bool enabled = true;
    bool packIntoRuntimeAtlas = false;
    bool enableRuntimeAtlas = false;
    int32_t atlasHandleId = 0;
};

struct FakeArray {
    std::array<uint8_t, 32> header{};
    size_t count = 0;
    std::array<Il2CppObject*, 8> objects{};
};

static FakeArray array;
static FakeString typeName = MakeString("type");
static std::array<Il2CppObject*, 1> typeObject{{reinterpret_cast<Il2CppObject*>(&typeName)}};
static int heldRoots = 0;
static int releases = 0;
static bool enumerationException = false;
static std::array<uint8_t, 64> box{};

template <typename T>
static Il2CppObject* BoxValue(const T& value) {
    static_assert(sizeof(T) <= box.size(), "fixture box is too small");
    memcpy(box.data(), &value, sizeof(value));
    return reinterpret_cast<Il2CppObject*>(box.data());
}
static FakeHeader* HeaderFixture(Il2CppObject* object) {
    return reinterpret_cast<FakeHeader*>(object);
}
static int32_t StringLength(Il2CppObject* object) {
    return reinterpret_cast<FakeString*>(object)->length;
}
static uint16_t* StringChars(Il2CppObject* object) {
    return reinterpret_cast<FakeString*>(object)->chars.data();
}
static void* Unbox(Il2CppObject* object) { return object; }
static uint32_t Hold(Il2CppObject* object, bool) {
    if (!object) return 0;
    ++heldRoots;
    return (uint32_t)heldRoots;
}
static Il2CppObject* Held(uint32_t root) {
    return root == (uint32_t)heldRoots ? reinterpret_cast<Il2CppObject*>(&array) : nullptr;
}
static void Release(uint32_t root) {
    if (root) ++releases;
    heldRoots = 0;
}
static uintptr_t ArrayLength(Il2CppObject*) { return array.count; }
static uint32_t ArrayHeader() { return (uint32_t)offsetof(FakeArray, objects); }
static const Il2CppType* ClassType(Il2CppClass*) { return reinterpret_cast<const Il2CppType*>(0x100); }
static Il2CppObject* TypeObject(const Il2CppType*) { return typeObject[0]; }
static Il2CppClass* ObjectClass(Il2CppObject* object) {
    return reinterpret_cast<Il2CppClass*>((uintptr_t)HeaderFixture(object)->kind);
}
static bool ClassIsAssignableFrom(Il2CppClass* base, Il2CppClass* derived) {
    return base == derived;
}
static const char* ClassName(Il2CppClass* cls) {
    switch ((uintptr_t)cls) {
        case (uintptr_t)Kind::Image: return "UIImage";
        case (uintptr_t)Kind::Sprite: return "Sprite";
        case (uintptr_t)Kind::Texture: return "Texture2D";
        case (uintptr_t)Kind::GameObject: return "GameObject";
        default: return "Object";
    }
}
static const char* ClassNamespace(Il2CppClass* cls) {
    return (uintptr_t)cls == (uintptr_t)Kind::Image ? "Beyond.UI" : "UnityEngine";
}

static Il2CppObject* Invoke(const MethodInfo* method, void* self, void**,
                            Il2CppObject** exception) {
    *exception = nullptr;
    const uintptr_t id = MethodID(method);
    if (id == 160) {
        if (enumerationException) {
            *exception = reinterpret_cast<Il2CppObject*>(0x1);
            return nullptr;
        }
        return reinterpret_cast<Il2CppObject*>(&array);
    }
    auto* image = reinterpret_cast<FakeImage*>(self);
    auto* sprite = reinterpret_cast<FakeSprite*>(self);
    auto* texture = reinterpret_cast<FakeTexture*>(self);
    auto* gameObject = reinterpret_cast<FakeGameObject*>(self);
    switch (id) {
        case 101: return reinterpret_cast<Il2CppObject*>(image->activeSprite);
        case 102: return reinterpret_cast<Il2CppObject*>(image->overrideSprite);
        case 103: return reinterpret_cast<Il2CppObject*>(image->sprite);
        case 104: return reinterpret_cast<Il2CppObject*>(image->mainTexture);
        case 105: return BoxValue(image->packIntoRuntimeAtlas);
        case 106: return BoxValue(image->atlasHandleId);
        case 107: return BoxValue(image->enableRuntimeAtlas);
        case 108: return reinterpret_cast<Il2CppObject*>(image->runtimeAtlasTexture);
        case 109: return BoxValue(image->activeAndEnabled);
        case 110: return BoxValue(image->enabled);
        case 111: return reinterpret_cast<Il2CppObject*>(image->gameObject);
        case 112: return BoxValue(gameObject->activeInHierarchy);
        case 113: return reinterpret_cast<Il2CppObject*>(&HeaderFixture(reinterpret_cast<Il2CppObject*>(self))->name);
        case 114: return reinterpret_cast<Il2CppObject*>(sprite->texture);
        case 115: return BoxValue(sprite->rect);
        case 116: return BoxValue(sprite->textureRect);
        case 117: return BoxValue(sprite->pivot);
        case 118: return BoxValue(sprite->border);
        case 119: return BoxValue(sprite->pixelsPerUnit);
        case 120: return BoxValue(texture->width);
        case 121: return BoxValue(texture->height);
        case 122: return BoxValue(texture->mips);
        case 123: return BoxValue(texture->loadedMip);
        default:
            *exception = reinterpret_cast<Il2CppObject*>(0x2);
            return nullptr;
    }
}

static Il2CppClass* FakeClass(Kind kind) {
    return reinterpret_cast<Il2CppClass*>((uintptr_t)kind);
}
static void InstallFixture() {
    api.image = FakeClass(Kind::Image);
    api.unityImage = FakeClass(Kind::Image);
    api.graphic = FakeClass(Kind::Image);
    api.behaviour = FakeClass(Kind::Image);
    api.component = FakeClass(Kind::Image);
    api.gameObject = FakeClass(Kind::GameObject);
    api.sprite = FakeClass(Kind::Sprite);
    api.texture = FakeClass(Kind::Texture);
    api.texture2D = FakeClass(Kind::Texture);
    api.object = FakeClass(Kind::Image);
    api.resources = FakeClass(Kind::Image);
    api.classType = ClassType;
    api.typeObject = TypeObject;
    api.arrayLength = ArrayLength;
    api.arrayHeader = ArrayHeader;
    api.hold = Hold;
    api.held = Held;
    api.release = Release;
    api.objectGetClass = ObjectClass;
    api.classIsAssignableFrom = ClassIsAssignableFrom;
    api.className = ClassName;
    api.classNamespace = ClassNamespace;
    api.find = MethodInfoFixture(160);
    api.activeSprite = MethodInfoFixture(101);
    api.overrideSprite = MethodInfoFixture(102);
    api.spriteGetter = MethodInfoFixture(103);
    api.mainTexture = MethodInfoFixture(104);
    api.packIntoRuntimeAtlas = MethodInfoFixture(105);
    api.atlasHandleId = MethodInfoFixture(106);
    api.enableRuntimeAtlas = MethodInfoFixture(107);
    api.runtimeAtlasTexture = MethodInfoFixture(108);
    api.isActiveAndEnabled = MethodInfoFixture(109);
    api.enabled = MethodInfoFixture(110);
    api.getGameObject = MethodInfoFixture(111);
    api.activeInHierarchy = MethodInfoFixture(112);
    api.name = MethodInfoFixture(113);
    api.spriteTexture = MethodInfoFixture(114);
    api.spriteRect = MethodInfoFixture(115);
    api.spriteTextureRect = MethodInfoFixture(116);
    api.spritePivot = MethodInfoFixture(117);
    api.spriteBorder = MethodInfoFixture(118);
    api.spritePixelsPerUnit = MethodInfoFixture(119);
    api.textureWidth = MethodInfoFixture(120);
    api.textureHeight = MethodInfoFixture(121);
    api.textureMips = MethodInfoFixture(122);
    api.textureLoadedMip = MethodInfoFixture(123);
    f_runtime_invoke = Invoke;
    f_object_unbox = Unbox;
    f_string_length = StringLength;
    f_string_chars = StringChars;
    UFRUIObserverV1::fixtureAPIProvided = true;
}

static NSDictionary* Status() {
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-ui.status.json"];
    NSData* data = [NSData dataWithContentsOfFile:path];
    return data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr] : nil;
}

int main() { @autoreleasepool {
    FakeTexture hdTexture;
    hdTexture.header = {Kind::Texture, MakeString("bg_challenge_deco_right")};
    hdTexture.width = 2759;
    hdTexture.height = 1920;
    hdTexture.loadedMip = 0;

    FakeTexture atlasTexture;
    atlasTexture.header = {Kind::Texture, MakeString("runtime_atlas")};
    atlasTexture.width = 2048;
    atlasTexture.height = 2048;

    FakeSprite sprite;
    sprite.header = {Kind::Sprite, MakeString("bg_challenge_deco_right")};
    sprite.texture = &hdTexture;
    sprite.rect = {0, 0, 2759, 1920};
    sprite.textureRect = {0, 0, 2759, 1920};

    FakeGameObject gameObject;
    gameObject.header = {Kind::GameObject, MakeString("ChallengeBackground")};

    FakeImage active;
    active.header = {Kind::Image, MakeString("ChallengeImage")};
    active.sprite = &sprite;
    active.activeSprite = &sprite;
    active.mainTexture = &hdTexture;
    active.runtimeAtlasTexture = &atlasTexture;
    active.gameObject = &gameObject;
    active.packIntoRuntimeAtlas = true;
    active.enableRuntimeAtlas = true;
    active.atlasHandleId = 77;

    FakeImage inactive = active;
    inactive.header.name = MakeString("HiddenImage");
    inactive.activeAndEnabled = false;
    FakeImage overflow = active;
    overflow.header.name = MakeString("SecondVisibleImage");

    array.count = 3;
    array.objects[0] = reinterpret_cast<Il2CppObject*>(&active);
    array.objects[1] = reinterpret_cast<Il2CppObject*>(&inactive);
    array.objects[2] = reinterpret_cast<Il2CppObject*>(&overflow);
    UFRPCTexturesV1::pack.entries = @[@{
        @"name": @"bg_challenge_deco_right", @"width": @2759, @"height": @1920,
        @"mip_count": @1, @"format": @4, @"linear": @NO
    }];
    InstallFixture();
    setenv("UFR_UI", "1", 1);
    setenv("UFR_UI_SCAN_SLICE", "1", 1);
    setenv("UFR_UI_ROW_LIMIT", "1", 1);
    setenv("UFR_UI_SCAN_INTERVAL", "10", 1);
    setenv("UFR_UI_STATUS_INTERVAL", "1", 1);

    unlink([[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-ui.status.json"] fileSystemRepresentation]);
    ufr_ui_observer_tick();
    Check(UFRUIObserverV1::state.scanning && UFRUIObserverV1::state.scanNumber == 1,
          "first main-thread tick starts an asynchronous bounded scan");
    ufr_ui_observer_tick();
    Check(UFRUIObserverV1::state.rows.count == 1 && UFRUIObserverV1::state.inactiveObjects == 0,
          "first slice records only the active UI row");
    ufr_ui_observer_tick();
    Check(UFRUIObserverV1::state.inactiveObjects == 1 && UFRUIObserverV1::state.rows.count == 1,
          "inactive UI is counted without consuming the row budget");
    ufr_ui_observer_tick();
    Check(!UFRUIObserverV1::state.scanning && UFRUIObserverV1::state.limitReached,
          "row cap stops the scan and is reported as a limit");
    Check(heldRoots == 0 && releases == 1, "scan releases its strong managed-array root exactly once");

    NSDictionary* status = Status();
    Check([status[@"schema"] isEqual:@"ufr.ui-observer.status.v1"] &&
          [status[@"pid"] intValue] == getpid(), "status has process-scoped schema");
    NSArray* rows = status[@"objects"];
    Check(rows.count == 1, "status contains exactly the bounded active-image row");
    NSDictionary* row = rows.firstObject;
    Check([row[@"runtimeClass"] isEqual:@"Beyond.UI.UIImage"] &&
          [row[@"objectName"] isEqual:@"ChallengeImage"], "row records live class and object name");
    Check([row[@"activeSprite"][@"name"] isEqual:@"bg_challenge_deco_right"] &&
          [row[@"activeSprite"][@"texture"][@"width"] intValue] == 2759,
          "row records active Sprite geometry and source texture dimensions");
    Check([row[@"pcCandidates"][@"activeSprite"][@"name"] isEqual:@"bg_challenge_deco_right"] &&
          [row[@"pcCandidates"][@"activeSprite"][@"packOrigin"] isEqual:@"game-texture"],
          "row maps the active texture to the exact loaded PC pack entry");
    Check([row[@"enableRuntimeAtlas"] boolValue] && [row[@"packIntoRuntimeAtlas"] boolValue] &&
          [row[@"atlasHandleId"] intValue] == 77,
          "row records runtime-atlas state without changing it");
    Check([status[@"scan"][@"limitReached"] boolValue] &&
          [status[@"scan"][@"inactiveObjects"] intValue] == 1,
          "status explicitly separates coverage limits and inactive instances");

    const uint64_t scans = UFRUIObserverV1::state.scanNumber;
    ufr_ui_observer_tick();
    Check(UFRUIObserverV1::state.scanNumber == scans, "completed scan respects its minimum interval");
    setenv("UFR_UI", "0", 1);
    ufr_ui_observer_tick();
    Check(!UFRUIObserverV1::state.enabled && UFRUIObserverV1::state.scanNumber == scans,
          "disabling UFR_UI stops further managed scans");

    fprintf(stdout, "UI observer: filtered bounded scan, Sprite/atlas facts, PC mapping and cleanup: PASS\n");
    return 0;
}}
