// Verified Metal shadow-resource bridge for the character-snow package.
#pragma once

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <CommonCrypto/CommonDigest.h>
#import <objc/runtime.h>
#import <dispatch/dispatch.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <limits>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" const uint8_t ufr_character_snow_shader_package_begin[] __attribute__((weak_import));
extern "C" const uint8_t ufr_character_snow_shader_package_end[] __attribute__((weak_import));

namespace UFRCharacterSnowShadow {
struct FunctionRecord;
struct PairRecord;
}

@interface UFRCharacterSnowEncoderStateBox : NSObject {
@public
    void* state;
}
@end

@interface UFRCharacterSnowEncoderHooksBox : NSObject {
@public
    IMP pipelineSetter;
    IMP textureSetter;
    IMP samplerSetter;
    IMP lodSamplerSetter;
    IMP vertexBufferSetter;
}
@end

@interface UFRCharacterSnowComputeEncoderStateBox : NSObject {
@public
    void* state;
}
@end

@interface UFRCharacterSnowFunctionRecordBox : NSObject {
@public
    UFRCharacterSnowShadow::FunctionRecord* record;
}
@end

@interface UFRCharacterSnowPairRecordBox : NSObject {
@public
    UFRCharacterSnowShadow::PairRecord* record;
}
@end

namespace UFRCharacterSnowShadow {

static constexpr uint16_t NoBinding = 0xffff;
static constexpr uint16_t RoleVertex = 1;
static constexpr uint16_t RoleFragment = 2;
static constexpr size_t IndexBytes = 72;
static constexpr uint32_t MaxPayloadBytes = 64u * 1024u * 1024u;
static constexpr NSUInteger TextureSlotCount = 128;
static constexpr NSUInteger SamplerSlotCount = 32;
static constexpr NSUInteger VertexBufferSlotCount = 31;
static constexpr NSUInteger BindPositionAttribute = 14;
static constexpr NSUInteger BindNormalAttribute = 15;
static constexpr uint32_t VertexShaderConstantBufferMask = 0x1Fu; // buffers 0..4 used by CB/storage in all 112 vertex entries

static char g_libraryKey;
static char g_functionOwnerKey;
static char g_pairOwnerKey;
static char g_encoderStateKey;
static char g_encoderHooksKey;
static char g_skinningLibraryKey;
static char g_skinningFunctionKey;
static char g_skinningPipelineKey;
static char g_computeEncoderStateKey;
static std::atomic<bool> g_rtBindPoseEnabled{true};
static constexpr const char* FragmentSamplerStatesLODSelector =
    "setFragmentSamplerStates:lodMinClamps:lodMaxClamps:withRange:";
static std::atomic<uint64_t> g_textureSlotMaskLow{0};
static std::atomic<uint64_t> g_textureSlotMaskHigh{0};
static std::atomic<uint32_t> g_samplerSlotMask{0};
static thread_local unsigned t_buildingShadowDepth = 0;

struct ShadowBuildScope {
    ShadowBuildScope() { ++t_buildingShadowDepth; }
    ~ShadowBuildScope() { --t_buildingShadowDepth; }
    ShadowBuildScope(const ShadowBuildScope&) = delete;
    ShadowBuildScope& operator=(const ShadowBuildScope&) = delete;
};
static std::mutex g_pipelineEventMutex;
static std::string g_lastPipelineEvent = "none";

enum Counter : size_t {
    PackageEntries, PackageVertexEntries, PackageFragmentEntries,
    LibraryMatches, LibraryMisses, ShadowLibraries, ShadowLibraryFailures,
    OriginalFunctions, ShadowFunctions, FunctionFailures,
    OneSidedPairs, ProtocolMismatches, PairCandidates, PairSuccesses,
    PairCompileFailures, PairFallbacks, PipelineAssociations, PipelineSelections,
    TextureOverrides, SamplerOverrides, TextureRestores, SamplerRestores,
    PublishedTextureBypasses, SetterBypasses, Draws, Skipped,
    FunctionRecordReuses, FunctionRecordReleases, PairRecordReuses,
    PairRecordReleases, PipelineNativeSelections, PipelineSnowSelections,
    SkinningLibraries, SkinningPipelines, SkinningDispatches,
    SkinningRecordsMapped, SkinningGpuAddrMisses,
    RTBindPoseOverrides, RTBindPoseMisses, RTBindPoseAliases,
    VertexBufferBypasses, VertexBufferRestores,
    CounterCount
};

static const char* const CounterNames[CounterCount] = {
    "packageEntries", "packageVertexEntries", "packageFragmentEntries",
    "libraryMatches", "libraryMisses", "shadowLibraries", "shadowLibraryFailures",
    "originalFunctions", "shadowFunctions", "functionFailures",
    "oneSidedPairs", "protocolMismatches", "pairCandidates", "pairSuccesses",
    "pairCompileFailures", "pairFallbacks", "pipelineAssociations", "pipelineSelections",
    "textureOverrides", "samplerOverrides", "textureRestores", "samplerRestores",
    "publishedTextureBypasses", "setterBypasses", "draws", "skipped",
    "functionRecordReuses", "functionRecordReleases", "pairRecordReuses",
    "pairRecordReleases", "pipelineNativeSelections",
    "pipelineSnowSelections",
    "skinningLibraries", "skinningPipelines", "skinningDispatches",
    "skinningRecordsMapped", "skinningGpuAddrMisses",
    "rtBindPoseOverrides", "rtBindPoseMisses", "rtBindPoseAliases",
    "vertexBufferBypasses", "vertexBufferRestores"
};

static std::atomic<uint64_t> g_counters[CounterCount];
static void Inc(Counter counter) { g_counters[counter].fetch_add(1, std::memory_order_relaxed); }
static uint64_t Count(Counter counter) { return g_counters[counter].load(std::memory_order_relaxed); }

static uint16_t U16(const uint8_t* bytes) {
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8);
}
static uint32_t U32(const uint8_t* bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
        ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}
static uint64_t U64(const uint8_t* bytes) {
    uint64_t value = 0;
    for (unsigned shift = 0; shift < 64; shift += 8)
        value |= (uint64_t)bytes[shift / 8] << shift;
    return value;
}

static uint32_t Adler32(const uint8_t* bytes, size_t size) {
    uint32_t a = 1, b = 0;
    while (size) {
        const size_t block = std::min<size_t>(size, 5552);
        for (size_t index = 0; index < block; ++index) {
            a += bytes[index];
            b += a;
        }
        a %= 65521;
        b %= 65521;
        bytes += block;
        size -= block;
    }
    return (b << 16) | a;
}

using CompressionDecode = size_t (*)(uint8_t*, size_t, const uint8_t*, size_t, uint8_t*, int);
static CompressionDecode Decoder() {
    static CompressionDecode decoder = [] {
        void* handle = dlopen("/usr/lib/libcompression.dylib", RTLD_LAZY | RTLD_LOCAL);
        return handle ? reinterpret_cast<CompressionDecode>(
            dlsym(handle, "compression_decode_buffer")) : nullptr;
    }();
    return decoder;
}

static bool Inflate(const uint8_t* compressed, size_t compressedSize,
                    uint32_t rawSize, uint8_t* output) {
    if (!compressed || !output || compressedSize < 6 || !rawSize) return false;
    const uint8_t cmf = compressed[0], flg = compressed[1];
    if ((cmf & 15) != 8 || (cmf >> 4) > 7 ||
        (((unsigned)cmf << 8) | flg) % 31 || (flg & 32)) return false;
    const CompressionDecode decode = Decoder();
    if (!decode) return false;
    const size_t written = decode(output, rawSize, compressed + 2, compressedSize - 6,
                                  nullptr, 0x205);
    const uint32_t adler = ((uint32_t)compressed[compressedSize - 4] << 24) |
        ((uint32_t)compressed[compressedSize - 3] << 16) |
        ((uint32_t)compressed[compressedSize - 2] << 8) |
        compressed[compressedSize - 1];
    return written == rawSize && Adler32(output, rawSize) == adler;
}

struct Entry {
    uint32_t originalSize = 0;
    uint16_t role = 0;
    uint16_t texture = NoBinding;
    uint16_t sampler = NoBinding;
    uint16_t positionLocation = NoBinding;
    uint16_t normalLocation = NoBinding;
    uint32_t protocolId = 0;
    std::array<uint8_t, CC_SHA256_DIGEST_LENGTH> digest{};
    uint64_t offset = 0;
    uint32_t compressedSize = 0;
    uint32_t rawSize = 0;
};

struct LibraryRecord {
    const Entry* entry = nullptr;
    __strong id<MTLDevice> device = nil;
    __strong id<MTLLibrary> shadowLibrary = nil;
    enum class State : uint8_t { Idle, Building, Ready, Failed } state = State::Idle;
};

struct FunctionRecord {
    LibraryRecord* library = nullptr;
    __strong id<MTLFunction> shadowFunction = nil;
};

struct PairRecord {
    FunctionRecord* vertex = nullptr;
    FunctionRecord* fragment = nullptr;
    __strong UFRCharacterSnowFunctionRecordBox* vertexOwner = nil;
    __strong UFRCharacterSnowFunctionRecordBox* fragmentOwner = nil;
    __strong id<MTLRenderPipelineState> snowPipeline = nil;
    __weak id<MTLRenderPipelineState> nativePipeline = nil;
    NSUInteger posBufferIndex = NSNotFound;
    NSUInteger nrmBufferIndex = NSNotFound;
    NSUInteger bindPosBufferIndex = NSNotFound;
    NSUInteger bindNrmBufferIndex = NSNotFound;
    NSUInteger posStride = 0;
};

struct Package {
    const uint8_t* bytes = nullptr;
    size_t size = 0;
    std::vector<Entry> entries;
    std::unordered_map<uint32_t, std::vector<size_t>> sizeBuckets;
};

struct State {
    std::mutex mutex;
    bool initialized = false;
    bool enabled = false;
    bool active = false;
    std::string reason;
    Package package;
    std::vector<LibraryRecord> libraries;
    std::condition_variable libraryBuildCondition;
    __strong id<MTLTexture> texture = nil;
    __strong id<MTLSamplerState> sampler = nil;
    bool publicationReady = false;
};

static State& Current() {
    static State* state = new State;
    return *state;
}

static bool Parse(const uint8_t* bytes, size_t size, Package& package,
                  std::string& reason) {
    package = {};
    if (!bytes || size < 16 || std::memcmp(bytes, "UFRSNW02", 8)) {
        reason = "header";
        return false;
    }
    const uint32_t count = U32(bytes + 8);
    const size_t indexEnd = 16 + (size_t)count * IndexBytes;
    if (!count || count > (size - 16) / IndexBytes || indexEnd > size) {
        reason = "index";
        return false;
    }
    package.bytes = bytes;
    package.size = size;
    package.entries.reserve(count);
    std::vector<std::pair<uint64_t, uint64_t>> ranges;
    for (uint32_t index = 0; index < count; ++index) {
        const uint8_t* row = bytes + 16 + (size_t)index * IndexBytes;
        Entry entry;
        entry.originalSize = U32(row);
        entry.role = U16(row + 4);
        entry.texture = U16(row + 6);
        entry.sampler = U16(row + 8);
        entry.positionLocation = U16(row + 10);
        entry.normalLocation = U16(row + 12);
        entry.protocolId = U32(row + 16);
        std::memcpy(entry.digest.data(), row + 20, entry.digest.size());
        entry.offset = U64(row + 52);
        entry.compressedSize = U32(row + 60);
        entry.rawSize = U32(row + 64);
        if (!entry.originalSize || !entry.compressedSize || !entry.rawSize ||
            entry.rawSize > MaxPayloadBytes ||
            (entry.role != RoleVertex && entry.role != RoleFragment) ||
            entry.texture == NoBinding || entry.sampler == NoBinding ||
            entry.texture >= TextureSlotCount || entry.sampler >= SamplerSlotCount ||
            entry.positionLocation == NoBinding || entry.normalLocation == NoBinding ||
            entry.offset < indexEnd ||
            entry.offset > std::numeric_limits<uint64_t>::max() - entry.compressedSize ||
            entry.offset + entry.compressedSize > size) {
            reason = "entry";
            return false;
        }
        if (!package.entries.empty()) {
            const Entry& previous = package.entries.back();
            if (std::make_pair(previous.originalSize, previous.digest) >=
                std::make_pair(entry.originalSize, entry.digest)) {
                reason = "sort";
                return false;
            }
        }
        package.entries.push_back(entry);
        ranges.emplace_back(entry.offset, entry.offset + entry.compressedSize);
    }
    std::sort(ranges.begin(), ranges.end());
    uint64_t cursor = indexEnd;
    for (const auto& range : ranges) {
        if (range.first != cursor) {
            reason = "range";
            return false;
        }
        cursor = range.second;
    }
    if (cursor != size) {
        reason = "trailing";
        return false;
    }
    for (size_t index = 0; index < package.entries.size(); ++index) {
        const Entry& entry = package.entries[index];
        package.sizeBuckets[entry.originalSize].push_back(index);
    }
    return true;
}

static void Associate(id object, char* key, void* value) {
    if (object && value)
        objc_setAssociatedObject(object, key, [NSValue valueWithPointer:value],
                                 OBJC_ASSOCIATION_RETAIN);
}

static void* Associated(id object, char* key) {
    if (!object) return nullptr;
    id boxed = objc_getAssociatedObject(object, key);
    return [boxed isKindOfClass:[NSValue class]]
        ? ((NSValue*)boxed).pointerValue : nullptr;
}

static UFRCharacterSnowFunctionRecordBox* FunctionRecordOwner(id object) {
    return object ? (UFRCharacterSnowFunctionRecordBox*)
        objc_getAssociatedObject(object, &g_functionOwnerKey) : nil;
}

static UFRCharacterSnowPairRecordBox* PairRecordOwner(id object) {
    return object ? (UFRCharacterSnowPairRecordBox*)
        objc_getAssociatedObject(object, &g_pairOwnerKey) : nil;
}

static void SetPairRecordOwner(id object, UFRCharacterSnowPairRecordBox* owner) {
    if (object)
        objc_setAssociatedObject(object, &g_pairOwnerKey, owner, OBJC_ASSOCIATION_RETAIN);
}

static __attribute__((unused)) bool Initialize(bool enabled) {
    State& state = Current();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.initialized) return state.active;
    state.initialized = true;
    state.enabled = enabled;
    if (!enabled) {
        state.reason = "disabled";
        return false;
    }
    const uintptr_t begin = reinterpret_cast<uintptr_t>(
        ufr_character_snow_shader_package_begin);
    const uintptr_t end = reinterpret_cast<uintptr_t>(
        ufr_character_snow_shader_package_end);
    std::string reason;
    if (!begin || end <= begin ||
        !Parse(reinterpret_cast<const uint8_t*>(begin), end - begin,
               state.package, reason)) {
        state.reason = reason.empty() ? "package" : reason;
        ULog("[CHAR-SNOW-SHADER] package rejected reason=%s", state.reason.c_str());
        return false;
    }
    state.libraries.resize(state.package.entries.size());
    uint64_t textureMaskLow = 0;
    uint64_t textureMaskHigh = 0;
    uint32_t samplerMask = 0;
    for (size_t index = 0; index < state.libraries.size(); ++index) {
        const Entry& entry = state.package.entries[index];
        state.libraries[index].entry = &state.package.entries[index];
        Inc(PackageEntries);
        Inc(entry.role == RoleVertex
            ? PackageVertexEntries : PackageFragmentEntries);
        if (entry.role == RoleFragment) {
            if (entry.texture < 64)
                textureMaskLow |= UINT64_C(1) << entry.texture;
            else if (entry.texture < 128)
                textureMaskHigh |= UINT64_C(1) << (entry.texture - 64);
            if (entry.sampler < 32)
                samplerMask |= UINT32_C(1) << entry.sampler;
        }
    }
    g_textureSlotMaskLow.store(textureMaskLow, std::memory_order_relaxed);
    g_textureSlotMaskHigh.store(textureMaskHigh, std::memory_order_relaxed);
    g_samplerSlotMask.store(samplerMask, std::memory_order_relaxed);
    state.active = true;
    state.reason = "ready";
    ULog("[CHAR-SNOW-SHADER] package ready entries=%zu bytes=%zu vertex=%llu fragment=%llu",
         state.package.entries.size(), state.package.size,
         (unsigned long long)Count(PackageVertexEntries),
         (unsigned long long)Count(PackageFragmentEntries));
    return true;
}

static __attribute__((unused)) bool Enabled() { return Current().enabled; }
static bool Active() { return Current().active; }
static bool BuildingShadow() { return t_buildingShadowDepth != 0; }
static __attribute__((unused)) void SetRTBindPoseEnabled(bool enabled) {
    g_rtBindPoseEnabled.store(enabled, std::memory_order_release);
}
static __attribute__((unused)) bool RTBindPoseEnabled() {
    return g_rtBindPoseEnabled.load(std::memory_order_acquire);
}

// ---------------------------------------------------------------------------
// HGMeshSkinning.compute tracker: zero-copy skinnedBuffer -> originalBindPoseBuffer map
// ---------------------------------------------------------------------------
struct SkinningInfo {
    uint32_t vertexBufferAddress0;
    uint32_t vertexBufferAddress1;
    uint32_t vertexBufferOffset;
    uint32_t vertexBufferStride;
    uint32_t weightIndexAddress0;
    uint32_t weightIndexAddress1;
    uint32_t weightOffset;
    uint32_t indexOffset;
    uint32_t weightIndexStride;
    uint32_t packedInfo;
    uint32_t skinMatricesOffset;
    uint32_t startGroupId;
    uint32_t vertexCount;
    uint32_t outVertexOffset;
};
static_assert(sizeof(SkinningInfo) == 56, "HGMeshSkinning SkinningInfo must be 56 bytes");

struct TrackedBufferEntry {
    __weak id<MTLBuffer> buffer = nil;
    NSUInteger length = 0;
};

struct SkinnedInterval {
    uint64_t outStart = 0;
    uint64_t outEnd = 0;
    __weak id<MTLBuffer> bindBuffer = nil;
    uint64_t bindGpuAddress = 0;
    NSUInteger bindOffset = 0;
    uint32_t stride = 0;
    uint32_t vertexCount = 0;
    uint32_t packedInfo = 0;
};

struct SkinnedOutBufferRecord {
    __weak id<MTLBuffer> outBuffer = nil;
    uint64_t outGpuAddress = 0;
    std::vector<SkinnedInterval> intervals;
};

struct SkinningTrackerState {
    std::mutex mutex;
    std::map<uint64_t, TrackedBufferEntry> buffersByGpuAddr;
    std::unordered_map<uintptr_t, SkinnedOutBufferRecord> skinnedOutputs;
    uint64_t insertCount = 0;
};

static SkinningTrackerState& SkinningTracker() {
    static SkinningTrackerState* state = new SkinningTrackerState;
    return *state;
}

static uint64_t BufferGpuAddress(id<MTLBuffer> buffer) {
    if (!buffer) return 0;
    if (@available(macOS 13.0, iOS 16.0, macCatalyst 16.0, *)) {
        return buffer.gpuAddress;
    }
    return 0;
}

static __attribute__((unused)) void NoteBufferCreated(id bufferObj) {
    if (!Active() || !bufferObj) return;
    if (![bufferObj respondsToSelector:@selector(gpuAddress)] ||
        ![bufferObj respondsToSelector:@selector(length)]) return;
    id<MTLBuffer> buffer = (id<MTLBuffer>)bufferObj;
    const uint64_t gpuAddr = BufferGpuAddress(buffer);
    const NSUInteger length = buffer.length;
    if (!gpuAddr || !length) return;
    auto& st = SkinningTracker();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.buffersByGpuAddr[gpuAddr] = {buffer, length};
    if ((++st.insertCount & 2047u) == 0u) {
        for (auto it = st.buffersByGpuAddr.begin(); it != st.buffersByGpuAddr.end(); ) {
            if (!it->second.buffer) it = st.buffersByGpuAddr.erase(it);
            else ++it;
        }
        for (auto it = st.skinnedOutputs.begin(); it != st.skinnedOutputs.end(); ) {
            if (!it->second.outBuffer) it = st.skinnedOutputs.erase(it);
            else ++it;
        }
    }
}

static __attribute__((unused)) void NoteComputeUseResource(id resource) {
    if (!Active() || !resource) return;
    if ([resource conformsToProtocol:@protocol(MTLBuffer)])
        NoteBufferCreated(resource);
}

static bool ResolveBufferByGpuAddressLocked(
    SkinningTrackerState& st,
    uint64_t addr, uint64_t extraOffset, uint64_t byteSize,
    id<MTLBuffer> __strong& outBuf, NSUInteger& outOffset) {
    if (!addr || !byteSize) return false;
    auto it = st.buffersByGpuAddr.upper_bound(addr);
    if (it == st.buffersByGpuAddr.begin()) return false;
    --it;
    id<MTLBuffer> buf = it->second.buffer;
    if (!buf) {
        st.buffersByGpuAddr.erase(it);
        return false;
    }
    const uint64_t baseAddr = it->first;
    const uint64_t len = buf.length;
    if (BufferGpuAddress(buf) != baseAddr || addr < baseAddr || addr >= baseAddr + len)
        return false;
    const uint64_t subOffset = addr - baseAddr;
    if (extraOffset > len || subOffset > len - extraOffset) return false;
    const uint64_t totalOffset = subOffset + extraOffset;
    if (byteSize > len - totalOffset) return false;
    outBuf = buf;
    outOffset = static_cast<NSUInteger>(totalOffset);
    return true;
}

static __attribute__((unused)) void NoteComputeLibraryFromSource(id library, NSString* source) {
    if (!Active() || !library || !source) return;
    const NSUInteger len = source.length;
    if (len < 4000 || len > 65536) return;
    if ([source rangeOfString:@"vertexBufferAddress0"].location == NSNotFound ||
        [source rangeOfString:@"vertexBufferStride"].location == NSNotFound ||
        [source rangeOfString:@"outVertexOffset"].location == NSNotFound ||
        [source rangeOfString:@"skinMatricesOffset"].location == NSNotFound ||
        [source rangeOfString:@"startGroupId"].location == NSNotFound ||
        [source rangeOfString:@"type_StructuredBuffer_type_struct_2"].location == NSNotFound ||
        [source rangeOfString:@"computeMain"].location == NSNotFound) {
        return;
    }
    objc_setAssociatedObject(library, &g_skinningLibraryKey, @YES,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    Inc(SkinningLibraries);
    ULog("[CHAR-SNOW-SHADER] HGMeshSkinning compute library matched sourceLen=%lu",
         (unsigned long)len);
}

static __attribute__((unused)) void NoteComputeFunction(id function, id library, NSString* name) {
    if (!Active() || !function || !library) return;
    if (!objc_getAssociatedObject(library, &g_skinningLibraryKey)) return;
    if (name && ![name isEqualToString:@"computeMain"]) return;
    objc_setAssociatedObject(function, &g_skinningFunctionKey, @YES,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

static __attribute__((unused)) void NoteComputePipeline(id pipeline, id functionOrDescriptor) {
    if (!Active() || !pipeline || !functionOrDescriptor) return;
    id fn = functionOrDescriptor;
    if ([functionOrDescriptor respondsToSelector:@selector(computeFunction)])
        fn = [(MTLComputePipelineDescriptor*)functionOrDescriptor computeFunction];
    if (!fn || !objc_getAssociatedObject(fn, &g_skinningFunctionKey)) return;
    objc_setAssociatedObject(pipeline, &g_skinningPipelineKey, @YES,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    Inc(SkinningPipelines);
    ULog("[CHAR-SNOW-SHADER] HGMeshSkinning compute pipeline tracked");
}

struct ComputeEncoderState {
    bool isSkinningPipeline = false;
    id<MTLBuffer> __unsafe_unretained buffers[4] = {};
    NSUInteger offsets[4] = {};
};

static ComputeEncoderState* ComputeEncoder(id encoder, bool create) {
    if (!encoder) return nullptr;
    UFRCharacterSnowComputeEncoderStateBox* box =
        (UFRCharacterSnowComputeEncoderStateBox*)objc_getAssociatedObject(
            encoder, &g_computeEncoderStateKey);
    if (box) return static_cast<ComputeEncoderState*>(box->state);
    if (!create) return nullptr;
    box = [UFRCharacterSnowComputeEncoderStateBox new];
    box->state = new ComputeEncoderState;
    objc_setAssociatedObject(encoder, &g_computeEncoderStateKey, box,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return static_cast<ComputeEncoderState*>(box->state);
}

static __attribute__((unused)) bool IsSkinningComputeEncoder(id encoder) {
    if (!Active() || !RTBindPoseEnabled() || !encoder) return false;
    ComputeEncoderState* state = ComputeEncoder(encoder, false);
    return state && state->isSkinningPipeline;
}

static __attribute__((unused)) void ComputePipelineBound(id encoder, id pipeline) {
    if (!Active() || !encoder) return;
    const bool isSkinning = pipeline && objc_getAssociatedObject(pipeline, &g_skinningPipelineKey) != nil;
    ComputeEncoderState* state = ComputeEncoder(encoder, isSkinning);
    if (state) state->isSkinningPipeline = isSkinning;
}

static __attribute__((unused)) void ComputeBufferBound(
    id encoder, id<MTLBuffer> buffer, NSUInteger offset, NSUInteger index) {
    if (!Active() || !encoder || index >= 4) return;
    ComputeEncoderState* state = ComputeEncoder(encoder, buffer != nil);
    if (!state) return;
    state->buffers[index] = buffer;
    state->offsets[index] = offset;
}

static __attribute__((unused)) void ComputeBuffersBound(
    id encoder, const id<MTLBuffer> __unsafe_unretained* buffers,
    const NSUInteger* offsets, NSRange range) {
    if (!Active() || !encoder || !buffers || !offsets || !range.length || range.location >= 4) return;
    ComputeEncoderState* state = ComputeEncoder(encoder, true);
    if (!state) return;
    for (NSUInteger i = 0; i < range.length; ++i) {
        const NSUInteger slot = range.location + i;
        if (slot >= 4) break;
        state->buffers[slot] = buffers[i];
        state->offsets[slot] = offsets[i];
    }
}

static __attribute__((unused)) void ComputeBufferOffsetChanged(
    id encoder, NSUInteger offset, NSUInteger index) {
    if (!Active() || !encoder || index >= 4) return;
    ComputeEncoderState* state = ComputeEncoder(encoder, false);
    if (state) state->offsets[index] = offset;
}

static __attribute__((unused)) void ComputeEndEncoder(id encoder) {
    if (!encoder) return;
    objc_setAssociatedObject(encoder, &g_computeEncoderStateKey, nil,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

static __attribute__((unused)) void NoteComputeDispatch(
    id encoder, MTLSize grid, MTLSize tg) {
    if (!Active() || !encoder) return;
    ComputeEncoderState* state = ComputeEncoder(encoder, false);
    if (!state || !state->isSkinningPipeline) return;
    if (grid.width == 0 || grid.height != 1 || grid.depth != 1 || tg.width == 0) return;
    id<MTLBuffer> outBuf = state->buffers[1];
    id<MTLBuffer> infoBuf = state->buffers[2];
    id<MTLBuffer> idxBuf = state->buffers[3];
    if (!outBuf || !infoBuf || !idxBuf) return;
    if (infoBuf.storageMode == MTLStorageModePrivate ||
        idxBuf.storageMode == MTLStorageModePrivate) return;
    const void* infoContents = infoBuf.contents;
    const void* idxContents = idxBuf.contents;
    if (!infoContents || !idxContents) return;
    const NSUInteger outBaseOffset = state->offsets[1];
    const NSUInteger infoBaseOffset = state->offsets[2];
    const NSUInteger idxBaseOffset = state->offsets[3];
    if (outBaseOffset > outBuf.length || infoBaseOffset > infoBuf.length ||
        idxBaseOffset > idxBuf.length) return;
    const uint64_t idxNeedBytes = static_cast<uint64_t>(grid.width) * sizeof(uint32_t);
    if (idxNeedBytes > idxBuf.length - idxBaseOffset) return;
    const uint64_t infoAvailBytes = infoBuf.length - infoBaseOffset;
    const uint32_t* wgIndices = reinterpret_cast<const uint32_t*>(
        static_cast<const uint8_t*>(idxContents) + idxBaseOffset);
    const uint8_t* infoBytes = static_cast<const uint8_t*>(infoContents) + infoBaseOffset;

    Inc(SkinningDispatches);
    auto& tracker = SkinningTracker();
    std::lock_guard<std::mutex> lock(tracker.mutex);
    const uintptr_t outPtr = reinterpret_cast<uintptr_t>((__bridge void*)outBuf);
    const uint64_t outGpuAddr = BufferGpuAddress(outBuf);
    auto& rec = tracker.skinnedOutputs[outPtr];
    if (rec.outBuffer != outBuf || rec.outGpuAddress != outGpuAddr) {
        rec.outBuffer = outBuf;
        rec.outGpuAddress = outGpuAddr;
        rec.intervals.clear();
    }

    uint32_t lastInfoIdx = UINT32_MAX;
    for (NSUInteger wg = 0; wg < grid.width; ++wg) {
        const uint32_t infoIdx = wgIndices[wg];
        if (infoIdx == lastInfoIdx) continue;
        lastInfoIdx = infoIdx;
        const uint64_t infoRel = static_cast<uint64_t>(infoIdx) * sizeof(SkinningInfo);
        if (infoRel > infoAvailBytes || sizeof(SkinningInfo) > infoAvailBytes - infoRel)
            continue;
        SkinningInfo info{};
        std::memcpy(&info, infoBytes + infoRel, sizeof(SkinningInfo));
        if (!info.vertexCount || info.vertexBufferStride < 12u ||
            (info.vertexBufferStride & 3u) != 0u)
            continue;
        const uint64_t byteSize =
            static_cast<uint64_t>(info.vertexCount) * info.vertexBufferStride;
        const uint64_t outStart =
            static_cast<uint64_t>(outBaseOffset) + info.outVertexOffset;
        if (outStart > outBuf.length || byteSize > outBuf.length - outStart) continue;
        const uint64_t outEnd = outStart + byteSize;
        // Always invalidate any stale intervals overwritten in [outStart, outEnd)
        // BEFORE checking normal flags or GPU address resolution (fail-fast!).
        rec.intervals.erase(
            std::remove_if(rec.intervals.begin(), rec.intervals.end(),
                [outStart, outEnd](const SkinnedInterval& iv) {
                    return !(iv.outEnd <= outStart || iv.outStart >= outEnd) || !iv.bindBuffer;
                }),
            rec.intervals.end());
        if (info.vertexBufferStride < 16u || (info.packedInfo & 2u) == 0u)
            continue;
        const uint64_t bindGpuAddr =
            (static_cast<uint64_t>(info.vertexBufferAddress0) << 32) |
            static_cast<uint64_t>(info.vertexBufferAddress1);
        id<MTLBuffer> bindBuf = nil;
        NSUInteger bindOffset = 0;
        if (!ResolveBufferByGpuAddressLocked(
                tracker, bindGpuAddr, info.vertexBufferOffset, byteSize,
                bindBuf, bindOffset)) {
            Inc(SkinningGpuAddrMisses);
            continue;
        }
        rec.intervals.push_back(SkinnedInterval{
            outStart, outEnd, bindBuf, BufferGpuAddress(bindBuf), bindOffset,
            info.vertexBufferStride, info.vertexCount, info.packedInfo
        });
        Inc(SkinningRecordsMapped);
    }
}

enum class SkinnedLookup : uint8_t {
    NotSkinnedBuffer,
    Matched,
    SkinnedBufferMissed
};

static SkinnedLookup LookupComputeSkinnedBindPose(
    id<MTLBuffer> posBuf, NSUInteger posOffset, NSUInteger expectedStride,
    id<MTLDevice> expectedDevice,
    id<MTLBuffer> __strong& outBindBuf, NSUInteger& outBindOffset) {
    if (!posBuf) return SkinnedLookup::NotSkinnedBuffer;
    auto& tracker = SkinningTracker();
    std::lock_guard<std::mutex> lock(tracker.mutex);
    const uintptr_t ptr = reinterpret_cast<uintptr_t>((__bridge void*)posBuf);
    auto it = tracker.skinnedOutputs.find(ptr);
    if (it == tracker.skinnedOutputs.end()) return SkinnedLookup::NotSkinnedBuffer;
    const auto& rec = it->second;
    if (rec.outBuffer != posBuf || rec.outGpuAddress != BufferGpuAddress(posBuf))
        return SkinnedLookup::NotSkinnedBuffer;
    for (auto ivIt = rec.intervals.rbegin(); ivIt != rec.intervals.rend(); ++ivIt) {
        const auto& iv = *ivIt;
        if (posOffset >= iv.outStart && posOffset < iv.outEnd) {
            const uint64_t delta = posOffset - iv.outStart;
            if (!iv.stride || (delta % iv.stride) != 0)
                return SkinnedLookup::SkinnedBufferMissed;
            if (expectedStride && iv.stride != expectedStride)
                return SkinnedLookup::SkinnedBufferMissed;
            id<MTLBuffer> bindBuf = iv.bindBuffer;
            if (!bindBuf || BufferGpuAddress(bindBuf) != iv.bindGpuAddress ||
                (expectedDevice && bindBuf.device != expectedDevice))
                return SkinnedLookup::SkinnedBufferMissed;
            const uint64_t resolvedOffset = static_cast<uint64_t>(iv.bindOffset) + delta;
            if (resolvedOffset > bindBuf.length ||
                iv.stride > bindBuf.length - resolvedOffset)
                return SkinnedLookup::SkinnedBufferMissed;
            outBindBuf = bindBuf;
            outBindOffset = static_cast<NSUInteger>(resolvedOffset);
            return SkinnedLookup::Matched;
        }
    }
    return SkinnedLookup::SkinnedBufferMissed;
}

static bool SnowTextureSlot(NSUInteger index) {
    if (index < 64)
        return (g_textureSlotMaskLow.load(std::memory_order_relaxed) &
                (UINT64_C(1) << index)) != 0;
    if (index < 128)
        return (g_textureSlotMaskHigh.load(std::memory_order_relaxed) &
                (UINT64_C(1) << (index - 64))) != 0;
    return false;
}

static bool SnowSamplerSlot(NSUInteger index) {
    return index < SamplerSlotCount &&
        (g_samplerSlotMask.load(std::memory_order_relaxed) &
         (UINT32_C(1) << index)) != 0;
}

static __attribute__((unused)) bool PublishTexture(id<MTLTexture> texture) {
    id<MTLSamplerState> sampler = nil;
    if (texture) {
        MTLSamplerDescriptor* descriptor = [MTLSamplerDescriptor new];
        descriptor.minFilter = MTLSamplerMinMagFilterLinear;
        descriptor.magFilter = MTLSamplerMinMagFilterLinear;
        descriptor.mipFilter = MTLSamplerMipFilterLinear;
        descriptor.sAddressMode = MTLSamplerAddressModeRepeat;
        descriptor.tAddressMode = MTLSamplerAddressModeRepeat;
        descriptor.rAddressMode = MTLSamplerAddressModeRepeat;
        @try {
            sampler = [texture.device newSamplerStateWithDescriptor:descriptor];
        } @catch (NSException* exception) {
            ULog("[CHAR-SNOW-SHADER] sampler creation failed: %s",
                 exception.reason.UTF8String ?: "unavailable");
        }
    }
    State& state = Current();
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.texture = texture;
        state.sampler = sampler;
        state.publicationReady = texture != nil && sampler != nil;
    }
    ULog("[CHAR-SNOW-SHADER] texture published=%s sampler=%s ready=%s",
         texture ? "yes" : "no", sampler ? "yes" : "no",
         texture && sampler ? "yes" : "no");
    return texture != nil && sampler != nil;
}

static NSData* RawData(const Entry& entry) {
    State& state = Current();
    std::vector<uint8_t> raw(entry.rawSize);
    if (!Inflate(state.package.bytes + entry.offset, entry.compressedSize,
                 entry.rawSize, raw.data())) {
        ULog("[CHAR-SNOW-SHADER] payload inflate failed digest=%02x%02x%02x%02x",
             entry.digest[0], entry.digest[1], entry.digest[2], entry.digest[3]);
        return nil;
    }
    return [NSData dataWithBytes:raw.data() length:raw.size()];
}

static id<MTLLibrary> ShadowLibrary(LibraryRecord& record) {
    State& state = Current();
    id<MTLDevice> device = nil;
    const Entry* entry = nullptr;
    {
        std::unique_lock<std::mutex> lock(state.mutex);
        if (record.state == LibraryRecord::State::Ready)
            return record.shadowLibrary;
        if (record.state == LibraryRecord::State::Building) {
            state.libraryBuildCondition.wait(lock, [&record] {
                return record.state != LibraryRecord::State::Building;
            });
            return record.state == LibraryRecord::State::Ready
                ? record.shadowLibrary : nil;
        }
        if (record.state == LibraryRecord::State::Failed)
            return nil;
        if (!record.device || !record.entry) {
            record.state = LibraryRecord::State::Failed;
            Inc(ShadowLibraryFailures);
            state.libraryBuildCondition.notify_all();
            return nil;
        }
        record.state = LibraryRecord::State::Building;
        device = record.device;
        entry = record.entry;
    }

    NSData* raw = RawData(*entry);
    if (!raw) {
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            record.state = LibraryRecord::State::Failed;
        }
        state.libraryBuildCondition.notify_all();
        Inc(ShadowLibraryFailures);
        return nil;
    }

    ShadowBuildScope buildingShadow;
    NSError* error = nil;
    dispatch_data_t data = dispatch_data_create(
        raw.bytes, raw.length, nullptr, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
    id<MTLLibrary> library = nil;
    NSString* exceptionDetail = nil;
    @try {
        library = [device newLibraryWithData:data error:&error];
    } @catch (NSException* exception) {
        exceptionDetail = exception.reason ?: exception.name;
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        if (record.state == LibraryRecord::State::Building) {
            if (library) {
                record.shadowLibrary = library;
                record.state = LibraryRecord::State::Ready;
            } else {
                record.state = LibraryRecord::State::Failed;
            }
        }
        if (record.state == LibraryRecord::State::Ready)
            library = record.shadowLibrary;
    }
    state.libraryBuildCondition.notify_all();
    if (!library) {
        Inc(ShadowLibraryFailures);
        ULog("[CHAR-SNOW-SHADER] shadow library failed role=%u size=%u error=%s",
             entry->role, entry->originalSize,
             (exceptionDetail ?: error.description).UTF8String ?: "unavailable");
        return nil;
    }
    Inc(ShadowLibraries);
    return library;
}

static __attribute__((unused)) void LibraryCreated(
    id library, id<MTLDevice> device, dispatch_data_t input) {
    if (!Active() || BuildingShadow() || !library || !input) return;
    if (Associated(library, &g_libraryKey)) return;
    const void* mapped = nullptr;
    size_t size = 0;
    dispatch_data_t mapping = dispatch_data_create_map(input, &mapped, &size);
    if (!mapping || !mapped || !size) {
        Inc(LibraryMisses);
        return;
    }
    uint8_t digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(mapped, (CC_LONG)size, digest);
    State& state = Current();
    std::lock_guard<std::mutex> lock(state.mutex);
    auto bucket = state.package.sizeBuckets.find((uint32_t)size);
    if (bucket != state.package.sizeBuckets.end()) {
        for (size_t index : bucket->second) {
            const Entry& entry = state.package.entries[index];
            if (!std::memcmp(entry.digest.data(), digest, sizeof(digest))) {
                LibraryRecord& record = state.libraries[index];
                record.device = device;
                Associate(library, &g_libraryKey, &record);
                Inc(LibraryMatches);
                ULog("[CHAR-SNOW-SHADER] library matched role=%u size=%zu sha=%02x%02x%02x%02x",
                     entry.role, size, digest[0], digest[1], digest[2], digest[3]);
                return;
            }
        }
    }
    Inc(LibraryMisses);
}

static __attribute__((unused)) void FunctionCreated(
    id originalFunction, id library, NSString* name) {
    if (!Active() || BuildingShadow() || !originalFunction || !library) return;
    LibraryRecord* record = static_cast<LibraryRecord*>(
        Associated(library, &g_libraryKey));
    if (!record || !record->entry) return;
    const uint16_t role = record->entry->role;
    const MTLFunctionType type = [(id<MTLFunction>)originalFunction functionType];
    if ((role == RoleVertex && type != MTLFunctionTypeVertex) ||
        (role == RoleFragment && type != MTLFunctionTypeFragment)) {
        Inc(FunctionFailures);
        ULog("[CHAR-SNOW-SHADER] function stage mismatch role=%u type=%lu name=%s",
             role, (unsigned long)type, name.UTF8String ?: "unknown");
        return;
    }
    if (FunctionRecordOwner(originalFunction)) {
        Inc(FunctionRecordReuses);
        return;
    }
    Inc(OriginalFunctions);
    id<MTLLibrary> shadow = ShadowLibrary(*record);
    if (!shadow) {
        Inc(FunctionFailures);
        return;
    }
    NSString* shadowName = role == RoleVertex ? @"ufr_snow_vertex" : @"ufr_snow_fragment";
    ShadowBuildScope buildingShadow;
    id<MTLFunction> shadowFunction = [shadow newFunctionWithName:shadowName];
    if (!shadowFunction) {
        Inc(FunctionFailures);
        ULog("[CHAR-SNOW-SHADER] shadow function missing name=%s", shadowName.UTF8String);
        return;
    }
    UFRCharacterSnowFunctionRecordBox* owner =
        [[UFRCharacterSnowFunctionRecordBox alloc] init];
    FunctionRecord* function = new FunctionRecord;
    owner->record = function;
    function->library = record;
    function->shadowFunction = shadowFunction;
    objc_setAssociatedObject(originalFunction, &g_functionOwnerKey, owner,
                             OBJC_ASSOCIATION_RETAIN);
    Inc(ShadowFunctions);
}

static bool ProtocolMatches(const Entry& vertex, const Entry& fragment) {
    return vertex.role == RoleVertex && fragment.role == RoleFragment &&
        vertex.protocolId == fragment.protocolId &&
        vertex.texture == fragment.texture && vertex.sampler == fragment.sampler &&
        vertex.positionLocation == fragment.positionLocation &&
        vertex.normalLocation == fragment.normalLocation;
}

static std::string FunctionRecordSummary(const FunctionRecord* record) {
    if (!record) return "unmatched";
    if (!record->library || !record->library->entry) return "library=missing";
    const Entry& entry = *record->library->entry;
    char summary[192];
    std::snprintf(summary, sizeof(summary),
        "role=%u size=%u sha=%02x%02x%02x%02x protocol=%u shadow=%s",
        entry.role, entry.originalSize,
        entry.digest[0], entry.digest[1], entry.digest[2], entry.digest[3],
        entry.protocolId, record->shadowFunction ? "yes" : "no");
    return summary;
}

static std::string PairSummary(id descriptor) {
    __attribute__((objc_precise_lifetime))
    UFRCharacterSnowPairRecordBox* owner = PairRecordOwner(descriptor);
    PairRecord* pair = owner ? owner->record : nullptr;
    if (!pair) return "pair=missing";
    return std::string("pair vertex{") + FunctionRecordSummary(pair->vertex) +
        "} fragment{" + FunctionRecordSummary(pair->fragment) + "}";
}

static std::string ErrorSummary(NSError* error) {
    if (!error) return "error=none";
    NSString* detail = error.localizedDescription ?: @"";
    if (detail.length > 256) detail = [detail substringToIndex:256];
    std::string text = detail.UTF8String ?: "unavailable";
    for (char& character : text)
        if (character == '\n' || character == '\r' || character == '\t') character = ' ';
    return std::string("errorClass=") + class_getName(object_getClass(error)) +
        " errorDomain=" + (error.domain.UTF8String ?: "unknown") +
        " errorCode=" + std::to_string((long long)error.code) +
        " errorDetail=" + text;
}

static void RecordPipelineEvent(const std::string& event) {
    {
        std::lock_guard<std::mutex> lock(g_pipelineEventMutex);
        g_lastPipelineEvent = event;
    }
    ULog("[CHAR-SNOW-SHADER] %s", event.c_str());
}

static void LogPipelineRejection(
    const char* reason, SEL selector, FunctionRecord* vertex, FunctionRecord* fragment) {
    char prefix[192];
    std::snprintf(prefix, sizeof(prefix),
        "pipeline rejected reason=%s selector=%s",
        reason, selector ? sel_getName(selector) : "none");
    RecordPipelineEvent(std::string(prefix) +
        " vertex{" + FunctionRecordSummary(vertex) + "}" +
        " fragment{" + FunctionRecordSummary(fragment) + "}");
}

static __attribute__((unused)) id PreparePipelineDescriptor(id descriptor, SEL selector) {
    if (!Active() || BuildingShadow() || !descriptor || !selector) return nil;
    const char* name = sel_getName(selector);
    if (!strstr(name, "newRenderPipelineStateWithDescriptor")) return nil;
    if (![descriptor respondsToSelector:@selector(vertexFunction)] ||
        ![descriptor respondsToSelector:@selector(fragmentFunction)]) return nil;
    id vertex = [(MTLRenderPipelineDescriptor*)descriptor vertexFunction];
    id fragment = [(MTLRenderPipelineDescriptor*)descriptor fragmentFunction];
    __attribute__((objc_precise_lifetime))
    UFRCharacterSnowFunctionRecordBox* vertexOwner = FunctionRecordOwner(vertex);
    __attribute__((objc_precise_lifetime))
    UFRCharacterSnowFunctionRecordBox* fragmentOwner = FunctionRecordOwner(fragment);
    FunctionRecord* vertexRecord = vertexOwner ? vertexOwner->record : nullptr;
    FunctionRecord* fragmentRecord = fragmentOwner ? fragmentOwner->record : nullptr;
    if (!vertexRecord || !fragmentRecord) {
        if (vertexRecord || fragmentRecord) {
            Inc(OneSidedPairs);
            LogPipelineRejection("one-sided", selector, vertexRecord, fragmentRecord);
        }
        return nil;
    }
    if (!vertexRecord->library || !fragmentRecord->library ||
        !vertexRecord->library->entry || !fragmentRecord->library->entry ||
        !ProtocolMatches(*vertexRecord->library->entry,
                         *fragmentRecord->library->entry)) {
        Inc(ProtocolMismatches);
        LogPipelineRejection("protocol", selector, vertexRecord, fragmentRecord);
        return nil;
    }
    if (!vertexRecord->shadowFunction || !fragmentRecord->shadowFunction) {
        Inc(FunctionFailures);
        LogPipelineRejection("shadow-function", selector, vertexRecord, fragmentRecord);
        return nil;
    }
    MTLRenderPipelineDescriptor* copy =
        [(MTLRenderPipelineDescriptor*)descriptor copy];
    if (!copy) return nil;
    MTLVertexDescriptor* vd = copy.vertexDescriptor;
    if (!vd) {
        LogPipelineRejection("vertex-descriptor-missing", selector, vertexRecord, fragmentRecord);
        return nil;
    }
    MTLVertexAttributeDescriptor* posAttr = vd.attributes[0];
    MTLVertexAttributeDescriptor* nrmAttr = vd.attributes[2];
    if (!posAttr || !nrmAttr ||
        posAttr.format == MTLVertexFormatInvalid ||
        nrmAttr.format == MTLVertexFormatInvalid ||
        posAttr.bufferIndex >= VertexBufferSlotCount ||
        nrmAttr.bufferIndex >= VertexBufferSlotCount) {
        LogPipelineRejection("vertex-descriptor-attrs", selector, vertexRecord, fragmentRecord);
        return nil;
    }
    const NSUInteger posBufIdx = posAttr.bufferIndex;
    const NSUInteger nrmBufIdx = nrmAttr.bufferIndex;
    MTLVertexBufferLayoutDescriptor* posLayout = vd.layouts[posBufIdx];
    MTLVertexBufferLayoutDescriptor* nrmLayout = vd.layouts[nrmBufIdx];
    if (!posLayout || !nrmLayout || posLayout.stride == 0 || nrmLayout.stride == 0 ||
        posLayout.stepFunction != MTLVertexStepFunctionPerVertex ||
        nrmLayout.stepFunction != MTLVertexStepFunctionPerVertex) {
        LogPipelineRejection("vertex-descriptor-layout", selector, vertexRecord, fragmentRecord);
        return nil;
    }
    uint32_t usedBufMask = VertexShaderConstantBufferMask;
    for (NSUInteger i = 0; i < VertexBufferSlotCount; ++i) {
        MTLVertexAttributeDescriptor* a = vd.attributes[i];
        if (a && a.format != MTLVertexFormatInvalid && a.bufferIndex < VertexBufferSlotCount)
            usedBufMask |= (1u << a.bufferIndex);
        MTLVertexBufferLayoutDescriptor* l = vd.layouts[i];
        if (l && l.stride > 0)
            usedBufMask |= (1u << i);
    }
    auto allocFreeSlot = [&usedBufMask]() -> NSUInteger {
        for (int idx = (int)VertexBufferSlotCount - 1; idx >= 5; --idx) {
            if ((usedBufMask & (1u << idx)) == 0u) {
                usedBufMask |= (1u << idx);
                return (NSUInteger)idx;
            }
        }
        return NSNotFound;
    };
    const NSUInteger bindPosBufIdx = allocFreeSlot();
    const NSUInteger bindNrmBufIdx = (nrmBufIdx == posBufIdx) ? bindPosBufIdx : allocFreeSlot();
    if (bindPosBufIdx == NSNotFound || bindNrmBufIdx == NSNotFound) {
        LogPipelineRejection("vertex-buffer-slot-exhausted", selector, vertexRecord, fragmentRecord);
        return nil;
    }
    vd.attributes[BindPositionAttribute].format = posAttr.format;
    vd.attributes[BindPositionAttribute].offset = posAttr.offset;
    vd.attributes[BindPositionAttribute].bufferIndex = bindPosBufIdx;
    vd.attributes[BindNormalAttribute].format = nrmAttr.format;
    vd.attributes[BindNormalAttribute].offset = nrmAttr.offset;
    vd.attributes[BindNormalAttribute].bufferIndex = bindNrmBufIdx;
    vd.layouts[bindPosBufIdx].stride = posLayout.stride;
    vd.layouts[bindPosBufIdx].stepFunction = posLayout.stepFunction;
    vd.layouts[bindPosBufIdx].stepRate = posLayout.stepRate;
    if (bindNrmBufIdx != bindPosBufIdx) {
        vd.layouts[bindNrmBufIdx].stride = nrmLayout.stride;
        vd.layouts[bindNrmBufIdx].stepFunction = nrmLayout.stepFunction;
        vd.layouts[bindNrmBufIdx].stepRate = nrmLayout.stepRate;
    }
    copy.vertexFunction = vertexRecord->shadowFunction;
    copy.fragmentFunction = fragmentRecord->shadowFunction;
    UFRCharacterSnowPairRecordBox* pairOwner =
        [[UFRCharacterSnowPairRecordBox alloc] init];
    PairRecord* pair = new PairRecord;
    pairOwner->record = pair;
    pair->vertex = vertexRecord;
    pair->fragment = fragmentRecord;
    pair->vertexOwner = vertexOwner;
    pair->fragmentOwner = fragmentOwner;
    pair->posBufferIndex = posBufIdx;
    pair->nrmBufferIndex = nrmBufIdx;
    pair->bindPosBufferIndex = bindPosBufIdx;
    pair->bindNrmBufferIndex = bindNrmBufIdx;
    pair->posStride = posLayout.stride;
    SetPairRecordOwner(copy, pairOwner);
    Inc(PairCandidates);
    return copy;
}

static __attribute__((unused)) void PipelineCreated(
    id snowPipeline, id nativePipeline, id descriptor,
    SEL selector = nullptr) {
    __attribute__((objc_precise_lifetime))
    UFRCharacterSnowPairRecordBox* owner = PairRecordOwner(descriptor);
    PairRecord* pair = owner ? owner->record : nullptr;
    if (!snowPipeline || !nativePipeline || snowPipeline == nativePipeline || !pair) {
        SetPairRecordOwner(descriptor, nil);
        return;
    }
    pair->snowPipeline = snowPipeline;
    pair->nativePipeline = nativePipeline;
    SetPairRecordOwner(nativePipeline, owner);
    Inc(PipelineAssociations);
    Inc(PairSuccesses);
    char prefix[192];
    std::snprintf(prefix, sizeof(prefix),
        "pipeline created selector=%s", selector ? sel_getName(selector) : "none");
    const std::string summary = PairSummary(descriptor);
    RecordPipelineEvent(std::string(prefix) + " " + summary);
    SetPairRecordOwner(descriptor, nil);
}

static __attribute__((unused)) void PipelineFallback(
    id descriptor, SEL selector = nullptr, NSError* error = nil) {
    __attribute__((objc_precise_lifetime))
    UFRCharacterSnowPairRecordBox* owner = PairRecordOwner(descriptor);
    PairRecord* pair = owner ? owner->record : nullptr;
    if (pair) Inc(PairCompileFailures);
    Inc(PairFallbacks);
    char prefix[224];
    std::snprintf(prefix, sizeof(prefix),
        "pipeline fallback reason=shadow-compile-failed selector=%s",
        selector ? sel_getName(selector) : "none");
    const std::string summary = PairSummary(descriptor);
    RecordPipelineEvent(std::string(prefix) + " " + summary +
                        " " + ErrorSummary(error));
    SetPairRecordOwner(descriptor, nil);
}

static __attribute__((unused)) void PipelineAsyncSkipped(SEL selector) {
    Inc(Skipped);
    static std::atomic<unsigned> logged{0};
    if (logged.fetch_add(1, std::memory_order_relaxed) >= 8) return;
    char event[192];
    std::snprintf(event, sizeof(event),
        "pipeline shadow skipped reason=no-completion selector=%s",
        selector ? sel_getName(selector) : "none");
    RecordPipelineEvent(event);
}

struct TextureSlot {
    __unsafe_unretained id<MTLTexture> value = nil;
    bool bound = false;
};

struct SamplerSlot {
    __unsafe_unretained id<MTLSamplerState> value = nil;
    bool bound = false;
    bool lodClamped = false;
    float lodMinClamp = 0;
    float lodMaxClamp = 0;
};

template <typename Slot>
struct CompactBindingTable {
    struct Entry {
        NSUInteger index = 0;
        Slot slot;
    };

    std::vector<Entry> entries;

    const Slot* Find(NSUInteger index) const {
        const auto iterator = std::lower_bound(
            entries.begin(), entries.end(), index,
            [](const Entry& entry, NSUInteger value) {
                return entry.index < value;
            });
        return iterator != entries.end() && iterator->index == index
            ? &iterator->slot : nullptr;
    }

    Slot* Find(NSUInteger index) {
        const auto iterator = std::lower_bound(
            entries.begin(), entries.end(), index,
            [](const Entry& entry, NSUInteger value) {
                return entry.index < value;
            });
        return iterator != entries.end() && iterator->index == index
            ? &iterator->slot : nullptr;
    }

    void Set(NSUInteger index, Slot slot) {
        const auto iterator = std::lower_bound(
            entries.begin(), entries.end(), index,
            [](const Entry& entry, NSUInteger value) {
                return entry.index < value;
            });
        if (iterator != entries.end() && iterator->index == index)
            iterator->slot = slot;
        else
            entries.insert(iterator, {index, slot});
    }

    size_t size() const { return entries.size(); }
    size_t capacity() const { return entries.capacity(); }
};

struct VertexBufferSlot {
    __unsafe_unretained id<MTLBuffer> value = nil;
    NSUInteger offset = 0;
    bool bound = false;
    bool isBytes = false;
};

struct EncoderState {
    PairRecord* pair = nullptr;
    __strong UFRCharacterSnowPairRecordBox* pairOwner = nil;
    __strong id<MTLRenderPipelineState> requestedNativePipeline = nil;
    __strong id<MTLRenderPipelineState> boundPipeline = nil;
    IMP pipelineSetter = nullptr;
    IMP textureSetter = nullptr;
    IMP samplerSetter = nullptr;
    IMP lodSamplerSetter = nullptr;
    IMP vertexBufferSetter = nullptr;
    CompactBindingTable<TextureSlot> textures;
    CompactBindingTable<SamplerSlot> samplers;
    std::array<VertexBufferSlot, VertexBufferSlotCount> vertexBuffers{};
};

static std::mutex g_encoderHooksMutex;

static UFRCharacterSnowEncoderHooksBox* EncoderHooksLocked(
    Class encoderClass, bool create) {
    if (!encoderClass) return nil;
    UFRCharacterSnowEncoderHooksBox* hooks =
        (UFRCharacterSnowEncoderHooksBox*)objc_getAssociatedObject(
            encoderClass, &g_encoderHooksKey);
    if (!hooks && create) {
        hooks = [UFRCharacterSnowEncoderHooksBox new];
        objc_setAssociatedObject(encoderClass, &g_encoderHooksKey, hooks,
                                 OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    return hooks;
}

static __attribute__((unused)) void SetEncoderSetter(
    Class encoderClass, bool sampler, IMP implementation) {
    if (!encoderClass || !implementation) return;
    std::lock_guard<std::mutex> lock(g_encoderHooksMutex);
    UFRCharacterSnowEncoderHooksBox* hooks =
        EncoderHooksLocked(encoderClass, true);
    if (sampler) hooks->samplerSetter = implementation;
    else hooks->textureSetter = implementation;
}

static __attribute__((unused)) void SetEncoderLODSamplerSetter(
    Class encoderClass, IMP implementation) {
    if (!encoderClass || !implementation) return;
    std::lock_guard<std::mutex> lock(g_encoderHooksMutex);
    UFRCharacterSnowEncoderHooksBox* hooks =
        EncoderHooksLocked(encoderClass, true);
    hooks->lodSamplerSetter = implementation;
}

static __attribute__((unused)) void SetEncoderPipelineSetter(
    Class encoderClass, IMP implementation) {
    if (!encoderClass || !implementation) return;
    std::lock_guard<std::mutex> lock(g_encoderHooksMutex);
    UFRCharacterSnowEncoderHooksBox* hooks =
        EncoderHooksLocked(encoderClass, true);
    hooks->pipelineSetter = implementation;
}

static __attribute__((unused)) void SetEncoderVertexBufferSetter(
    Class encoderClass, IMP implementation) {
    if (!encoderClass || !implementation) return;
    std::lock_guard<std::mutex> lock(g_encoderHooksMutex);
    UFRCharacterSnowEncoderHooksBox* hooks =
        EncoderHooksLocked(encoderClass, true);
    hooks->vertexBufferSetter = implementation;
}

static void EncoderSetters(
    Class encoderClass, IMP* textureSetter, IMP* samplerSetter,
    IMP* lodSamplerSetter) {
    if (textureSetter) *textureSetter = nullptr;
    if (samplerSetter) *samplerSetter = nullptr;
    if (lodSamplerSetter) *lodSamplerSetter = nullptr;
    if (!encoderClass) return;
    std::lock_guard<std::mutex> lock(g_encoderHooksMutex);
    UFRCharacterSnowEncoderHooksBox* hooks =
        EncoderHooksLocked(encoderClass, false);
    if (!hooks) return;
    if (textureSetter) *textureSetter = hooks->textureSetter;
    if (samplerSetter) *samplerSetter = hooks->samplerSetter;
    if (lodSamplerSetter) *lodSamplerSetter = hooks->lodSamplerSetter;
}

static __attribute__((unused)) IMP EncoderSetter(
    Class encoderClass, bool sampler) {
    IMP textureSetter = nullptr;
    IMP samplerSetter = nullptr;
    EncoderSetters(encoderClass, &textureSetter, &samplerSetter, nullptr);
    return sampler ? samplerSetter : textureSetter;
}

static __attribute__((unused)) IMP EncoderLODSamplerSetter(Class encoderClass) {
    IMP lodSamplerSetter = nullptr;
    EncoderSetters(encoderClass, nullptr, nullptr, &lodSamplerSetter);
    return lodSamplerSetter;
}

static __attribute__((unused)) IMP EncoderPipelineSetter(Class encoderClass) {
    if (!encoderClass) return nullptr;
    std::lock_guard<std::mutex> lock(g_encoderHooksMutex);
    UFRCharacterSnowEncoderHooksBox* hooks =
        EncoderHooksLocked(encoderClass, false);
    return hooks ? hooks->pipelineSetter : nullptr;
}

static __attribute__((unused)) IMP EncoderVertexBufferSetter(Class encoderClass) {
    if (!encoderClass) return nullptr;
    std::lock_guard<std::mutex> lock(g_encoderHooksMutex);
    UFRCharacterSnowEncoderHooksBox* hooks =
        EncoderHooksLocked(encoderClass, false);
    return hooks ? hooks->vertexBufferSetter : nullptr;
}

static void RefreshEncoderSetters(EncoderState* state, id encoder) {
    if (!state || !encoder) return;
    IMP textureSetter = nullptr;
    IMP samplerSetter = nullptr;
    IMP lodSamplerSetter = nullptr;
    EncoderSetters(object_getClass(encoder), &textureSetter, &samplerSetter,
                   &lodSamplerSetter);
    if (textureSetter) state->textureSetter = textureSetter;
    if (samplerSetter) state->samplerSetter = samplerSetter;
    if (lodSamplerSetter) state->lodSamplerSetter = lodSamplerSetter;
    IMP pipelineSetter = EncoderPipelineSetter(object_getClass(encoder));
    if (pipelineSetter) state->pipelineSetter = pipelineSetter;
    IMP vertexBufferSetter = EncoderVertexBufferSetter(object_getClass(encoder));
    if (vertexBufferSetter) state->vertexBufferSetter = vertexBufferSetter;
}

static std::atomic<bool> g_fastHooksEnabled{false};
static thread_local id __unsafe_unretained t_snowLastEncoder = nil;
static thread_local EncoderState* t_snowLastState = nullptr;

static __attribute__((unused)) void SetFastHooksEnabled(bool enabled) {
    g_fastHooksEnabled.store(enabled, std::memory_order_release);
}
static __attribute__((unused)) bool FastHooksEnabled() {
    return g_fastHooksEnabled.load(std::memory_order_relaxed);
}

static __attribute__((unused)) void BeginEncoder(id encoder) {
    if (!encoder || !FastHooksEnabled()) return;
    t_snowLastEncoder = encoder;
    t_snowLastState = nullptr;
}

static EncoderState* Encoder(id encoder, bool create) {
    if (!encoder) return nullptr;
    const bool fast = FastHooksEnabled();
    if (fast && encoder == t_snowLastEncoder) {
        if (t_snowLastState || !create) return t_snowLastState;
    }
    UFRCharacterSnowEncoderStateBox* box = (UFRCharacterSnowEncoderStateBox*)
        objc_getAssociatedObject(encoder, &g_encoderStateKey);
    if (box) {
        auto* st = static_cast<EncoderState*>(box->state);
        if (fast) { t_snowLastEncoder = encoder; t_snowLastState = st; }
        return st;
    }
    if (!create) {
        if (fast) { t_snowLastEncoder = encoder; t_snowLastState = nullptr; }
        return nullptr;
    }
    box = [UFRCharacterSnowEncoderStateBox new];
    box->state = new EncoderState;
    RefreshEncoderSetters(static_cast<EncoderState*>(box->state), encoder);
    objc_setAssociatedObject(encoder, &g_encoderStateKey, box,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    auto* st = static_cast<EncoderState*>(box->state);
    if (fast) { t_snowLastEncoder = encoder; t_snowLastState = st; }
    return st;
}

static __attribute__((unused)) void PipelineBound(id encoder, id pipeline) {
    if (!encoder) return;
    UFRCharacterSnowPairRecordBox* owner = PairRecordOwner(pipeline);
    PairRecord* pair = owner ? owner->record : nullptr;
    EncoderState* state = Encoder(encoder, pair != nullptr);
    if (!state) return;
    if (!state->pipelineSetter || !state->textureSetter ||
        !state->samplerSetter || !state->lodSamplerSetter ||
        !state->vertexBufferSetter)
        RefreshEncoderSetters(state, encoder);
    const bool tracked = pair &&
        pipeline == pair->nativePipeline &&
        pipeline != pair->snowPipeline;
    state->pair = tracked ? pair : nullptr;
    state->pairOwner = tracked ? owner : nil;
    state->requestedNativePipeline = tracked ? pipeline : nil;
    state->boundPipeline = pipeline;
    if (tracked) {
        Inc(PipelineSelections);
        Inc(PipelineNativeSelections);
    }
}

static __attribute__((unused)) void FragmentTextureBound(
    id encoder, id<MTLTexture> texture, NSUInteger index) {
    if (!Active() || !SnowTextureSlot(index)) return;
    EncoderState* state = Encoder(encoder, true);
    if (state && (!state->textureSetter || !state->samplerSetter ||
                  !state->lodSamplerSetter)) {
        RefreshEncoderSetters(state, encoder);
    }
    if (state)
        state->textures.Set(index, {texture, true});
}

static __attribute__((unused)) void FragmentSamplerBound(
    id encoder, id<MTLSamplerState> sampler, NSUInteger index) {
    if (!Active() || !SnowSamplerSlot(index)) return;
    EncoderState* state = Encoder(encoder, true);
    if (state && (!state->textureSetter || !state->samplerSetter ||
                  !state->lodSamplerSetter)) {
        RefreshEncoderSetters(state, encoder);
    }
    if (state)
        state->samplers.Set(index, {sampler, true});
}

static __attribute__((unused)) void FragmentSamplerLODBound(
    id encoder, id<MTLSamplerState> sampler, float lodMinClamp,
    float lodMaxClamp, NSUInteger index) {
    if (!Active() || !SnowSamplerSlot(index)) return;
    EncoderState* state = Encoder(encoder, true);
    if (state && (!state->textureSetter || !state->samplerSetter ||
                  !state->lodSamplerSetter)) {
        RefreshEncoderSetters(state, encoder);
    }
    if (state)
        state->samplers.Set(
            index, {sampler, true, true, lodMinClamp, lodMaxClamp});
}

static __attribute__((unused)) void FragmentSamplersBound(
    id encoder, const id<MTLSamplerState> __unsafe_unretained* samplers,
    NSRange range) {
    if (!Active() || !samplers || !range.length) return;
    bool relevant = false;
    for (NSUInteger index = 0; index < range.length && !relevant; ++index)
        relevant = SnowSamplerSlot(range.location + index);
    if (!relevant) return;
    EncoderState* state = Encoder(encoder, true);
    if (!state) return;
    if (!state->textureSetter || !state->samplerSetter ||
        !state->lodSamplerSetter)
        RefreshEncoderSetters(state, encoder);
    for (NSUInteger index = 0; index < range.length; ++index) {
        const NSUInteger slot = range.location + index;
        if (SnowSamplerSlot(slot))
            state->samplers.Set(slot, {samplers[index], true});
    }
}

static __attribute__((unused)) void FragmentSamplersLODBound(
    id encoder, const id<MTLSamplerState> __unsafe_unretained* samplers,
    const float* lodMinClamps, const float* lodMaxClamps, NSRange range) {
    if (!Active() || !samplers || !lodMinClamps || !lodMaxClamps ||
        !range.length) return;
    bool relevant = false;
    for (NSUInteger index = 0; index < range.length && !relevant; ++index)
        relevant = SnowSamplerSlot(range.location + index);
    if (!relevant) return;
    EncoderState* state = Encoder(encoder, true);
    if (!state) return;
    if (!state->textureSetter || !state->samplerSetter ||
        !state->lodSamplerSetter)
        RefreshEncoderSetters(state, encoder);
    for (NSUInteger index = 0; index < range.length; ++index) {
        const NSUInteger slot = range.location + index;
        if (SnowSamplerSlot(slot))
            state->samplers.Set(
                slot, {samplers[index], true, true,
                       lodMinClamps[index], lodMaxClamps[index]});
    }
}

static __attribute__((unused)) void VertexBufferBound(
    id encoder, id<MTLBuffer> buffer, NSUInteger offset, NSUInteger index) {
    if (!Active() || !encoder || index >= VertexBufferSlotCount) return;
    EncoderState* state = Encoder(encoder, true);
    if (!state) return;
    if (!state->vertexBufferSetter) RefreshEncoderSetters(state, encoder);
    state->vertexBuffers[index] = {buffer, offset, true, false};
}

static __attribute__((unused)) void VertexBuffersBound(
    id encoder, const id<MTLBuffer> __unsafe_unretained* buffers,
    const NSUInteger* offsets, NSRange range) {
    if (!Active() || !encoder || !buffers || !offsets || !range.length ||
        range.location >= VertexBufferSlotCount) return;
    EncoderState* state = Encoder(encoder, true);
    if (!state) return;
    if (!state->vertexBufferSetter) RefreshEncoderSetters(state, encoder);
    for (NSUInteger i = 0; i < range.length; ++i) {
        const NSUInteger slot = range.location + i;
        if (slot >= VertexBufferSlotCount) break;
        state->vertexBuffers[slot] = {buffers[i], offsets[i], true, false};
    }
}

static __attribute__((unused)) void VertexBufferOffsetChanged(
    id encoder, NSUInteger offset, NSUInteger index) {
    if (!Active() || !encoder || index >= VertexBufferSlotCount) return;
    EncoderState* state = Encoder(encoder, false);
    if (state) state->vertexBuffers[index].offset = offset;
}

static __attribute__((unused)) void VertexBytesBound(
    id encoder, NSUInteger index) {
    if (!Active() || !encoder || index >= VertexBufferSlotCount) return;
    EncoderState* state = Encoder(encoder, false);
    if (state) state->vertexBuffers[index] = {nil, 0, true, true};
}

static __attribute__((unused)) void EndEncoder(id encoder) {
    if (!encoder) return;
    const bool fast = FastHooksEnabled();
    if (fast && t_snowLastEncoder == encoder) {
        const bool hadState = (t_snowLastState != nullptr);
        t_snowLastEncoder = nil;
        t_snowLastState = nullptr;
        if (!hadState) return;
    }
    objc_setAssociatedObject(encoder, &g_encoderStateKey, nil,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

struct DrawScope {
    id encoder = nil;
    EncoderState* state = nullptr;
    PairRecord* pair = nullptr;
    bool restoreTexture = false;
    bool restoreSampler = false;
    bool restoreBindPosBuffer = false;
    bool restoreBindNrmBuffer = false;
    __strong id<MTLTexture> publishedTexture = nil;
    __strong id<MTLSamplerState> publishedSampler = nil;
    __strong id<MTLTexture> previousTexture = nil;
    __strong id<MTLSamplerState> previousSampler = nil;
    __strong id<MTLBuffer> previousBindPosBuffer = nil;
    NSUInteger previousBindPosOffset = 0;
    __strong id<MTLBuffer> previousBindNrmBuffer = nil;
    NSUInteger previousBindNrmOffset = 0;
    __strong id<MTLBuffer> resolvedBindBuffer = nil;
    bool previousSamplerLODClamped = false;
    float previousLODMinClamp = 0;
    float previousLODMaxClamp = 0;

    explicit DrawScope(id value) : encoder(value) {
        if (!Active() || !encoder) return;
        state = Encoder(encoder, false);
        pair = state ? state->pair : nullptr;
        if (!pair || !pair->fragment || !pair->fragment->library ||
            !pair->fragment->library->entry) return;
        Inc(Draws);
        const Entry& entry = *pair->fragment->library->entry;
        IMP pipelineSetter = state->pipelineSetter;
        IMP textureSetter = state->textureSetter;
        IMP samplerSetter = state->samplerSetter;
        IMP vertexBufferSetter = state->vertexBufferSetter;
        if (!pipelineSetter || !textureSetter || !samplerSetter ||
            !vertexBufferSetter ||
            pair->posBufferIndex >= VertexBufferSlotCount ||
            pair->nrmBufferIndex >= VertexBufferSlotCount ||
            pair->bindPosBufferIndex >= VertexBufferSlotCount ||
            pair->bindNrmBufferIndex >= VertexBufferSlotCount ||
            !state->requestedNativePipeline || !pair->snowPipeline ||
            !pair->nativePipeline ||
            state->requestedNativePipeline != pair->nativePipeline) {
            Inc(SetterBypasses);
            return;
        }
        const SamplerSlot* previousSamplerSlot =
            state->samplers.Find(entry.sampler);
        const bool previousClamped =
            previousSamplerSlot && previousSamplerSlot->bound &&
            previousSamplerSlot->lodClamped;
        if (previousClamped && !state->lodSamplerSetter) {
            Inc(SetterBypasses);
            return;
        }
        const VertexBufferSlot& posSlot = state->vertexBuffers[pair->posBufferIndex];
        const VertexBufferSlot& nrmSlot = state->vertexBuffers[pair->nrmBufferIndex];
        if (!posSlot.bound || !posSlot.value || posSlot.isBytes ||
            !nrmSlot.bound || !nrmSlot.value || nrmSlot.isBytes) {
            Inc(VertexBufferBypasses);
            return;
        }
        previousSampler = previousSamplerSlot && previousSamplerSlot->bound
            ? previousSamplerSlot->value : nil;
        previousSamplerLODClamped = previousClamped;
        if (previousSamplerSlot) {
            previousLODMinClamp = previousSamplerSlot->lodMinClamp;
            previousLODMaxClamp = previousSamplerSlot->lodMaxClamp;
        }
        const TextureSlot* previousTextureSlot =
            state->textures.Find(entry.texture);
        previousTexture = previousTextureSlot && previousTextureSlot->bound
            ? previousTextureSlot->value : nil;

        State& core = Current();
        {
            std::lock_guard<std::mutex> lock(core.mutex);
            if (!core.publicationReady || !core.texture || !core.sampler)
                return;
            publishedTexture = core.texture;
            publishedSampler = core.sampler;
        }
        id<MTLDevice> requestedDevice = state->requestedNativePipeline.device;
        if (!requestedDevice || requestedDevice != publishedTexture.device ||
            requestedDevice != pair->snowPipeline.device) {
            Inc(PublishedTextureBypasses);
            return;
        }

        // Resolve dual-stream static Bind-Pose vertex buffer (zero-copy).
        id<MTLBuffer> chosenPosBuf = posSlot.value;
        NSUInteger chosenPosOffset = posSlot.offset;
        id<MTLBuffer> chosenNrmBuf = nrmSlot.value;
        NSUInteger chosenNrmOffset = nrmSlot.offset;
        if (pair->bindPosBufferIndex == pair->bindNrmBufferIndex) {
            NSUInteger resolvedOffset = 0;
            const SkinnedLookup lookup = LookupComputeSkinnedBindPose(
                posSlot.value, posSlot.offset, pair->posStride, requestedDevice,
                resolvedBindBuffer, resolvedOffset);
            if (lookup == SkinnedLookup::Matched) {
                if (RTBindPoseEnabled()) {
                    chosenPosBuf = resolvedBindBuffer;
                    chosenPosOffset = resolvedOffset;
                    chosenNrmBuf = resolvedBindBuffer;
                    chosenNrmOffset = resolvedOffset;
                    Inc(RTBindPoseOverrides);
                } else {
                    Inc(RTBindPoseAliases);
                }
            } else if (lookup == SkinnedLookup::SkinnedBufferMissed) {
                if (RTBindPoseEnabled()) {
                    Inc(RTBindPoseMisses);
                    return; // Fail fast: keep native pipeline rather than rendering sliding snow.
                }
                Inc(RTBindPoseAliases);
            } else {
                Inc(RTBindPoseAliases);
            }
        } else {
            Inc(RTBindPoseAliases);
        }

        const VertexBufferSlot& prevBindPos = state->vertexBuffers[pair->bindPosBufferIndex];
        if ((prevBindPos.bound && prevBindPos.isBytes) ||
            (pair->bindNrmBufferIndex != pair->bindPosBufferIndex &&
             state->vertexBuffers[pair->bindNrmBufferIndex].bound &&
             state->vertexBuffers[pair->bindNrmBufferIndex].isBytes)) {
            Inc(VertexBufferBypasses);
            return;
        }
        previousBindPosBuffer = prevBindPos.bound ? prevBindPos.value : nil;
        previousBindPosOffset = prevBindPos.bound ? prevBindPos.offset : 0;
        restoreBindPosBuffer = true;
        ((void(*)(id, SEL, id, NSUInteger, NSUInteger))vertexBufferSetter)(
            encoder, @selector(setVertexBuffer:offset:atIndex:),
            chosenPosBuf, chosenPosOffset, pair->bindPosBufferIndex);
        if (pair->bindNrmBufferIndex != pair->bindPosBufferIndex) {
            const VertexBufferSlot& prevBindNrm = state->vertexBuffers[pair->bindNrmBufferIndex];
            previousBindNrmBuffer = (prevBindNrm.bound && !prevBindNrm.isBytes) ? prevBindNrm.value : nil;
            previousBindNrmOffset = (prevBindNrm.bound && !prevBindNrm.isBytes) ? prevBindNrm.offset : 0;
            restoreBindNrmBuffer = true;
            ((void(*)(id, SEL, id, NSUInteger, NSUInteger))vertexBufferSetter)(
                encoder, @selector(setVertexBuffer:offset:atIndex:),
                chosenNrmBuf, chosenNrmOffset, pair->bindNrmBufferIndex);
        }

        ((void(*)(id, SEL, id))pipelineSetter)(
            encoder, @selector(setRenderPipelineState:), pair->snowPipeline);
        state->boundPipeline = pair->snowPipeline;
        Inc(PipelineSnowSelections);
        restoreTexture = true;
        ((void(*)(id, SEL, id, NSUInteger))textureSetter)(
            encoder, @selector(setFragmentTexture:atIndex:),
            publishedTexture, entry.texture);
        Inc(TextureOverrides);
        restoreSampler = true;
        ((void(*)(id, SEL, id, NSUInteger))samplerSetter)(
            encoder, @selector(setFragmentSamplerState:atIndex:),
            publishedSampler, entry.sampler);
        Inc(SamplerOverrides);
    }

    ~DrawScope() {
        if (restoreBindPosBuffer || restoreBindNrmBuffer) {
            IMP setter = state ? state->vertexBufferSetter : nullptr;
            if (setter) {
                if (restoreBindPosBuffer) {
                    ((void(*)(id, SEL, id, NSUInteger, NSUInteger))setter)(
                        encoder, @selector(setVertexBuffer:offset:atIndex:),
                        previousBindPosBuffer, previousBindPosOffset, pair->bindPosBufferIndex);
                    Inc(VertexBufferRestores);
                }
                if (restoreBindNrmBuffer) {
                    ((void(*)(id, SEL, id, NSUInteger, NSUInteger))setter)(
                        encoder, @selector(setVertexBuffer:offset:atIndex:),
                        previousBindNrmBuffer, previousBindNrmOffset, pair->bindNrmBufferIndex);
                    Inc(VertexBufferRestores);
                }
            }
        }
        if (restoreTexture || restoreSampler) {
            const Entry& entry = *pair->fragment->library->entry;
            if (restoreSampler) {
                if (previousSamplerLODClamped) {
                    IMP setter = state->lodSamplerSetter;
                    if (setter) {
                        ((void(*)(id, SEL, id, float, float, NSUInteger))setter)(
                            encoder,
                            @selector(setFragmentSamplerState:lodMinClamp:lodMaxClamp:atIndex:),
                            previousSampler, previousLODMinClamp,
                            previousLODMaxClamp, entry.sampler);
                        Inc(SamplerRestores);
                    }
                } else {
                    IMP setter = state->samplerSetter;
                    if (setter) {
                        ((void(*)(id, SEL, id, NSUInteger))setter)(
                            encoder, @selector(setFragmentSamplerState:atIndex:),
                            previousSampler, entry.sampler);
                        Inc(SamplerRestores);
                    }
                }
            }
            if (restoreTexture) {
                IMP setter = state->textureSetter;
                if (setter) {
                    ((void(*)(id, SEL, id, NSUInteger))setter)(
                        encoder, @selector(setFragmentTexture:atIndex:),
                        previousTexture, entry.texture);
                    Inc(TextureRestores);
                }
            }
        }
        if (state && state->pipelineSetter &&
            state->requestedNativePipeline &&
            state->boundPipeline != state->requestedNativePipeline) {
            ((void(*)(id, SEL, id))state->pipelineSetter)(
                encoder, @selector(setRenderPipelineState:),
                state->requestedNativePipeline);
            state->boundPipeline = state->requestedNativePipeline;
            Inc(PipelineNativeSelections);
        }
    }
};

static __attribute__((unused)) NSDictionary* Status() {
    State& state = Current();
    std::lock_guard<std::mutex> lock(state.mutex);
    NSMutableDictionary* counters = [NSMutableDictionary dictionary];
    for (size_t index = 0; index < CounterCount; ++index)
        counters[@(CounterNames[index])] = @(Count((Counter)index));
    size_t trackedBuffers = 0;
    size_t skinnedOutputBuffers = 0;
    {
        auto& tracker = SkinningTracker();
        std::lock_guard<std::mutex> tLock(tracker.mutex);
        trackedBuffers = tracker.buffersByGpuAddr.size();
        skinnedOutputBuffers = tracker.skinnedOutputs.size();
    }
    NSMutableDictionary* status = [@{
        @"schema": @"ufr.character-snow-shadow.v3",
        @"enabled": @(state.enabled),
        @"active": @(state.active),
        @"rtBindPoseEnabled": @(RTBindPoseEnabled()),
        @"trackedBuffers": @(trackedBuffers),
        @"skinnedOutputBuffers": @(skinnedOutputBuffers),
        @"reason": [NSString stringWithUTF8String:state.reason.c_str()],
        @"entries": @(state.package.entries.size()),
        @"vertexEntries": @(Count(PackageVertexEntries)),
        @"fragmentEntries": @(Count(PackageFragmentEntries)),
        @"publicationReady": @(state.publicationReady),
        @"textureReady": @(state.publicationReady),
        @"samplerReady": @(state.publicationReady),
        @"textureAllocated": @(state.texture != nil),
        @"samplerAllocated": @(state.sampler != nil),
        @"counters": counters
    } mutableCopy];
    std::string lastEvent;
    {
        std::lock_guard<std::mutex> eventLock(g_pipelineEventMutex);
        lastEvent = g_lastPipelineEvent;
    }
    status[@"lastPipelineEvent"] = [NSString stringWithUTF8String:lastEvent.c_str()] ?: @"";
    return status;
}

} // namespace UFRCharacterSnowShadow

@implementation UFRCharacterSnowFunctionRecordBox
- (void)dealloc {
    if (self->record) {
        delete self->record;
        UFRCharacterSnowShadow::Inc(
            UFRCharacterSnowShadow::FunctionRecordReleases);
    }
}
@end

@implementation UFRCharacterSnowPairRecordBox
- (void)dealloc {
    if (self->record) {
        delete self->record;
        UFRCharacterSnowShadow::Inc(
            UFRCharacterSnowShadow::PairRecordReleases);
    }
}
@end

@implementation UFRCharacterSnowEncoderStateBox
- (void)dealloc {
    delete static_cast<UFRCharacterSnowShadow::EncoderState*>(self->state);
}
@end

@implementation UFRCharacterSnowEncoderHooksBox
@end

@implementation UFRCharacterSnowComputeEncoderStateBox
- (void)dealloc {
    delete static_cast<UFRCharacterSnowShadow::ComputeEncoderState*>(self->state);
}
@end
