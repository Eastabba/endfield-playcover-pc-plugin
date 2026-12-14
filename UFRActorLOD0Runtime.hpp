// Main-thread runtime bridge that discovers and updates verified LOD0 renderers.
#pragma once

#include "UFRActorLOD0.hpp"
#include "UFRActorLOD0Index.hpp"
#include "UFRActorLOD0Materials.hpp"

#include <deque>
#include <iterator>
#include <map>
#include <mach/mach_vm.h>
#include <type_traits>
#include <unordered_set>
#include <utility>

namespace UFRActorLOD0 {

inline constexpr size_t AssetInfoBytes = 80;

// Managed LOD value layout read during renderer discovery.
struct LODValue {
    float threshold;
    float fadeWidth;
    Il2CppObject* renderers;
};

// Resolved IL2CPP entry points used by the bounded runtime update.
struct RuntimeAPI {
    using Method = const MethodInfo*;
    UFRPCIL2CPP& il = ufr_pc_il2cpp();
    uintptr_t (*length)(Il2CppObject*) = nullptr;
    uint32_t (*headerSize)() = nullptr;
    int (*elementSize)(Il2CppClass*) = nullptr;
    Il2CppClass* (*elementClass)(Il2CppClass*) = nullptr;
    Il2CppClass* (*classFromType)(const Il2CppType*) = nullptr;
    int (*valueSize)(Il2CppClass*, uint32_t*) = nullptr;
    bool (*byref)(const Il2CppType*) = nullptr;
    bool (*assignable)(Il2CppClass*, Il2CppClass*) = nullptr;
    Il2CppObject* (*newArray)(Il2CppClass*, uintptr_t) = nullptr;
    void (*assignReference)(Il2CppObject*, void**, void*) = nullptr;
    size_t (*fieldOffset)(void*) = nullptr;

    Il2CppClass *object = nullptr, *component = nullptr, *transform = nullptr, *group = nullptr, *lod = nullptr, *renderer = nullptr,
                *smr = nullptr, *mesh = nullptr, *matrix = nullptr, *bundle = nullptr, *manager = nullptr,
                *manifest = nullptr, *handle = nullptr, *material = nullptr;
    Method findObjects = nullptr, name = nullptr, instanceID = nullptr, alive = nullptr, getTransform = nullptr,
           parent = nullptr, getComponent = nullptr, getChildren = nullptr, getRootBone = nullptr,
           getGameObject = nullptr, activeInHierarchy = nullptr,
           getLODs = nullptr, setLODs = nullptr, getMesh = nullptr, setMesh = nullptr,
           getBones = nullptr, setBones = nullptr, bindposes = nullptr, submeshes = nullptr, indexCount = nullptr,
           managerReady = nullptr, getManager = nullptr, getManifest = nullptr, manifestValid = nullptr,
           manifestLookup = nullptr, loadAsync = nullptr, assetValid = nullptr, assetDone = nullptr,
           assetError = nullptr, assetErrorCode = nullptr, assetGet = nullptr, assetDispose = nullptr,
           loadedBundles = nullptr, loadMaterial = nullptr, getMaterials = nullptr,
           setMaterials = nullptr, getShader = nullptr;
    uint32_t header = 0;
    size_t categoryOffset = 0, bundleVersionOffset = 0;
    void* cachedNative = nullptr;

    bool TypeIs(const Il2CppType* type, const char* expected) const
    {
        if (!type) return false;
        if (!expected) return byref(type);
        if (byref(type)) return false;
        char* actual = il.type_get_name(type);
        const bool match = actual && !std::strcmp(actual, expected);
        if (actual) il.runtime_free(actual);
        return match;
    }

    Method Find(Il2CppClass* cls, const char* method, bool isStatic, const char* result,
                std::initializer_list<const char*> args = {}) const
    {
        if (!cls) return nullptr;
        void* cursor = nullptr;
        Method selected = nullptr;
        while (auto entry = f_class_get_methods(cls, &cursor)) {
            if (std::strcmp(f_method_get_name(entry), method) || f_method_get_param_count(entry) != args.size())
                continue;
            uint32_t implementation = 0;
            if (((f_method_get_flags(entry, &implementation) & 0x10) != 0) != isStatic ||
                !TypeIs(f_method_get_return_type(entry), result)) continue;
            uint32_t i = 0;
            bool match = true;
            for (auto arg : args) {
                if (!TypeIs(f_method_get_param(entry, i++), arg)) { match = false; break; }
            }
            if (!match) continue;
            if (selected) return nullptr;
            selected = entry;
        }
        if (!selected) ULog("[ActorLOD0] unresolved method %s.%s", il.class_get_name(cls), method);
        return selected;
    }

    static Il2CppClass* Class(const char* image, const char* ns, const char* type)
    {
        auto* cls = get_class(image, ns, type);
        if (!cls) ULog("[ActorLOD0] unresolved class %s.%s in %s", ns, type, image);
        return cls;
    }

    bool Bind()
    {
        if (!il.ready || !il.type_get_name || !il.runtime_free || !il.class_get_nested_types ||
            !f_class_get_methods || !f_method_get_name || !f_method_get_flags || !f_method_get_param_count ||
            !f_method_get_param || !f_method_get_return_type || !f_object_unbox) return false;

#define UFR_LOD0_SYMBOL(field, symbol) \
        field = reinterpret_cast<decltype(field)>(dlsym(RTLD_DEFAULT, "il2cpp_" symbol)); \
        if (!field) { ULog("[ActorLOD0] missing il2cpp_%s", symbol); return false; }
        UFR_LOD0_SYMBOL(length, "array_length")
        UFR_LOD0_SYMBOL(headerSize, "array_object_header_size")
        UFR_LOD0_SYMBOL(elementSize, "array_element_size")
        UFR_LOD0_SYMBOL(elementClass, "class_get_element_class")
        UFR_LOD0_SYMBOL(classFromType, "class_from_il2cpp_type")
        UFR_LOD0_SYMBOL(valueSize, "class_value_size")
        UFR_LOD0_SYMBOL(byref, "type_is_byref")
        UFR_LOD0_SYMBOL(assignable, "class_is_assignable_from")
        UFR_LOD0_SYMBOL(newArray, "array_new")
        UFR_LOD0_SYMBOL(assignReference, "gc_wbarrier_set_field")
        UFR_LOD0_SYMBOL(fieldOffset, "field_get_offset")
#undef UFR_LOD0_SYMBOL
        header = headerSize();
        if (header != 32) return false;

        object = Class("UnityEngine.CoreModule", "UnityEngine", "Object");
        cachedNative = object ? il.class_get_field_from_name(object, "m_CachedPtr") : nullptr;
        component = Class("UnityEngine.CoreModule", "UnityEngine", "Component");
        auto* gameObject = Class("UnityEngine.CoreModule", "UnityEngine", "GameObject");
        transform = Class("UnityEngine.CoreModule", "UnityEngine", "Transform");
        group = Class("UnityEngine.CoreModule", "UnityEngine", "LODGroup");
        lod = Class("UnityEngine.CoreModule", "UnityEngine", "LOD");
        renderer = Class("UnityEngine.CoreModule", "UnityEngine", "Renderer");
        smr = Class("UnityEngine.CoreModule", "UnityEngine", "SkinnedMeshRenderer");
        mesh = Class("UnityEngine.CoreModule", "UnityEngine", "Mesh");
        matrix = Class("UnityEngine.CoreModule", "UnityEngine", "Matrix4x4");
        bundle = Class("UnityEngine.AssetBundleModule", "UnityEngine", "AssetBundle");
        auto* rm = Class("Common.Beyond", "Beyond.Resource", "ResourceManager");
        manager = Class("Common.Beyond", "Beyond.Resource.Runtime", "BundleResourceManager");
        manifest = Class("Common.Beyond", "Beyond.ManifestBinary", "RuntimeManifestBinary");
        handle = Class("Common.Beyond", "Beyond.Resource", "FAssetProxyHandle");
        if (!object || !component || !transform || !group || !lod || !renderer || !smr || !mesh ||
            !matrix || !rm || !manager || !manifest || !handle) return false;

        findObjects = Find(object, "FindObjectsByType", true, "UnityEngine.Object[]",
                          {"System.Type", "UnityEngine.FindObjectsInactive", "UnityEngine.FindObjectsSortMode"});
        name = Find(object, "get_name", false, "System.String");
        instanceID = Find(object, "GetInstanceID", false, "System.Int32");
        alive = Find(object, "op_Implicit", true, "System.Boolean", {"UnityEngine.Object"});
        getTransform = Find(component, "get_transform", false, "UnityEngine.Transform");
        parent = Find(transform, "get_parent", false, "UnityEngine.Transform");
        getComponent = Find(component, "GetComponent", false, "UnityEngine.Component", {"System.Type"});
        getChildren = Find(component, "GetComponentsInChildren", false, "UnityEngine.Component[]",
                           {"System.Type", "System.Boolean"});
        getRootBone = Find(smr, "get_rootBone", false, "UnityEngine.Transform");
        getGameObject = Find(component, "get_gameObject", false, "UnityEngine.GameObject");
        activeInHierarchy = Find(gameObject, "get_activeInHierarchy", false, "System.Boolean");
        getLODs = Find(group, "GetLODs", false, "UnityEngine.LOD[]", {"System.Boolean"});
        setLODs = Find(group, "SetLODs", false, "System.Void", {"UnityEngine.LOD[]"});
        getMesh = Find(smr, "get_sharedMesh", false, "UnityEngine.Mesh");
        setMesh = Find(smr, "set_sharedMesh", false, "System.Void", {"UnityEngine.Mesh"});
        getBones = Find(smr, "get_bones", false, "UnityEngine.Transform[]");
        setBones = Find(smr, "set_bones", false, "System.Void", {"UnityEngine.Transform[]"});
        bindposes = Find(mesh, "get_bindposes", false, "UnityEngine.Matrix4x4[]");
        submeshes = Find(mesh, "get_subMeshCount", false, "System.Int32");
        indexCount = Find(mesh, "GetIndexCount", false, "System.UInt32", {"System.Int32"});
        getManager = Find(rm, "get_instance", true, "Beyond.Resource.IResourceManager");
        managerReady = Find(rm, "IsInitialized", true, "System.Boolean");
        getManifest = Find(manager, "get_runtimeManifest", false, "Beyond.ManifestBinary.RuntimeManifestBinary");
        manifestValid = Find(manifest, "IsValid", false, "System.Boolean");
        manifestLookup = Find(manifest, "TryGetAssetInfoFromPath", false, "System.Boolean",
                              {"System.String", nullptr, "System.String"});
        loadAsync = Find(manager, "LoadSubAssetAsync", false, "Beyond.Resource.FAssetProxyHandle",
                         {"System.String", "System.String", "System.Type", "Beyond.Resource.RootCategory",
                          "Beyond.Resource.EResourceRequestPriority"});
        assetValid = Find(handle, "IsValid", false, "System.Boolean");
        assetDone = Find(handle, "get_isDone", false, "System.Boolean");
        assetError = Find(handle, "get_hasError", false, "System.Boolean");
        assetErrorCode = Find(handle, "get_errorCode", false, "System.String");
        assetGet = Find(handle, "Get", false, "UnityEngine.Object");
        assetDispose = Find(handle, "Dispose", false, "System.Void");
        if (bundle)
            loadedBundles = Find(bundle, "GetAllLoadedAssetBundles_Native", true, "UnityEngine.AssetBundle[]");
        material = Class("UnityEngine.CoreModule", "UnityEngine", "Material");
        getMaterials = Find(renderer, "get_sharedMaterials", false, "UnityEngine.Material[]");
        setMaterials = Find(renderer, "set_sharedMaterials", false, "System.Void", {"UnityEngine.Material[]"});
        getShader = Find(material, "get_shader", false, "UnityEngine.Shader");
        loadMaterial = Find(manager, "LoadAsync", false, "Beyond.Resource.FAssetProxyHandle",
                            {"System.String", "System.Type", "Beyond.Resource.RootCategory",
                             "Beyond.Resource.EResourceRequestPriority"});
        if (!findObjects || !name || !instanceID || !alive || !getTransform || !parent || !getComponent ||
            !getChildren || !getRootBone || !getGameObject || !activeInHierarchy || !getLODs || !setLODs ||
            !getMesh || !setMesh || !getBones || !setBones || !bindposes || !submeshes || !indexCount ||
            !managerReady || !getManager || !getManifest || !manifestValid || !manifestLookup || !loadAsync ||
            !assetValid || !assetDone || !assetError || !assetErrorCode || !assetGet || !assetDispose) return false;

        auto field = [&](Il2CppClass* type, const char* fieldName) {
            void* info = il.class_get_field_from_name(type, fieldName);
            return info ? fieldOffset(info) : size_t(0);
        };
        uint32_t alignment = 0;
        constexpr size_t objectHeader = sizeof(void*) * 2;
        if (valueSize(matrix, &alignment) != static_cast<int>(sizeof(Matrix)) || valueSize(lod, &alignment) != static_cast<int>(sizeof(LODValue)) ||
            field(lod, "screenRelativeTransitionHeight") != objectHeader + offsetof(LODValue, threshold) ||
            field(lod, "fadeTransitionWidth") != objectHeader + offsetof(LODValue, fadeWidth) ||
            field(lod, "renderers") != objectHeader + offsetof(LODValue, renderers)) return false;

        auto* info = classFromType(f_method_get_param(manifestLookup, 1));
        if (!info || std::strcmp(il.class_get_name(info), "AssetInfoPack")) return false;
        auto* manifestData = Class("Common.Beyond", "Beyond.ManifestBinary", "ManifestDataBinary");
        Il2CppClass* bundleValue = nullptr;
        void* nested = nullptr;
        if (!manifestData) return false;
        while (auto* type = il.class_get_nested_types(manifestData, &nested)) {
            if (!std::strcmp(il.class_get_name(type), "Bundle")) { bundleValue = type; break; }
        }
        if (!bundleValue) return false;
        const size_t bundleOffset = field(info, "bundleData");
        const size_t bundleCategory = field(bundleValue, "category");
        const size_t bundleVersion = field(bundleValue, "hashVersion");
        const int infoSize = valueSize(info, &alignment);
        if (infoSize != static_cast<int>(AssetInfoBytes) || alignment > 16 ||
            bundleOffset < objectHeader || bundleCategory < objectHeader || bundleVersion < objectHeader)
            return false;
        categoryOffset = bundleOffset - objectHeader + bundleCategory - objectHeader;
        bundleVersionOffset = bundleOffset - objectHeader + bundleVersion - objectHeader;
        return categoryOffset < AssetInfoBytes && bundleVersionOffset <= AssetInfoBytes - sizeof(uint64_t) &&
            valueSize(handle, &alignment) == 20;
    }

    struct Result {
        Il2CppObject* value;
        bool ok;
    };

    Result Call(Method method, void* self, std::initializer_list<void*> args = {}) const
    {
        // The longest reflected call here has five arguments.
        void* arguments[5];
        std::copy(args.begin(), args.end(), arguments);
        Il2CppObject* exception = nullptr;
        auto* result = f_runtime_invoke(method, self, args.size() ? arguments : nullptr, &exception);
        if (exception) {
            ULog("[ActorLOD0] %s raised %s", f_method_get_name(method),
                 il.class_get_name(il.object_get_class(exception)));
            return {nullptr, false};
        }
        return {result, true};
    }

    template <class T>
    std::optional<T> Read(Method method, void* self, std::initializer_list<void*> args = {}) const
    {
        const auto result = Call(method, self, args);
        if (!result.value) return std::nullopt;
        T value;
        std::memcpy(&value, f_object_unbox(result.value), sizeof(value));
        return value;
    }

    template <class T>
    T* Array(Il2CppObject* array, Il2CppClass* element, size_t max, size_t& count) const
    {
        count = 0;
        if (!array) return nullptr;
        auto* cls = il.object_get_class(array);
        auto* actual = elementClass(cls);
        bool compatible = actual == element;
        if constexpr (std::is_same_v<T, Il2CppObject*>)
            compatible = compatible || (actual && assignable(element, actual));
        if (!compatible || elementSize(cls) != static_cast<int>(sizeof(T))) return nullptr;
        const size_t size = length(array);
        if (size > max) return nullptr;
        count = size;
        return reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(array) + header);
    }

    Il2CppObject* TypeObject(Il2CppClass* cls) const { return il.type_get_object(il.class_get_type(cls)); }

    bool MaterialsBound() const { return material && getMaterials && setMaterials && getShader && loadMaterial; }

    bool IsA(Il2CppObject* obj, Il2CppClass* cls) const
    {
        return obj && assignable(cls, il.object_get_class(obj));
    }

    // An invocation error must never be treated as destruction: a live
    // renderer might still reference a mesh whose lease we own.
    std::optional<bool> IsAlive(Il2CppObject* obj) const
    {
        if (!obj) return false;
        return Read<bool>(alive, nullptr, {obj});
    }

    std::string Name(Il2CppObject* obj) const
    {
        NSString* string = ufr_pc_managed_string(Call(name, obj).value);
        return string ? std::string(string.UTF8String) : std::string();
    }
};

struct Root {
    UFRPCIL2CPP* api = nullptr;
    uint32_t token = 0;

    Root() = default;
    Root(RuntimeAPI& api_, Il2CppObject* obj, bool pinned = false) : api(&api_.il),
        token(obj ? api->gchandle_new(obj, pinned) : 0) {}
    Root(const Root&) = delete;
    Root& operator=(const Root&) = delete;
    Root(Root&& other) noexcept : api(other.api), token(std::exchange(other.token, 0)) {}
    Root& operator=(Root&& other) noexcept
    {
        Reset();
        api = other.api;
        token = std::exchange(other.token, 0);
        return *this;
    }
    ~Root() { Reset(); }

    void Reset()
    {
        if (token) api->gchandle_free(std::exchange(token, 0));
    }

    Il2CppObject* Get() const { return token ? api->gchandle_get_target(token) : nullptr; }
    explicit operator bool() const { return token != 0; }
};

static bool TargetBuild()
{
    static const bool supported = [] {
        Dl_info image{};
        return dladdr(reinterpret_cast<const void*>(f_runtime_invoke), &image) && image.dli_fbase &&
               ufr_wwise_build(image.dli_fbase) == &kUFRWwise172;
    }();
    return supported;
}

// The renderer transform is entry zero; entries one through four are parents.
struct HierarchyNode {
    Il2CppObject* transform;
    Il2CppObject* lodGroup;
    bool postmodel;
};

struct Placement {
    Il2CppObject* anchor;
    Il2CppObject* scope;
    bool hasLODGroup;
    bool explicitScope;
};

static Placement SelectPlacement(const std::array<HierarchyNode, 5>& ancestry, size_t count,
                                 Il2CppObject* rig)
{
    Il2CppObject* model = nullptr;
    Il2CppObject* lodGroup = nullptr;
    Il2CppObject* lodTransform = nullptr;
    for (size_t i = 0; i < count; ++i) {
        const auto& node = ancestry[i];
        if (!lodGroup && node.lodGroup) {
            lodGroup = node.lodGroup;
            lodTransform = node.transform;
        }
        if (!model && node.postmodel) model = node.transform;
    }
    auto* fallback = ancestry[count > 1 ? 1 : 0].transform;
    if (lodGroup) return {lodGroup, model ? model : lodTransform, true, true};
    if (model) return {model, model, false, true};
    return {rig ? rig : ancestry[0].transform, fallback, false, false};
}

static std::optional<Thresholds> ThresholdsForLayout(const std::vector<float>& baseline)
{
    if (baseline.size() != MobileThresholds.size()) return std::nullopt;
    return UpgradedThresholds({baseline[0], baseline[1], baseline[2]});
}

enum class PartState { Queued, Loading, Applied, Finished };

struct MaterialSlot {
    size_t sourceIndex = 0;
    MaterialSlotRole role = MaterialSlotRole::Primary;
    std::string_view path;
    Root lease, asset;
    uint8_t category = 0;
    double requestedAt = 0;
    bool pending = false, retain = false;
};

struct MaterialUpgrade {
    Root original;
    std::vector<MaterialSlot> slots;
    std::vector<MaterialDisposition> sourceDispositions;
    std::vector<std::string> originalNames, upgradedNames;
    MaterialState state = MaterialState::Idle;
    const char* issue = nullptr, *retention = nullptr;
    double retryRestoreAt = 0, retryAt = 0;
    uint8_t transientRetries = 0;
    bool writeStarted = false;
};

struct Part {
    Root renderer, originalMesh, originalBones, targetMesh, targetBones, lease, scope, rig;
    int32_t rendererID = 0;
    bool explicitScope = false;
    MeshName parsed;
    std::string name, fbx, subAsset, source, detail, loadedMeshName;
    const char* boneSource = "none";
    const char* boneHashDiagnostic = nullptr;
    PartState state = PartState::Queued;
    const char* issue = nullptr;
    double requestedAt = 0, retryRestoreAt = 0, retryBindingsAt = 0;
    std::optional<size_t> missingAtRevision;
    uint64_t beforeIndices = 0, afterIndices = 0, bundleVersion = 0;
    size_t local = 0, sibling = 0, hierarchy = 0, failedBone = 0;
    int subMeshCount = 0;
    uint8_t category = 0;
    bool writeStarted = false, triedLowercase = false, combinedKey = false,
         meshChanged = false, retriedMissingBindpose = false;
    MaterialUpgrade materials;

    Part(RuntimeAPI& api, Il2CppObject* object, MeshName parsed_, std::string name_) :
        renderer(api, object), parsed(std::move(parsed_)), name(std::move(name_)) {}
};

struct Group {
    Root object, originalLODs, upgradedLODs;
    std::vector<Part> parts;
    std::vector<float> baseline;
    std::optional<size_t> lodCount;
    size_t siblingRevision = 0;
    bool hasLODGroup = false;
    Kind kind = Kind::Actor;
    bool thresholdsTouched = false, thresholdsVerified = false, retiring = false, writeFailed = false,
         quarantined = false;
};

struct AssetInfo {
    uint8_t category;
    uint64_t bundleVersion;
};

struct Candidate {
    std::string path, subAsset;
    AssetInfo info;
    bool combinedKey;
};

struct WorkBudget {
    unsigned operations = 8;
    unsigned loads = 4;
    double deadline = since_start() + 0.004;
    bool HasTime() const { return since_start() < deadline; }
};

static bool WriteStatusFile(NSString* directory, NSData* data)
{
    NSString* temporary = [directory stringByAppendingPathComponent:@"ufr-actor-lod0.status.XXXXXX"];
    NSString* destination = [directory stringByAppendingPathComponent:@"ufr-actor-lod0.status.json"];
    const char* name = temporary.fileSystemRepresentation;
    const char* finalPath = destination.fileSystemRepresentation;
    if (!name || !finalPath) {
        ULog("[ActorLOD0] status directory unavailable");
        return false;
    }
    std::vector<char> path(name, name + std::strlen(name) + 1);
    int fd = mkstemp(path.data());
    if (fd < 0) { ULog("[ActorLOD0] status mkstemp: %s", std::strerror(errno)); return false; }
    const auto* bytes = static_cast<const char*>(data.bytes);
    size_t written = 0;
    int failure = 0;
    while (written < data.length) {
        const ssize_t result = write(fd, bytes + written, data.length - written);
        if (result < 0 && errno == EINTR) continue;
        if (result <= 0) { failure = result < 0 ? errno : EIO; break; }
        written += static_cast<size_t>(result);
    }
    if (close(fd) && !failure) failure = errno;
    if (!failure && rename(path.data(), finalPath)) failure = errno;
    if (failure) {
        unlink(path.data());
        ULog("[ActorLOD0] status write: %s", std::strerror(failure));
        return false;
    }
    return true;
}

class Feature {
    RuntimeAPI api;
    std::map<int32_t, Group> groups;
    std::deque<int32_t> scheduled;
    std::unordered_set<int32_t> trackedRenderers;
    Root discovery;
    size_t scanPosition = 0;
    double nextScan = 0, nextBundleSample = 0, lastStatus = -1000;
    bool initialized = false, attempted = false, dirty = true;
    Mode mode = Mode::Off;
    const char* phase = "off";
    std::string lastError;
    std::map<std::string, uint64_t> issues;
    NSMutableArray<NSDictionary*>* recent = [NSMutableArray array];
    uint64_t scans = 0, inspected = 0, requests = 0, applied = 0, restored = 0, forgotten = 0,
             disposed = 0, skipped = 0;
    unsigned liveLeases = 0;
    bool materialsEnabled = false;
    int32_t materialCursor = 0;
    unsigned liveMaterialHandles = 0, pendingMaterialLoads = 0;
    uint64_t materialUpgrades = 0, materialRestored = 0, materialRetained = 0, materialSkipped = 0;
    uint64_t materialSlotsUpgrade = 0, materialSlotsNativeEquivalent = 0,
             materialSlotsNativeUnverified = 0, materialSlotsVfx = 0,
             materialSlotsVfxInstance = 0, materialSlotsInstance = 0,
             materialSlotsUnknown = 0;
    int64_t liveBundles = -1;

    static constexpr size_t LODLimit = 8;
    static constexpr size_t RendererLimit = 256;
    static constexpr size_t BoneLimit = 2048;
    static constexpr size_t HierarchyLimit = 4096;
    static constexpr size_t HierarchyDepth = 64;
    static constexpr size_t LeaseRequestLimit = 8;
    static constexpr uint8_t MaxTransientMaterialRetries = 3;
    static constexpr double TransientMaterialRetryDelay = 2.0;

    void Report(const char* reason, const Part* part = nullptr)
    {
        dirty = true;
        lastError = reason;
        ++issues[reason];
        if (!part) return;
        ++skipped;
        NSDictionary* item = @{
            @"reason": @(reason), @"originalMesh": @(part->name.c_str()),
            @"targetMesh": @(LOD0SubAsset(part->name).c_str()),
            @"fbx": @(part->fbx.c_str()), @"detail": @(part->detail.c_str()),
            @"boneIndex": @(part->failedBone)
        };
        if (recent.count == 32) [recent removeObjectAtIndex:0];
        [recent addObject:item];
        ULog("[ActorLOD0] %s mesh=%s path=%s detail=%s", reason, part->name.c_str(),
             part->fbx.c_str(), part->detail.c_str());
    }

    void Finish(Part& part, const char* reason)
    {
        part.issue = reason;
        part.state = PartState::Finished;
        if (reason) Report(reason, &part);
        dirty = true;
    }

    void SetPhase(const char* newPhase)
    {
        if (std::strcmp(phase, newPhase)) dirty = true;
        phase = newPhase;
    }

    bool DisposeLease(Root& lease, const char* failure)
    {
        // On 1.7.2 the generated FAssetProxyHandle invokers forward their
        // receiver unchanged to the value-type method body. The box owns
        // the payload, and the payload address is the receiver.
        auto* self = f_object_unbox(lease.Get());
        if (!api.Call(api.assetDispose, self).ok) {
            Report(failure);
            // Dispose may have reached the release before reporting an exception.
            // Only keep an outstanding lease if its state is live or unknown.
            if (api.Read<bool>(api.assetValid, self) != false) return false;
        }
        lease.Reset();
        dirty = true;
        return true;
    }

    bool Dispose(Part& part)
    {
        if (!part.lease) return true;
        if (!DisposeLease(part.lease, "asset-dispose-failed")) return false;
        --liveLeases;
        ++disposed;
        return true;
    }

    Il2CppObject* ReadLODs(Il2CppObject* group) const
    {
        bool platform = true;
        return api.Call(api.getLODs, group, {&platform}).value;
    }

    bool SameObjects(Il2CppObject* first, Il2CppObject* second, Il2CppClass* type, size_t limit) const
    {
        if (first == second) return true;
        size_t a, b;
        auto* left = api.Array<Il2CppObject*>(first, type, limit, a);
        auto* right = api.Array<Il2CppObject*>(second, type, limit, b);
        return left && right && a == b && std::equal(left, left + a, right);
    }

    bool SameLODs(Il2CppObject* first, Il2CppObject* second, bool compareThresholds) const
    {
        size_t a, b;
        auto* left = api.Array<LODValue>(first, api.lod, 3, a);
        auto* right = api.Array<LODValue>(second, api.lod, 3, b);
        if (!left || !right || a != 3 || b != 3) return false;
        for (size_t i = 0; i < 3; ++i) {
            if ((compareThresholds && left[i].threshold != right[i].threshold) ||
                left[i].fadeWidth != right[i].fadeWidth ||
                !SameObjects(left[i].renderers, right[i].renderers, api.renderer, RendererLimit)) return false;
        }
        return true;
    }

    bool BuildUpgradedLODs(Group& group)
    {
        size_t count;
        auto* original = api.Array<LODValue>(group.originalLODs.Get(), api.lod, 3, count);
        const auto thresholds = ThresholdsForLayout(group.baseline);
        if (!original || count != 3 || !thresholds) return false;
        Root array(api, api.newArray(api.lod, count));
        auto* entries = api.Array<LODValue>(array.Get(), api.lod, 3, count);
        if (!entries || count != 3) return false;
        for (size_t i = 0; i < count; ++i) {
            entries[i].threshold = (*thresholds)[i];
            entries[i].fadeWidth = original[i].fadeWidth;
            api.assignReference(array.Get(), reinterpret_cast<void**>(&entries[i].renderers), original[i].renderers);
        }
        group.upgradedLODs = std::move(array);
        return true;
    }

    Placement FindPlacement(Il2CppObject* renderer, Il2CppObject* transform, Il2CppObject* lodType,
                            Root& rig)
    {
        std::array<HierarchyNode, 5> ancestry{};
        size_t count = 0;
        bool foundLOD = false, foundModel = false;
        for (auto* node = transform; node && count < ancestry.size();) {
            auto* lodGroup = foundLOD ? nullptr : api.Call(api.getComponent, node, {lodType}).value;
            const bool model = !foundModel &&
                LowerASCII(api.Name(node)).find("_postmodel") != std::string::npos;
            ancestry[count++] = {node, lodGroup, model};
            foundLOD |= lodGroup != nullptr;
            foundModel |= model;
            if ((foundLOD && foundModel) || count == ancestry.size()) break;
            node = api.Call(api.parent, node).value;
        }
        const auto placement = SelectPlacement(ancestry, count, nullptr);
        if (placement.explicitScope) return placement;
        rig = Root(api, api.Call(api.getRootBone, renderer).value);
        return SelectPlacement(ancestry, count, rig.Get());
    }

    void Inspect(Il2CppObject* renderer, Il2CppObject* lodType)
    {
        ++inspected;
        if (!api.IsA(renderer, api.smr) || api.IsAlive(renderer) != true) return;
        const auto rendererID = api.Read<int32_t>(api.instanceID, renderer);
        if (!rendererID || trackedRenderers.count(*rendererID)) return;

        auto* mesh = api.Call(api.getMesh, renderer).value;
        if (!mesh) return;
        auto name = api.Name(mesh);
        auto parsed = ParseMeshName(name);
        if (!parsed || parsed->level != 1 || !Enables(mode, parsed->kind)) return;

        auto* owner = api.Call(api.getGameObject, renderer).value;
        auto* transform = api.Call(api.getTransform, renderer).value;
        if (!owner || !transform || api.Read<bool>(api.activeInHierarchy, owner) != true) return;

        Root rig;
        const auto placement = FindPlacement(renderer, transform, lodType, rig);
        const auto groupID = api.Read<int32_t>(api.instanceID, placement.anchor);
        if (!groupID) return;
        auto existing = groups.find(*groupID);
        if (existing != groups.end() && (existing->second.retiring || existing->second.quarantined)) return;

        Part part(api, renderer, std::move(*parsed), std::move(name));
        part.rendererID = *rendererID;
        part.originalMesh = Root(api, mesh);
        part.scope = Root(api, placement.scope);
        part.rig = std::move(rig);
        part.explicitScope = placement.explicitScope;
        if (!part.renderer || !part.originalMesh || !part.scope) {
            Report("renderer-root-failed", &part);
            return;
        }

        if (existing == groups.end()) {
            Group group;
            group.kind = part.parsed.kind;
            group.object = Root(api, placement.anchor);
            if (!group.object) { Report("model-group-root-failed"); return; }
            group.hasLODGroup = placement.hasLODGroup;
            group.lodCount = 0;
            if (group.hasLODGroup) {
                group.originalLODs = Root(api, ReadLODs(group.object.Get()));
                auto* original = group.originalLODs.Get();
                size_t count;
                const auto* lods = api.Array<LODValue>(original, api.lod, SIZE_MAX, count);
                group.lodCount = lods ? std::optional<size_t>(count) : std::nullopt;
                if (!lods || count > LODLimit) Report("lod-layout-unavailable");
                else {
                    group.baseline.reserve(count);
                    for (size_t i = 0; i < count; ++i) group.baseline.push_back(lods[i].threshold);
                    if (ThresholdsForLayout(group.baseline) && !BuildUpgradedLODs(group))
                        Report("invalid-upgraded-lod-array");
                }
            }
            existing = groups.emplace(*groupID, std::move(group)).first;
            scheduled.push_back(*groupID);
        }
        existing->second.parts.push_back(std::move(part));
        ++existing->second.siblingRevision;
        trackedRenderers.insert(*rendererID);
        dirty = true;
    }

    void Discover(WorkBudget& budget)
    {
        if (!discovery && since_start() >= nextScan) {
            int32_t inactive = 0, noSort = 0;
            auto* type = api.TypeObject(api.smr);
            auto result = type ? api.Call(api.findObjects, nullptr, {type, &inactive, &noSort}) :
                                 RuntimeAPI::Result{nullptr, false};
            discovery = Root(api, result.value, true);
            scanPosition = 0;
            nextScan = since_start() + 2;
            if (!discovery) { Report("skinned-renderer-discovery-failed"); return; }
            ++scans;
            dirty = true;
        }
        if (!discovery) return;
        size_t count;
        auto* objects = api.Array<Il2CppObject*>(discovery.Get(), api.object, 100000, count);
        auto* lodType = api.TypeObject(api.group);
        if (!objects || !lodType) {
            Report("invalid-skinned-renderer-discovery");
            discovery.Reset();
            return;
        }
        for (unsigned i = 0; scanPosition < count && i < 256 && budget.HasTime(); ++i)
            Inspect(objects[scanPosition++], lodType);
        if (scanPosition == count) discovery.Reset();
    }

    struct ResourceContext {
        Il2CppObject* manager;
        Il2CppObject* manifest;
    };

    std::optional<ResourceContext> Resources() const
    {
        if (api.Read<bool>(api.managerReady, nullptr) != true) return std::nullopt;
        auto* manager = api.Call(api.getManager, nullptr).value;
        if (!api.IsA(manager, api.manager)) return std::nullopt;
        auto* manifest = api.Call(api.getManifest, manager).value;
        if (!api.IsA(manifest, api.manifest) || api.Read<bool>(api.manifestValid, manifest) != true)
            return std::nullopt;
        return ResourceContext{manager, manifest};
    }

    std::optional<AssetInfo> Verify(Il2CppObject* manifest, std::string_view assetPath, const std::string& subAsset)
    {
        alignas(16) std::array<uint8_t, AssetInfoBytes> info{};
        auto* path = api.il.string_new(std::string(assetPath).c_str());
        auto* name = subAsset.empty() ? nullptr : api.il.string_new(subAsset.c_str());
        if (!path || (!subAsset.empty() && !name)) {
            Report("manifest-string-allocation-failed");
            return std::nullopt;
        }
        const auto found = api.Read<bool>(api.manifestLookup, manifest, {path, info.data(), name});
        if (!found) { Report("manifest-lookup-failed"); return std::nullopt; }
        if (!*found) return std::nullopt;
        const auto category = info[api.categoryOffset];
        if (category > 1) { Report("unknown-manifest-root-category"); return std::nullopt; }
        uint64_t version;
        std::memcpy(&version, info.data() + api.bundleVersionOffset, sizeof(version));
        return AssetInfo{category, version};
    }

    std::optional<Candidate> VerifyCandidate(Il2CppObject* manifest, std::string_view fbx,
                                              const std::string& exact, bool lowercaseOnly)
    {
        auto verifyForm = [&](const std::string& name) -> std::optional<Candidate> {
            if (auto info = Verify(manifest, fbx, name))
                return Candidate{std::string(fbx), name, *info, false};
            // The retail string helper composes "/./" for a separate name.
            // The Documents manifest also contains literal "##" keys. With
            // a null subasset argument the helper hashes the supplied key.
            const std::string canonical = std::string(fbx) + "##" + name;
            if (auto info = Verify(manifest, canonical, {}))
                return Candidate{std::string(fbx), name, *info, true};
            return std::nullopt;
        };
        const auto key = LowerASCII(exact);
        if (!lowercaseOnly)
            if (auto found = verifyForm(exact)) return found;
        if (lowercaseOnly || key != exact) return verifyForm(key);
        return std::nullopt;
    }

    std::vector<std::string> AncestorNames(const Part& part) const
    {
        std::vector<std::string> names;
        auto* transform = api.Call(api.getTransform, part.renderer.Get()).value;
        for (unsigned i = 0; transform && i < 12; ++i) {
            names.push_back(PrefabObjectName(api.Name(transform)));
            transform = api.Call(api.parent, transform).value;
        }
        return names;
    }

    std::vector<const PrefabDependency*> VerifiedPrefabDependencies(
        Il2CppObject* manifest, const std::vector<std::string>& names)
    {
        std::vector<const PrefabDependency*> matches;
        for (const auto& name : names) {
            auto first = std::lower_bound(std::begin(LOD0PrefabDependencies), std::end(LOD0PrefabDependencies),
                name, [](const PrefabDependency& row, std::string_view key) { return row.objectName < key; });
            for (auto it = first; it != std::end(LOD0PrefabDependencies) && it->objectName == name;) {
                const auto path = it->prefab;
                const auto info = Verify(manifest, path, {});
                do {
                    if (info && info->bundleVersion == it->prefabVersion) matches.push_back(it);
                    ++it;
                } while (it != std::end(LOD0PrefabDependencies) && it->prefab == path);
            }
        }
        return matches;
    }

    std::optional<Candidate> Resolve(Part& part, Il2CppObject* manifest)
    {
        const auto exact = LOD0SubAsset(part.name);
        const auto key = part.parsed.AtLevel(0);
        const auto first = std::lower_bound(std::begin(LOD0Index), std::end(LOD0Index), key,
            [](const IndexEntry& item, std::string_view mesh) { return item.mesh < mesh; });
        std::vector<Candidate> matches;
        for (auto it = first; it != std::end(LOD0Index) && it->mesh == key; ++it) {
            if (auto candidate = VerifyCandidate(manifest, it->fbx, exact, false))
                matches.push_back(std::move(*candidate));
        }
        part.source = "manifest-index";
        if (first == std::end(LOD0Index) || first->mesh != key) {
            part.source = "manifest-template";
            for (const auto& path : TemplateFBXPaths(part.parsed)) {
                if (auto candidate = VerifyCandidate(manifest, path, exact, false))
                    matches.push_back(std::move(*candidate));
            }
        }
        if (matches.empty()) {
            Finish(part, "lod0-not-in-live-manifest");
            return std::nullopt;
        }
        const bool indexedDuplicate = std::distance(first, std::end(LOD0Index)) >= 2 &&
            first[0].mesh == key && first[1].mesh == key;
        if (matches.size() == 1 && !indexedDuplicate) return std::move(matches.front());

        // A shared monster name can exist in several FBXs. An exact prefab
        // variant or unique lower-mesh membership is the provenance witness.
        const auto names = AncestorNames(part);
        const auto dependencies = VerifiedPrefabDependencies(manifest, names);
        std::vector<VariantEvidence> evidence;
        for (const auto& candidate : matches) {
            const bool dependency = std::any_of(dependencies.begin(), dependencies.end(),
                [&](const PrefabDependency* row) {
                    return row->fbx == candidate.path && row->fbxVersion == candidate.info.bundleVersion;
                });
            const bool modelName = std::any_of(names.begin(), names.end(), [&](const std::string& name) {
                return MatchesModelName(name, candidate.path);
            });
            const auto lower = VerifyCandidate(manifest, candidate.path, part.name, false);
            evidence.push_back({lower && lower->info.bundleVersion == candidate.info.bundleVersion,
                                dependency || (dependencies.empty() && modelName)});
        }
        if (auto selected = SelectFBXVariant(evidence)) {
            if (evidence[*selected].prefabVariant && !dependencies.empty()) part.source = "manifest-prefab-dependency";
            else if (evidence[*selected].prefabVariant) part.source = "manifest-model-name";
            else part.source = "manifest-unique-lower-mesh";
            return std::move(matches[*selected]);
        }
        for (const auto& candidate : matches) {
            if (!part.detail.empty()) part.detail += " | ";
            part.detail += candidate.path;
        }
        Finish(part, "ambiguous-lod0-index");
        return std::nullopt;
    }

    void Request(Part& part, const ResourceContext& resources)
    {
        std::optional<Candidate> candidate;
        if (part.fbx.empty()) candidate = Resolve(part, resources.manifest);
        else candidate = VerifyCandidate(resources.manifest, part.fbx, part.subAsset, true);
        if (!candidate) {
            if (part.state != PartState::Finished) Finish(part, "lowercase-subasset-not-verified");
            return;
        }
        if (!part.fbx.empty() && part.bundleVersion != candidate->info.bundleVersion) {
            Finish(part, "selected-bundle-version-changed");
            return;
        }
        part.fbx = std::move(candidate->path);
        part.subAsset = std::move(candidate->subAsset);
        part.category = candidate->info.category;
        part.bundleVersion = candidate->info.bundleVersion;
        part.combinedKey = candidate->combinedKey;
        const auto requestPath = part.combinedKey ? part.fbx + "##" + part.subAsset : part.fbx;
        auto* path = api.il.string_new(requestPath.c_str());
        auto* name = part.combinedKey ? nullptr : api.il.string_new(part.subAsset.c_str());
        auto* type = api.TypeObject(api.mesh);
        if (!path || (!part.combinedKey && !name) || !type) {
            Finish(part, "load-argument-allocation-failed");
            return;
        }
        uint32_t priority = 10;
        ++requests;
        auto result = api.Call(api.loadAsync, resources.manager, {path, name, type, &part.category, &priority});
        if (!api.IsA(result.value, api.handle)) {
            RetryLowercase(part, "asset-handle-unavailable");
            return;
        }
        part.lease = Root(api, result.value);
        if (!part.lease) {
            if (!api.Call(api.assetDispose, f_object_unbox(result.value)).ok)
                Report("unrooted-asset-dispose-failed", &part);
            Finish(part, "asset-handle-root-failed");
            return;
        }
        ++liveLeases;
        part.requestedAt = since_start();
        part.state = PartState::Loading;
        dirty = true;
    }

    void RetryLowercase(Part& part, const char* why)
    {
        if (!part.triedLowercase && LowerASCII(part.subAsset) != part.subAsset && Dispose(part)) {
            part.triedLowercase = true;
            part.state = PartState::Queued;
            Report("retry-lowercase-subasset");
            return;
        }
        Finish(part, why);
    }

    bool WriteMaterials(Part& part, Il2CppObject* values)
    {
        auto* renderer = part.renderer.Get();
        return api.Call(api.setMaterials, renderer, {values}).ok &&
            SameObjects(api.Call(api.getMaterials, renderer).value, values, api.material, RendererLimit);
    }

    bool RestoreMaterials(Part& part, bool rendererLive)
    {
        auto& change = part.materials;
        change.state = MaterialState::Restoring;
        dirty = true;
        if (change.writeStarted && rendererLive) {
            auto* original = change.original.Get();
            size_t originalCount;
            auto* originalValues = api.Array<Il2CppObject*>(original, api.material, RendererLimit, originalCount);
            Root current(api, api.Call(api.getMaterials, part.renderer.Get()).value);
            size_t currentCount;
            auto* currentValues = api.Array<Il2CppObject*>(
                current.Get(), api.material, RendererLimit, currentCount);
            if (!originalValues || !currentValues) {
                Report("material-restore-read-failed");
                return false;
            }
            std::vector<WrittenMaterialSlot<Il2CppObject*>> written;
            written.reserve(change.slots.size());
            for (const auto& slot : change.slots)
                written.push_back({slot.asset.Get(), slot.sourceIndex, slot.role});
            std::vector<Il2CppObject*> restored;
            const auto result = RestoreOwnedMaterialSlots(
                currentValues, currentCount, originalValues, written, restored);
            if (result == MaterialRestoreResult::Conflict) {
                Report("material-restore-conflict");
                return false;
            }
            if (result == MaterialRestoreResult::Changed) {
                Root array(api, api.newArray(api.material, restored.size()));
                size_t actualCount;
                auto* values = api.Array<Il2CppObject*>(
                    array.Get(), api.material, RendererLimit, actualCount);
                if (!values || actualCount != restored.size()) {
                    Report("material-restore-array-failed");
                    return false;
                }
                for (size_t i = 0; i < restored.size(); ++i)
                    api.assignReference(array.Get(), reinterpret_cast<void**>(&values[i]), restored[i]);
                if (!WriteMaterials(part, array.Get())) {
                    Report("material-restore-or-readback-failed");
                    return false;
                }
                ++materialRestored;
                ULog("[ActorLOD0] material restore mesh=%s slots=%zu", part.name.c_str(), restored.size());
            }
        }
        change.writeStarted = false;

        bool released = true;
        for (auto& slot : change.slots) {
            if (slot.lease) {
                if (!DisposeLease(slot.lease, "material-dispose-failed")) { released = false; continue; }
                --liveMaterialHandles;
                if (slot.pending) --pendingMaterialLoads;
            }
            slot = {};
        }
        if (!released) return false;
        change.original.Reset();
        change.slots.clear();
        change.upgradedNames.clear();
        if (change.issue) {
            change.state = MaterialState::Skipped;
        } else {
            change.retryAt = 0;
            change.transientRetries = 0;
            change.state = MaterialState::Restored;
        }
        return true;
    }

    void RetainMaterials(Part& part, const char* reason)
    {
        auto& change = part.materials;
        change.issue = nullptr;
        change.retention = reason;
        change.retryAt = 0;
        change.transientRetries = 0;
        change.writeStarted = false;
        change.original.Reset();
        change.slots.clear();
        change.upgradedNames.clear();
        change.state = MaterialState::Retained;
        ++materialRetained;
        dirty = true;
        ULog("[ActorLOD0] material retained mesh=%s reason=%s", part.name.c_str(), reason);
    }

    void SkipMaterials(Part& part, const char* reason, bool transient = false)
    {
        auto& change = part.materials;
        change.issue = reason;
        if (transient && change.transientRetries < MaxTransientMaterialRetries) {
            ++change.transientRetries;
            change.retryAt = since_start() + TransientMaterialRetryDelay;
        } else {
            change.retryAt = 0;
        }
        ++materialSkipped;
        ULog("[ActorLOD0] material skip mesh=%s reason=%s%s", part.name.c_str(), reason,
             change.retryAt > 0 ? " retry=scheduled" : "");
        if (!RestoreMaterials(part, true)) change.retryRestoreAt = since_start() + 3;
    }

    void StageMaterials(Part& part)
    {
        auto& change = part.materials;
        if (!api.MaterialsBound()) { SkipMaterials(part, "material-api-unavailable"); return; }
        change.issue = nullptr;
        change.retention = nullptr;
        change.retryAt = 0;
        change.originalNames.clear();
        change.sourceDispositions.clear();
        change.upgradedNames.clear();
        Root originals(api, api.Call(api.getMaterials, part.renderer.Get()).value);
        size_t count;
        const auto* values = api.Array<Il2CppObject*>(originals.Get(), api.material, RendererLimit, count);
        if (!values || count == 0) { SkipMaterials(part, "material-slots-unavailable"); return; }
        for (size_t i = 0; i < count; ++i)
            change.originalNames.push_back(api.IsAlive(values[i]) == true ? api.Name(values[i]) : std::string{});
        unsigned upgrades = 0, nativeEquivalent = 0, nativeUnverified = 0, vfx = 0,
                 vfxInstances = 0, instances = 0, unknown = 0;
        change.slots.reserve(count + 1);
        change.sourceDispositions.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            const auto& original = change.originalNames[i];
            const auto disposition = ClassifyMaterial(original);
            change.sourceDispositions.push_back(disposition);
            if (disposition == MaterialDisposition::Upgrade) {
                const auto* index = FindLOD0Material(original);
                MaterialSlot slot;
                slot.sourceIndex = i;
                slot.path = index->fullMaterialPath;
                change.slots.push_back(std::move(slot));
                if (CanAppendVerifiedExtraPass(*index, part.parsed.AtLevel(0),
                                               part.subMeshCount, count)) {
                    MaterialSlot extra;
                    extra.sourceIndex = i;
                    extra.role = MaterialSlotRole::VerifiedExtraPass;
                    extra.path = index->extraMaterialPath;
                    change.slots.push_back(std::move(extra));
                }
                ++upgrades;
                ++materialSlotsUpgrade;
                continue;
            }
            MaterialSlot retained;
            retained.sourceIndex = i;
            retained.retain = true;
            change.slots.push_back(std::move(retained));
            switch (disposition) {
                case MaterialDisposition::NativeEquivalent:
                    ++nativeEquivalent;
                    ++materialSlotsNativeEquivalent;
                    break;
                case MaterialDisposition::NativeUnverified:
                    ++nativeUnverified;
                    ++materialSlotsNativeUnverified;
                    break;
                case MaterialDisposition::Vfx: ++vfx; ++materialSlotsVfx; break;
                case MaterialDisposition::VfxInstance:
                    ++vfxInstances;
                    ++materialSlotsVfxInstance;
                    break;
                case MaterialDisposition::Instance: ++instances; ++materialSlotsInstance; break;
                case MaterialDisposition::Unknown: ++unknown; ++materialSlotsUnknown; break;
                case MaterialDisposition::Upgrade: break;
            }
        }
        if (IsAmbiguousIndexedMaterialLayout(part.subMeshCount, count, upgrades != 0)) {
            if (IsTransientMaterialSlotConflict(
                    part.subMeshCount, count, change.originalNames.front())) {
                SkipMaterials(part, "material-slot-count", true);
            } else {
                RetainMaterials(part, "material-slot-layout-retained");
            }
            return;
        }
        if (upgrades == 0) {
            const char* reason = unknown ? "material-unverified-retained" :
                (nativeUnverified ? "material-native-unverified-retained" :
                 (vfx || vfxInstances) && (nativeEquivalent || instances) ?
                    "material-native-vfx-retained" :
                 (vfx || vfxInstances) ? "material-vfx-retained" :
                 nativeEquivalent ? "material-native-equivalent" :
                 instances ? "material-instance-retained" : "material-no-verified-upgrade");
            RetainMaterials(part, reason);
            return;
        }
        change.original = std::move(originals);
        change.state = MaterialState::Loading;
        dirty = true;
    }

    void RequestMaterial(Part& part, MaterialSlot& slot, const ResourceContext& resources, WorkBudget& budget)
    {
        --budget.loads;
        const auto info = Verify(resources.manifest, slot.path, {});
        if (!info) { SkipMaterials(part, "material-not-in-live-manifest"); return; }
        slot.category = info->category;
        auto* path = api.il.string_new(std::string(slot.path).c_str());
        auto* type = api.TypeObject(api.material);
        if (!path || !type) { SkipMaterials(part, "material-load-arguments-failed"); return; }
        uint32_t priority = 10;
        const auto result = api.Call(api.loadMaterial, resources.manager, {path, type, &slot.category, &priority});
        if (!api.IsA(result.value, api.handle)) { SkipMaterials(part, "material-handle-unavailable"); return; }
        slot.lease = Root(api, result.value);
        if (!slot.lease) {
            if (!api.Call(api.assetDispose, f_object_unbox(result.value)).ok)
                Report("unrooted-material-dispose-failed");
            SkipMaterials(part, "material-handle-root-failed");
            return;
        }
        slot.requestedAt = since_start();
        slot.pending = true;
        ++liveMaterialHandles;
        ++pendingMaterialLoads;
        dirty = true;
    }

    bool PollMaterial(Part& part, MaterialSlot& slot)
    {
        auto* self = f_object_unbox(slot.lease.Get());
        const auto valid = api.Read<bool>(api.assetValid, self);
        const auto error = api.Read<bool>(api.assetError, self);
        const auto done = api.Read<bool>(api.assetDone, self);
        switch (NextLoadAction(valid, error, done, since_start() - slot.requestedAt >= 30)) {
            case LoadAction::Wait: return false;
            case LoadAction::TimedOut: SkipMaterials(part, "material-load-timeout"); return false;
            case LoadAction::Failed: SkipMaterials(part, "material-load-failed"); return false;
            case LoadAction::Ready: break;
        }
        auto* value = api.Call(api.assetGet, self).value;
        const auto file = slot.path.substr(slot.path.rfind('/') + 1);
        const auto expected = file.substr(0, file.size() - sizeof(".mat") + 1);
        if (!api.IsA(value, api.material) || api.IsAlive(value) != true || LowerASCII(api.Name(value)) != expected) {
            SkipMaterials(part, "material-result-not-target");
            return false;
        }
        slot.asset = Root(api, value);
        if (!slot.asset) { SkipMaterials(part, "material-result-root-failed"); return false; }
        slot.pending = false;
        --pendingMaterialLoads;
        return true;
    }

    void ApplyMaterials(Part& part)
    {
        auto& change = part.materials;
        const auto renderer = part.renderer.Get();
        const auto mesh = api.Call(api.getMesh, renderer);
        if (!mesh.ok || mesh.value != part.targetMesh.Get() || api.IsAlive(mesh.value) != true) {
            SkipMaterials(part, "material-renderer-mesh-changed");
            return;
        }
        if (!SameObjects(api.Call(api.getMaterials, renderer).value, change.original.Get(),
                         api.material, RendererLimit)) {
            SkipMaterials(part, "material-slots-changed", true);
            return;
        }
        size_t originalCount;
        auto* originals = api.Array<Il2CppObject*>(
            change.original.Get(), api.material, RendererLimit, originalCount);
        if (!originals || !originalCount) { SkipMaterials(part, "material-original-unavailable"); return; }
        const size_t slots = change.slots.size();
        if (!slots || slots > RendererLimit) { SkipMaterials(part, "material-output-size-invalid"); return; }
        Root upgraded(api, api.newArray(api.material, slots));
        size_t outputCount;
        auto* values = api.Array<Il2CppObject*>(upgraded.Get(), api.material, slots, outputCount);
        if (!values || outputCount != slots) { SkipMaterials(part, "material-array-failed"); return; }
        for (size_t i = 0; i < slots; ++i) {
            const auto& slot = change.slots[i];
            if (slot.sourceIndex >= originalCount) {
                SkipMaterials(part, "material-source-index-invalid");
                return;
            }
            auto* original = originals[slot.sourceIndex];
            auto* output = original;
            if (!slot.retain) {
                output = slot.asset.Get();
                auto* originalShader = api.Call(api.getShader, original).value;
                auto* targetShader = api.Call(api.getShader, output).value;
                if (!AcceptMaterialShader(slot.role, api.IsAlive(originalShader) == true,
                                          api.IsAlive(targetShader) == true,
                                          targetShader == originalShader)) {
                    SkipMaterials(part, "material-shader-mismatch");
                    return;
                }
            }
            if (api.IsAlive(output) != true) {
                SkipMaterials(part, "material-output-unavailable");
                return;
            }
            api.assignReference(upgraded.Get(), reinterpret_cast<void**>(&values[i]), output);
            change.upgradedNames.push_back(api.Name(output));
        }
        change.writeStarted = true;
        if (!WriteMaterials(part, upgraded.Get())) {
            SkipMaterials(part, "material-write-or-readback-failed");
            return;
        }
        change.state = MaterialState::Applied;
        change.retryAt = 0;
        change.transientRetries = 0;
        ++materialUpgrades;
        dirty = true;
        ULog("[ActorLOD0] material apply mesh=%s slots=%zu disposition=upgrade", part.name.c_str(), slots);
    }

    void AdvanceMaterials(Part& part, WorkBudget& budget)
    {
        auto& change = part.materials;
        const bool enabled = materialsEnabled && Enables(mode, part.parsed.kind) && part.state == PartState::Applied &&
                             part.writeStarted && part.parsed.kind == Kind::Actor;
        const bool retrySkipped = change.retryAt > 0 && since_start() >= change.retryAt;
        const auto action = NextMaterialAction(change.state, enabled, retrySkipped);
        if (action == MaterialAction::Hold) return;
        if (action == MaterialAction::Restore && since_start() < change.retryRestoreAt) return;
        --budget.operations;
        const auto live = api.IsAlive(part.renderer.Get());
        if (!live) { Report("material-renderer-liveness-failed"); return; }
        if (!*live || action == MaterialAction::Restore) {
            if (!RestoreMaterials(part, *live)) change.retryRestoreAt = since_start() + 3;
            return;
        }
        if (action == MaterialAction::Start) {
            StageMaterials(part);
            if (change.state != MaterialState::Loading) return;
        }
        for (auto& slot : change.slots) {
            if (slot.path.empty() || slot.asset) continue;
            if (!slot.lease) {
                if (budget.loads && pendingMaterialLoads < LeaseRequestLimit) {
                    if (const auto resources = Resources()) RequestMaterial(part, slot, *resources, budget);
                }
                return;
            }
            if (!PollMaterial(part, slot)) return;
        }
        ApplyMaterials(part);
    }

    std::optional<uint64_t> IndexTotal(Il2CppObject* mesh, int subMeshes) const
    {
        uint64_t count = 0;
        for (int i = 0; i < subMeshes; ++i) {
            auto value = api.Read<uint32_t>(api.indexCount, mesh, {&i});
            if (!value) return std::nullopt;
            count += *value;
        }
        return count;
    }

    bool ReadBindings(Il2CppObject* mesh, Il2CppObject* bones, Bindposes& bindings) const
    {
        size_t posesCount, boneCount;
        auto* poseArray = api.Call(api.bindposes, mesh).value;
        const auto* poses = api.Array<Matrix>(poseArray, api.matrix, BoneLimit, posesCount);
        const auto* transforms = api.Array<Il2CppObject*>(bones, api.transform, BoneLimit, boneCount);
        if (!poses || !transforms || posesCount != boneCount || !posesCount) return false;
        std::vector<Bone> keys;
        keys.reserve(boneCount);
        for (size_t i = 0; i < boneCount; ++i) keys.push_back(reinterpret_cast<Bone>(transforms[i]));
        return bindings.Add({poses, poses + posesCount}, keys);
    }

    template <class Visit>
    void VisitSiblingBindings(const Group& group, const Part& target, Visit visit, std::vector<Root>& roots)
    {
        std::unordered_set<Il2CppObject*> used{target.renderer.Get()};
        auto add = [&](Il2CppObject* renderer) {
            if (!used.insert(renderer).second || !api.IsA(renderer, api.smr) ||
                api.IsAlive(renderer) != true) return;
            auto part = std::find_if(group.parts.begin(), group.parts.end(), [&](const Part& item) {
                return item.renderer.Get() == renderer && item.originalBones && item.originalMesh;
            });
            if (part != group.parts.end()) {
                if (api.IsAlive(part->originalMesh.Get()) == true)
                    visit(part->originalMesh.Get(), part->originalBones.Get());
                return;
            }
            auto* mesh = api.Call(api.getMesh, renderer).value;
            if (api.IsAlive(mesh) != true) return;
            Root bones(api, api.Call(api.getBones, renderer).value);
            if (!bones) { Report("invalid-sibling-bindings"); return; }
            visit(mesh, bones.Get());
            roots.push_back(std::move(bones));
        };

        size_t count = 0;
        if (const auto* lods = api.Array<LODValue>(group.originalLODs.Get(), api.lod, LODLimit, count)) {
            for (size_t level = 0; level < count; ++level) {
                size_t rendererCount;
                const auto* renderers =
                    api.Array<Il2CppObject*>(lods[level].renderers, api.renderer, RendererLimit, rendererCount);
                if (!renderers) {
                    if (lods[level].renderers) Report("invalid-sibling-renderer-array");
                    continue;
                }
                for (size_t i = 0; i < rendererCount; ++i) add(renderers[i]);
            }
        }

        // A named model / LOD hierarchy is an explicit scope. With only an
        // inferred parent, accept siblings solely when the rig is shared.
        if (!target.explicitScope && !target.rig) return;
        auto* rig = target.rig.Get();
        if (!target.explicitScope) {
            for (const auto& part : group.parts)
                if (part.rig.Get() == rig) add(part.renderer.Get());
        }
        auto* scope = target.scope.Get();
        if (api.IsAlive(scope) != true) return;
        auto* skinType = api.TypeObject(api.smr);
        if (!skinType) { Report("sibling-renderer-type-unavailable"); return; }
        bool includeInactive = true;
        Root children(api, api.Call(api.getChildren, scope, {skinType, &includeInactive}).value);
        const auto* renderers = api.Array<Il2CppObject*>(children.Get(), api.component, RendererLimit, count);
        if (!renderers) { Report("invalid-model-sibling-array"); return; }
        for (size_t i = 0; i < count; ++i) {
            auto* renderer = renderers[i];
            if (used.count(renderer)) continue;
            if (!target.explicitScope) {
                if (!api.IsA(renderer, api.smr) || api.IsAlive(renderer) != true ||
                    api.Call(api.getRootBone, renderer).value != rig) continue;
            }
            add(renderer);
        }
    }

    std::optional<uint32_t> RelativeBoneHash(Il2CppObject* bone, Il2CppObject* root) const
    {
        std::string path;
        for (size_t depth = 0; bone && depth <= HierarchyDepth; ++depth) {
            if (bone == root) return BonePathCRC32(path);
            auto name = api.Name(bone);
            if (name.empty()) break;
            path = path.empty() ? std::move(name) : name + '/' + path;
            bone = api.Call(api.parent, bone).value;
        }
        return std::nullopt;
    }

    Il2CppObject* ResolveHashRoot(const Part& part, Il2CppObject* const* bones,
                                const std::vector<uint32_t>& hashes) const
    {
        std::vector<size_t> samples;
        for (size_t i = 0; i < hashes.size() && samples.size() < 3; ++i) {
            if (bones[i] && std::none_of(samples.begin(), samples.end(), [&](size_t j) { return bones[i] == bones[j]; }) &&
                api.IsAlive(bones[i]) == true) samples.push_back(i);
        }
        if (samples.empty()) return nullptr;
        auto validates = [&](Il2CppObject* root) {
            return std::all_of(samples.begin(), samples.end(), [&](size_t i) {
                return RelativeBoneHash(bones[i], root) == hashes[i];
            });
        };
        auto* scope = part.scope.Get();
        if (validates(scope)) return scope;
        const size_t first = samples.front();
        std::string path;
        auto* node = bones[first];
        for (size_t depth = 0; node && depth <= HierarchyDepth; ++depth) {
            if (BonePathCRC32(path) == hashes[first] && validates(node)) return node;
            auto name = api.Name(node);
            if (name.empty()) break;
            path = path.empty() ? std::move(name) : name + '/' + path;
            node = api.Call(api.parent, node).value;
        }
        return nullptr;
    }

    bool IndexBoneHierarchy(Il2CppObject* root, BoneHashBindings& bindings, Root& roots)
    {
        auto* type = api.TypeObject(api.transform);
        if (!type) return false;
        bool includeInactive = true;
        roots = Root(api, api.Call(api.getChildren, root, {type, &includeInactive}).value);
        size_t count;
        auto* nodes = api.Array<Il2CppObject*>(roots.Get(), api.component, HierarchyLimit, count);
        if (!nodes || !count) return false;

        std::unordered_map<Il2CppObject*, std::string> paths;
        paths.reserve(count);
        paths.emplace(root, "");
        bindings.Add(BonePathCRC32(""), reinterpret_cast<Bone>(root));
        for (size_t i = 0; i < count; ++i) {
            auto* node = nodes[i];
            std::vector<std::pair<Il2CppObject*, std::string>> pending;
            auto known = paths.find(node);
            while (known == paths.end()) {
                if (!node || pending.size() == HierarchyDepth || !api.IsA(node, api.transform)) return false;
                auto name = api.Name(node);
                if (name.empty()) return false;
                pending.emplace_back(node, std::move(name));
                node = api.Call(api.parent, node).value;
                known = paths.find(node);
            }
            std::string path = known->second;
            for (auto it = pending.rbegin(); it != pending.rend(); ++it) {
                if (!path.empty()) path += '/';
                path += it->second;
                bindings.Add(BonePathCRC32(path), reinterpret_cast<Bone>(it->first));
                paths.emplace(it->first, path);
            }
        }
        return true;
    }

    static bool ReadNative(uintptr_t address, void* destination, size_t bytes)
    {
        mach_vm_size_t copied = 0;
        return address >= vm_page_size && bytes <= UINTPTR_MAX - address &&
            mach_vm_read_overwrite(mach_task_self(), address, bytes,
                                  reinterpret_cast<mach_vm_address_t>(destination), &copied) == KERN_SUCCESS &&
            copied == bytes;
    }

    std::optional<std::vector<uint32_t>> ReadNativeHashes(Il2CppObject* mesh, size_t expected) const
    {
        // UnityFramework 0F92770A-6938-397F-A0F2-272E994BA286 (1.7.2 arm64).
        // Both Mesh transfer paths address m_BoneNameHashes at Mesh + 0xF8
        // (0x10B79CE8, 0x10B7B8D8). The reader at 0xFD4E030 uses a data
        // pointer at +0, element count at +0x10 and capacity/flags at +0x18.
        struct HashArray {
            uintptr_t data;
            uint64_t allocationTag, count, capacityAndFlags;
        };
        constexpr uintptr_t offset = 0xF8;
        if (!api.cachedNative) return std::nullopt;
        uintptr_t native = 0;
        api.il.field_get_value(mesh, api.cachedNative, &native);
        if (native < vm_page_size || native > UINTPTR_MAX - offset || native % alignof(uintptr_t)) return std::nullopt;
        HashArray header;
        if (!ReadNative(native + offset, &header, sizeof(header)) || header.count != expected ||
            (header.capacityAndFlags >> 1) < expected || header.data % alignof(uint32_t)) return std::nullopt;
        std::vector<uint32_t> values(expected);
        if (!ReadNative(header.data, values.data(), values.size() * sizeof(values[0]))) return std::nullopt;
        return values;
    }

    std::optional<Remap> TryHashRemap(const Group& group, Part& part, Il2CppObject* originalBones,
                                      Il2CppObject* target, size_t targetCount,
                                      std::vector<Root>& siblingRoots, Root& hierarchyRoots)
    {
        auto unavailable = [&](const char* diagnostic) -> std::optional<Remap> {
            part.boneHashDiagnostic = diagnostic;
            ULog("[ActorLOD0] bone hash fallback mesh=%s reason=%s", part.name.c_str(), diagnostic);
            return std::nullopt;
        };
        auto* original = part.originalMesh.Get();
        size_t boneCount, poseCount;
        const auto* bones = api.Array<Il2CppObject*>(originalBones, api.transform, BoneLimit, boneCount);
        if (!bones || !api.Array<Matrix>(api.Call(api.bindposes, original).value, api.matrix, BoneLimit, poseCount) ||
            !poseCount || boneCount != poseCount) return unavailable("lod1-bone-count");

        auto hashes = ReadNativeHashes(original, poseCount);
        if (!hashes) return unavailable("lod1-native-hash-array");
        auto* root = ResolveHashRoot(part, bones, *hashes);
        if (!root) return unavailable("lod1-crc32-witness");
        auto targetHashes = ReadNativeHashes(target, targetCount);
        if (!targetHashes) return unavailable("lod0-native-hash-array");
        part.boneSource = "bone-name-hash";
        part.boneHashDiagnostic = nullptr;

        BoneHashBindings local, siblings, hierarchy;
        for (size_t i = 0; i < boneCount; ++i) local.Add((*hashes)[i], reinterpret_cast<Bone>(bones[i]));
        auto remap = MatchBoneHashes(*targetHashes, local, siblings, hierarchy);
        if (!remap.error || std::strcmp(remap.error, "missing-hierarchy-hash") != 0) return remap;

        VisitSiblingBindings(group, part, [&](Il2CppObject* mesh, Il2CppObject* boneArray) {
            size_t count, siblingPoses;
            const auto* transforms = api.Array<Il2CppObject*>(boneArray, api.transform, BoneLimit, count);
            if (!transforms || !count ||
                !api.Array<Matrix>(api.Call(api.bindposes, mesh).value, api.matrix, BoneLimit, siblingPoses) ||
                siblingPoses != count) return;
            auto values = ReadNativeHashes(mesh, count);
            if (!values) return;
            // The sibling must use the same model root and export convention.
            for (size_t i = 0; i < count; ++i) {
                if (!transforms[i]) continue;
                if (RelativeBoneHash(transforms[i], root) != (*values)[i]) return;
                for (size_t j = 0; j < count; ++j)
                    siblings.Add((*values)[j], reinterpret_cast<Bone>(transforms[j]));
                return;
            }
        }, siblingRoots);
        remap = MatchBoneHashes(*targetHashes, local, siblings, hierarchy);
        if (!remap.error || std::strcmp(remap.error, "missing-hierarchy-hash") != 0) return remap;
        if (!IndexBoneHierarchy(root, hierarchy, hierarchyRoots)) {
            remap.error = "bone-hash-hierarchy-unavailable";
            return remap;
        }
        return MatchBoneHashes(*targetHashes, local, siblings, hierarchy);
    }

    bool Prepare(Group& group, Part& part, Il2CppObject* target)
    {
        auto* renderer = part.renderer.Get();
        auto* original = part.originalMesh.Get();
        auto current = api.Call(api.getMesh, renderer);
        if (!current.ok || current.value != original || api.IsAlive(original) != true) {
            part.meshChanged = current.ok && current.value != original;
            Finish(part, "original-renderer-changed");
            return false;
        }
        const auto oldSubMeshes = api.Read<int32_t>(api.submeshes, original);
        const auto newSubMeshes = api.Read<int32_t>(api.submeshes, target);
        if (!oldSubMeshes || !newSubMeshes || *oldSubMeshes <= 0 || *oldSubMeshes > 128) {
            Finish(part, "invalid-submesh-count");
            return false;
        }
        if (*oldSubMeshes != *newSubMeshes) {
            part.detail = std::to_string(*oldSubMeshes) + " -> " + std::to_string(*newSubMeshes);
            Finish(part, "submesh-count-mismatch");
            return false;
        }
        part.subMeshCount = *oldSubMeshes;
        const auto before = IndexTotal(original, *oldSubMeshes);
        const auto after = IndexTotal(target, *newSubMeshes);
        if (!before || !after || !*after) { Finish(part, "mesh-index-count-unavailable"); return false; }
        part.beforeIndices = *before;
        part.afterIndices = *after;

        Root originalBones(api, api.Call(api.getBones, renderer).value);
        if (!originalBones) {
            Finish(part, "invalid-local-bindings");
            return false;
        }
        size_t targetCount;
        auto* poses = api.Array<Matrix>(api.Call(api.bindposes, target).value, api.matrix, BoneLimit, targetCount);
        if (!poses || !targetCount) { Finish(part, "invalid-lod0-bindposes"); return false; }
        const std::vector<Matrix> targetPoses(poses, poses + targetCount);
        std::vector<Root> siblingRoots;
        Root hierarchyRoots;
        auto hashRemap = TryHashRemap(group, part, originalBones.Get(), target, targetCount, siblingRoots, hierarchyRoots);
        Remap remap;
        if (hashRemap) {
            remap = std::move(*hashRemap);
        } else {
            part.boneSource = "bindpose";
            Bindposes local, siblings;
            if (!ReadBindings(original, originalBones.Get(), local)) {
                Finish(part, "invalid-local-bindings");
                return false;
            }
            remap = MatchBones(targetPoses, local, siblings, true);
            if (remap.error && std::strcmp(remap.error, "missing-bindpose") == 0) {
                VisitSiblingBindings(group, part, [&](Il2CppObject* mesh, Il2CppObject* bones) {
                    if (!ReadBindings(mesh, bones, siblings)) Report("invalid-sibling-bindings");
                }, siblingRoots);
                remap = MatchBones(targetPoses, local, siblings);
            }
        }
        if (remap.error) {
            part.failedBone = remap.failedIndex;
            if (std::strcmp(remap.error, "missing-bindpose") == 0 ||
                std::strcmp(remap.error, "missing-hierarchy-hash") == 0) {
                part.missingAtRevision = group.siblingRevision;
                part.retryBindingsAt = since_start() + 2;
            }
            Finish(part, remap.error);
            return false;
        }

        Root mapped(api, api.newArray(api.transform, targetCount));
        size_t mappedCount;
        auto* bones = api.Array<Il2CppObject*>(mapped.Get(), api.transform, BoneLimit, mappedCount);
        if (!bones || mappedCount != targetCount) { Finish(part, "new-bone-array-failed"); return false; }
        for (size_t i = 0; i < targetCount; ++i) {
            auto* transform = reinterpret_cast<Il2CppObject*>(remap.bones[i]);
            if (api.IsAlive(transform) != true) {
                part.failedBone = i;
                Finish(part, "mapped-bone-not-live");
                return false;
            }
            api.assignReference(mapped.Get(), reinterpret_cast<void**>(&bones[i]), transform);
        }
        part.targetMesh = Root(api, target);
        if (!part.targetMesh) { Finish(part, "target-mesh-root-failed"); return false; }
        part.originalBones = std::move(originalBones);
        part.targetBones = std::move(mapped);
        part.local = remap.localMatches;
        part.sibling = remap.siblingMatches;
        part.hierarchy = remap.hierarchyMatches;
        return true;
    }

    bool WriteRenderer(Il2CppObject* renderer, Il2CppObject* mesh, Il2CppObject* bones) const
    {
        if (!api.Call(api.setMesh, renderer, {mesh}).ok || !api.Call(api.setBones, renderer, {bones}).ok) return false;
        auto meshReadback = api.Call(api.getMesh, renderer);
        auto bonesReadback = api.Call(api.getBones, renderer);
        return meshReadback.ok && meshReadback.value == mesh && bonesReadback.ok &&
               SameObjects(bones, bonesReadback.value, api.transform, BoneLimit);
    }

    void Apply(Group& group, Part& part, Il2CppObject* mesh)
    {
        auto* object = group.object.Get();
        auto* expected = group.thresholdsVerified ? group.upgradedLODs.Get() : group.originalLODs.Get();
        if (group.upgradedLODs && !SameLODs(ReadLODs(object), expected, true)) {
            Finish(part, "lod-group-changed-before-upgrade");
            group.retiring = true;
            return;
        }
        if (!Prepare(group, part, mesh)) return;

        part.writeStarted = true;
        if (!WriteRenderer(part.renderer.Get(), mesh, part.targetBones.Get())) {
            Finish(part, "renderer-write-or-readback-failed");
            RestorePart(group, part, true, true);
            group.writeFailed = true;
            group.retiring = true;
            return;
        }
        if (group.upgradedLODs && !group.thresholdsVerified) {
            group.thresholdsTouched = true;
            auto* upgraded = group.upgradedLODs.Get();
            if (!api.Call(api.setLODs, object, {upgraded}).ok || !SameLODs(ReadLODs(object), upgraded, true)) {
                Finish(part, "threshold-write-or-readback-failed");
                RestorePart(group, part, true, true);
                if (api.Call(api.setLODs, object, {group.originalLODs.Get()}).ok &&
                    SameLODs(ReadLODs(object), group.originalLODs.Get(), true))
                    group.thresholdsTouched = false;
                else Report("threshold-rollback-failed");
                group.writeFailed = true;
                group.retiring = true;
                return;
            }
            group.thresholdsVerified = true;
        }
        part.state = PartState::Applied;
        ++applied;
        LogTransition("apply", part, group.hasLODGroup ?
                      (group.thresholdsVerified ? "upgraded" : "unchanged") : "no-lod-group");
        dirty = true;
    }

    void Poll(Group& group, Part& part)
    {
        auto* self = f_object_unbox(part.lease.Get());
        const auto valid = api.Read<bool>(api.assetValid, self);
        const auto error = api.Read<bool>(api.assetError, self);
        const auto done = api.Read<bool>(api.assetDone, self);
        switch (NextLoadAction(valid, error, done, since_start() - part.requestedAt >= 30)) {
            case LoadAction::Wait:
                return;
            case LoadAction::TimedOut:
                Finish(part, "asset-load-timeout");
                return;
            case LoadAction::Failed: {
                NSString* errorCode = ufr_pc_managed_string(api.Call(api.assetErrorCode, self).value);
                if (errorCode) part.detail = errorCode.UTF8String;
                RetryLowercase(part, "asset-load-failed");
                return;
            }
            case LoadAction::Ready:
                break;
        }
        auto* mesh = api.Call(api.assetGet, self).value;
        part.loadedMeshName.clear();
        if (api.IsA(mesh, api.mesh) && api.IsAlive(mesh) == true) part.loadedMeshName = api.Name(mesh);
        if (LowerASCII(part.loadedMeshName) != part.parsed.AtLevel(0)) {
            RetryLowercase(part, "asset-result-not-target-mesh");
            return;
        }
        Apply(group, part, mesh);
    }

    static void LogTransition(const char* action, const Part& part, const char* thresholds)
    {
        ULog("[ActorLOD0] %s %s -> %s indices=%llu -> %llu bones=%zu local/%zu sibling/%zu hierarchy source=%s thresholds=%s",
             action, part.name.c_str(), part.loadedMeshName.c_str(),
             static_cast<unsigned long long>(part.beforeIndices),
             static_cast<unsigned long long>(part.afterIndices), part.local, part.sibling, part.hierarchy,
             part.boneSource, thresholds);
    }

    bool RestorePart(const Group& group, Part& part, bool rendererLive, bool immediateRollback = false)
    {
        if (!part.writeStarted) return Dispose(part);
        if (rendererLive) {
            auto current = api.Call(api.getMesh, part.renderer.Get());
            if (!current.ok && !immediateRollback) { Report("restore-mesh-read-failed"); return false; }
            const bool targetUnloaded = !current.value && api.IsAlive(part.targetMesh.Get()) == false;
            if (immediateRollback || targetUnloaded || current.value == part.targetMesh.Get() ||
                current.value == part.originalMesh.Get()) {
                if (api.IsAlive(part.originalMesh.Get()) != true ||
                    !WriteRenderer(part.renderer.Get(), part.originalMesh.Get(), part.originalBones.Get())) {
                    Report("renderer-restore-or-readback-failed");
                    return false;
                }
                ++restored;
                LogTransition("restore", part, !group.hasLODGroup ? "no-lod-group" :
                              (group.thresholdsTouched ?
                               (group.retiring || immediateRollback ? "pending-restore" : "upgraded") :
                               "unchanged"));
            } else {
                // Another game path already took ownership of this renderer.
                Report("renderer-replaced-by-game", &part);
            }
        } else {
            ++forgotten;
        }
        part.writeStarted = false;
        part.targetMesh.Reset();
        part.targetBones.Reset();
        part.originalBones.Reset();
        dirty = true;
        return Dispose(part);
    }

    bool RetirePart(const Group& group, Part& part, WorkBudget& budget)
    {
        const bool materialPending = NextMaterialAction(part.materials.state, false) == MaterialAction::Restore;
        if (!part.writeStarted && !part.lease && !materialPending) return true;
        if (!budget.operations || !budget.HasTime()) return false;
        const auto live = api.IsAlive(part.renderer.Get());
        if (live != false && since_start() < part.retryRestoreAt) return false;
        --budget.operations;
        if (live.has_value() && RetireChanges(group, part, *live)) return true;
        if (!live.has_value()) Report("renderer-liveness-query-failed");
        part.retryRestoreAt = since_start() + 3;
        return false;
    }

    bool RetireChanges(const Group& group, Part& part, bool rendererLive)
    {
        const bool materialDone = NextMaterialAction(part.materials.state, false) != MaterialAction::Restore ||
                                  RestoreMaterials(part, rendererLive);
        const bool meshDone = RestorePart(group, part, rendererLive);
        return materialDone && meshDone;
    }

    bool Retire(Group& group, bool groupLive, WorkBudget& budget)
    {
        bool pending = false;
        for (auto& part : group.parts)
            if (!RetirePart(group, part, budget)) pending = true;

        if (pending) return false;
        if (!group.thresholdsTouched || !groupLive) return true;
        if (!budget.operations || !budget.HasTime()) return false;
        --budget.operations;
        auto* object = group.object.Get();
        auto* original = group.originalLODs.Get();
        Root current(api, ReadLODs(object));
        if (!current) { Report("lod-group-restore-read-failed"); return false; }
        if (SameLODs(current.Get(), original, true)) return true;
        if (!SameLODs(current.Get(), original, false) ||
            (group.thresholdsVerified && !SameLODs(current.Get(), group.upgradedLODs.Get(), true))) {
            Report("lod-group-replaced-by-game");
            return true;
        }
        if (!api.Call(api.setLODs, object, {original}).ok || !SameLODs(ReadLODs(object), original, true)) {
            Report("threshold-restore-or-readback-failed");
            return false;
        }
        ULog("[ActorLOD0] LODGroup thresholds restored");
        return true;
    }

    unsigned LoadingCount() const
    {
        unsigned count = 0;
        for (const auto& entry : groups) {
            for (const auto& part : entry.second.parts)
                if (part.state == PartState::Loading) ++count;
        }
        return count;
    }

    bool AdvanceFinishedPart(const Group& group, Part& part, WorkBudget& budget)
    {
        if (part.lease) {
            --budget.operations;
            if (!Dispose(part)) return false;
        }
        switch (NextPartRetry(part.meshChanged, part.missingAtRevision, group.siblingRevision,
                              part.retriedMissingBindpose, since_start() >= part.retryBindingsAt)) {
            case PartRetry::None:
                return false;
            case PartRetry::Rediscover:
                return true;
            case PartRetry::Reload:
                part.retriedMissingBindpose = true;
                part.missingAtRevision.reset();
                part.fbx.clear();
                part.detail.clear();
                part.triedLowercase = false;
                part.issue = nullptr;
                part.failedBone = 0;
                part.state = PartState::Queued;
                dirty = true;
                return false;
        }
    }

    // Return true when the renderer's state and asset lease can be discarded.
    bool AdvancePart(Group& group, Part& part, WorkBudget& budget)
    {
        if (!Enables(mode, part.parsed.kind)) return RetirePart(group, part, budget);
        const auto live = api.IsAlive(part.renderer.Get());
        if (!live.has_value()) {
            Report("renderer-liveness-query-failed");
            return false;
        }
        if (!*live) {
            --budget.operations;
            return RetireChanges(group, part, false);
        }
        switch (part.state) {
            case PartState::Applied: {
                const auto current = api.Call(api.getMesh, part.renderer.Get());
                if (current.ok && (current.value != part.targetMesh.Get() ||
                    api.IsAlive(part.targetMesh.Get()) == false)) group.retiring = true;
                break;
            }
            case PartState::Finished:
                return AdvanceFinishedPart(group, part, budget);
            case PartState::Loading:
                --budget.operations;
                Poll(group, part);
                if (part.state == PartState::Finished && !group.retiring) Dispose(part);
                break;
            case PartState::Queued:
                if (budget.loads && LoadingCount() < LeaseRequestLimit) {
                    const auto resources = Resources();
                    if (!resources) {
                        SetPhase("waiting-resource-manager");
                        break;
                    }
                    --budget.operations;
                    --budget.loads;
                    Request(part, *resources);
                }
                break;
        }
        return false;
    }

    bool Advance(Group& group, WorkBudget& budget)
    {
        auto live = api.IsAlive(group.object.Get());
        if (!live.has_value()) { Report("group-liveness-query-failed"); return false; }
        if (group.quarantined) return !*live || !Enables(mode, group.kind);
        const bool enabled = std::any_of(group.parts.begin(), group.parts.end(), [this](const Part& part) {
            return Enables(mode, part.parsed.kind);
        });
        if (!*live || group.retiring || !enabled) {
            group.retiring = true;
            return RetireAndFinish(group, *live, budget);
        }

        for (auto part = group.parts.begin(); part != group.parts.end() && budget.operations && budget.HasTime();) {
            if (AdvancePart(group, *part, budget)) {
                trackedRenderers.erase(part->rendererID);
                part = group.parts.erase(part);
                dirty = true;
            } else ++part;
            if (group.retiring) break;
        }
        if (group.retiring || group.parts.empty()) {
            group.retiring = true;
            return RetireAndFinish(group, true, budget);
        }
        return false;
    }

    bool RetireAndFinish(Group& group, bool live, WorkBudget& budget)
    {
        if (!Retire(group, live, budget)) return false;
        if (!group.writeFailed || !live || !Enables(mode, group.kind)) return true;
        // A write/readback failure can indicate an unsupported live prefab.
        // Keep its identity until despawn or explicit disable, after releasing
        // each snapshot and asset lease, so discovery cannot loop on it.
        group.originalLODs.Reset();
        group.upgradedLODs.Reset();
        for (const auto& part : group.parts) trackedRenderers.erase(part.rendererID);
        group.parts.clear();
        group.thresholdsTouched = false;
        group.thresholdsVerified = false;
        group.retiring = false;
        group.quarantined = true;
        dirty = true;
        return false;
    }

    void SampleBundles()
    {
        if (!api.loadedBundles || since_start() < nextBundleSample) return;
        nextBundleSample = since_start() + 15;
        size_t count;
        auto* array = api.Call(api.loadedBundles, nullptr).value;
        if (!api.Array<Il2CppObject*>(array, api.bundle, 100000, count)) {
            Report("asset-bundle-snapshot-failed");
            return;
        }
        liveBundles = static_cast<int64_t>(count);
        dirty = true;
    }

    void WorkMaterials()
    {
        if (groups.empty()) return;
        WorkBudget budget{4, 2, since_start() + 0.002};
        auto group = groups.upper_bound(materialCursor);
        for (size_t n = std::min<size_t>(groups.size(), 24); n && budget.operations && budget.HasTime(); --n) {
            if (group == groups.end()) group = groups.begin();
            materialCursor = group->first;
            if (!group->second.retiring) {
                for (auto& part : group->second.parts) {
                    if (!budget.operations || !budget.HasTime()) break;
                    AdvanceMaterials(part, budget);
                }
            }
            ++group;
        }
    }

    static NSString* MaterialStateName(MaterialState state)
    {
        switch (state) {
            case MaterialState::Idle: return @"idle";
            case MaterialState::Loading: return @"loading";
            case MaterialState::Applied: return @"applied";
            case MaterialState::Restoring: return @"restoring";
            case MaterialState::Restored: return @"restored";
            case MaterialState::Retained: return @"retained";
            case MaterialState::Skipped: return @"skipped";
        }
    }

    static NSArray* MaterialDispositions(const std::vector<MaterialDisposition>& dispositions)
    {
        NSMutableArray* result = [NSMutableArray arrayWithCapacity:dispositions.size()];
        for (const auto disposition : dispositions) {
            const auto name = MaterialDispositionName(disposition);
            [result addObject:@(std::string(name).c_str())];
        }
        return result;
    }

    static NSArray* MaterialNames(const std::vector<std::string>& names)
    {
        NSMutableArray* result = [NSMutableArray arrayWithCapacity:names.size()];
        for (const auto& name : names) [result addObject:@(name.c_str())];
        return result;
    }

    static NSString* StateName(PartState state)
    {
        switch (state) {
            case PartState::Queued: return @"queued";
            case PartState::Loading: return @"loading";
            case PartState::Applied: return @"applied";
            case PartState::Finished: return @"skipped";
        }
    }

    void WriteStatus()
    {
        if (!dirty || since_start() - lastStatus < 1) return;
        lastStatus = since_start();
        NSMutableDictionary* reasons = [NSMutableDictionary dictionary];
        for (const auto& [name, count] : issues) reasons[@(name.c_str())] = @(count);
        NSMutableArray* rows = [NSMutableArray array];
        NSMutableArray* groupRows = [NSMutableArray array];
        size_t count = 0, currentApplied = 0;
        for (const auto& [groupID, group] : groups) {
            if (groupRows.count < 96) {
                NSMutableArray* originalThresholds = [NSMutableArray arrayWithCapacity:group.baseline.size()];
                for (float threshold : group.baseline)
                    [originalThresholds addObject:std::isfinite(threshold) ? (id)@(threshold) : NSNull.null];
                NSArray* effectiveThresholds = group.thresholdsVerified ?
                    @[@(RestoredLOD0Thresholds[0]), @(RestoredLOD0Thresholds[1]), @(RestoredLOD0Thresholds[2])] :
                    originalThresholds;
                const auto kind = group.parts.empty() ? group.kind : group.parts.front().parsed.kind;
                const bool mixed = std::any_of(group.parts.begin(), group.parts.end(), [kind](const Part& part) {
                    return part.parsed.kind != kind;
                });
                [groupRows addObject:@{@"groupID": @(groupID),
                    @"kind": mixed ? @"mixed" : (kind == Kind::Actor ? @"actor" : @"monster"),
                    @"hasLODGroup": @(group.hasLODGroup),
                    @"lodCount": group.lodCount ? (id)@(*group.lodCount) : NSNull.null,
                    @"retiring": @(group.retiring),
                    @"quarantined": @(group.quarantined),
                    @"thresholdsApplied": @(group.thresholdsVerified),
                    @"originalThresholds": originalThresholds,
                    @"effectiveThresholds": effectiveThresholds}];
            }
            for (const auto& part : group.parts) {
                ++count;
                if (part.state == PartState::Applied && part.writeStarted) ++currentApplied;
                [rows addObject:@{@"groupID": @(groupID), @"state": StateName(part.state),
                    @"kind": part.parsed.kind == Kind::Actor ? @"actor" : @"monster",
                    @"originalMesh": @(part.name.c_str()), @"targetMesh": @(LOD0SubAsset(part.name).c_str()),
                    @"loadedMesh": @(part.loadedMeshName.c_str()),
                    @"fbx": @(part.fbx.c_str()), @"requestedSubAsset": @(part.subAsset.c_str()),
                    @"lookupForm": part.combinedKey ? @"combined-key" : @"split-name",
                    @"source": @(part.source.c_str()), @"hasLease": @(bool(part.lease)),
                    @"subMeshCount": @(part.subMeshCount), @"beforeIndexCount": @(part.beforeIndices),
                    @"afterIndexCount": @(part.afterIndices),
                    @"localBones": @(part.local), @"siblingBones": @(part.sibling), @"hierarchyBones": @(part.hierarchy),
                    @"boneSource": @(part.boneSource),
                    @"boneHashDiagnostic": part.boneHashDiagnostic ? @(part.boneHashDiagnostic) : (id)NSNull.null,
                    @"skipReason": part.issue ? @(part.issue) : (id)NSNull.null,
                    @"detail": @(part.detail.c_str()),
                    @"originalMaterials": MaterialNames(part.materials.originalNames),
                    @"materialDispositions": MaterialDispositions(part.materials.sourceDispositions),
                    @"upgradedMaterials": MaterialNames(part.materials.upgradedNames),
                    @"materialState": MaterialStateName(part.materials.state),
                    @"materialRetentionReason": part.materials.retention ?
                        @(part.materials.retention) : (id)NSNull.null,
                    @"materialSkipReason": part.materials.issue ? @(part.materials.issue) : (id)NSNull.null}];
            }
        }
        NSDictionary* status = @{
            @"schema": @"ufr-actor-lod0-v1", @"pid": @(getpid()), @"mode": @(int(mode)), @"phase": @(phase),
            @"observeOnly": @(bool(cfg_observe())), @"indexEntries": @(std::size(LOD0Index)),
            @"scans": @(scans), @"renderersInspected": @(inspected), @"trackedGroups": @(groups.size()),
            @"loadedUnityBundles": liveBundles >= 0 ? (id)@(liveBundles) : NSNull.null,
            @"loadRequests": @(requests), @"pendingLoads": @(LoadingCount()), @"liveAssetHandles": @(liveLeases),
            @"activeUpgrades": @(currentApplied), @"applied": @(applied), @"restored": @(restored),
            @"forgotten": @(forgotten), @"disposed": @(disposed), @"skipped": @(skipped),
            @"materialsEnabled": @(materialsEnabled), @"materialUpgrades": @(materialUpgrades),
            @"liveMaterialHandles": @(liveMaterialHandles), @"pendingMaterialLoads": @(pendingMaterialLoads),
            @"materialRestored": @(materialRestored), @"materialRetained": @(materialRetained),
            @"materialSkipped": @(materialSkipped),
            @"materialSlotsUpgrade": @(materialSlotsUpgrade),
            @"materialSlotsNativeEquivalent": @(materialSlotsNativeEquivalent),
            @"materialSlotsNativeUnverified": @(materialSlotsNativeUnverified),
            @"materialSlotsVfx": @(materialSlotsVfx),
            @"materialSlotsVfxInstance": @(materialSlotsVfxInstance),
            @"materialSlotsInstance": @(materialSlotsInstance),
            @"materialSlotsUnknown": @(materialSlotsUnknown),
            @"reasonCounts": reasons, @"recentSkips": recent, @"groups": groupRows, @"renderers": rows,
            @"trackedRenderers": @(count), @"lastError": @(lastError.c_str()), @"seconds": @(since_start())
        };
        NSError* error = nil;
        NSData* data = [NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingSortedKeys error:&error];
        if (!data) { ULog("[ActorLOD0] status JSON: %s", error.localizedDescription.UTF8String); return; }

        if (!WriteStatusFile(NSTemporaryDirectory(), data)) return;
        dirty = false;
    }

public:
    void Tick(Mode requested)
    {
        const bool enableMaterials = requested != Mode::Off &&
            cfg_integer("UFR_ACTOR_LOD0_MATERIALS", 1, 0, 1) != 0;
        if (materialsEnabled != enableMaterials) {
            materialsEnabled = enableMaterials;
            dirty = true;
        }
        if (requested != mode) {
            mode = requested;
            discovery.Reset();
            nextScan = 0;
            dirty = true;
        }
        if (mode == Mode::Off && groups.empty()) {
            SetPhase("off");
            if (attempted || TargetBuild()) WriteStatus();
            return;
        }
        if (!attempted) {
            attempted = true;
            if (TargetBuild()) {
                initialized = api.Bind();
                if (!initialized) Report("incompatible-actor-lod0-bindings");
            } else Report("unsupported-unityframework");
        }
        if (!initialized) {
            SetPhase("unavailable");
            WriteStatus();
            return;
        }

        SetPhase(mode == Mode::Off ? "restoring" : "watching");
        if (mode != Mode::Off) {
            WorkBudget discoveryBudget;
            Discover(discoveryBudget);
        }
        WorkBudget budget;
        for (size_t n = std::min<size_t>(scheduled.size(), 24);
             n && budget.operations && budget.HasTime(); --n) {
            const int32_t id = scheduled.front();
            scheduled.pop_front();
            auto entry = groups.find(id);
            if (Advance(entry->second, budget)) {
                for (const auto& part : entry->second.parts) trackedRenderers.erase(part.rendererID);
                groups.erase(entry);
                dirty = true;
            } else scheduled.push_back(id);
        }
        if (mode != Mode::Off) {
            WorkMaterials();
            if (budget.HasTime()) SampleBundles();
        }
        WriteStatus();
    }
};

static void Tick(Mode mode)
{
    // Scene retirement and settings changes manage Unity references explicitly.
    // Avoid managed calls from C++ global destructors during process teardown.
    static Feature* feature = new Feature;
    feature->Tick(mode);
}

} // namespace UFRActorLOD0
