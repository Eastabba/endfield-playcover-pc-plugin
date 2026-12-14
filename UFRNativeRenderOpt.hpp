#pragma once
// Opt-in native Metal rendering optimizations (all default OFF = 0):
//   1. UFR_RT_TLAS_REFIT (0=off, 1=UsageRefit build-only ablation, 2=strict TLAS Refit)
//      + UFR_RT_TLAS_REFIT_REBUILD_INTERVAL (default 30, range 1..300)
//   2. UFR_VOLFOG_TG_OPT (0=off, 1=on): 4-factor verified MTLB_04766 threadgroup (8,8,1)->(4,4,4)
//   3. UFR_RT_USERESOURCES_DEDUP (0=off, 1=on): compute useResources:count:usage: pointer dedup

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <CommonCrypto/CommonDigest.h>
#import <objc/runtime.h>
#include <mach/mach_time.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

@interface UFRTLASRefitStateObj : NSObject {
@public
    bool builtWithRefitUsage;
    NSUInteger lastInstanceCount;
    MTLAccelerationStructureInstanceDescriptorType lastDescriptorType;
    NSUInteger lastDescriptorStride;
    NSUInteger lastDescriptorOffset;
    uint32_t refitsSinceRebuild;
    std::vector<uint64_t> lastInstancedASIds;
    std::vector<uint64_t> lastResolvedBlasIds;
    __weak id<MTLCommandQueue> lastQueue;
    __weak id<MTLCommandBuffer> lastCB;
}
@end

@implementation UFRTLASRefitStateObj
@end

@interface UFRWeakCBBoxObj : NSObject {
@public
    __weak id<MTLCommandBuffer> cb;
}
@end

@implementation UFRWeakCBBoxObj
@end

@interface UFRComputeVolFogEncStateObj : NSObject {
@public
    bool currentPsoIsVolFog;
    __weak id<MTLTexture> tex4;
    __weak id<MTLTexture> tex5;
}
@end

@implementation UFRComputeVolFogEncStateObj
@end

namespace UFRNativeRenderOpt {

static_assert(offsetof(MTLAccelerationStructureInstanceDescriptor, accelerationStructureIndex) == 60,
              "Expected Default instance descriptor accelerationStructureIndex at byte 60");
static_assert(offsetof(MTLAccelerationStructureUserIDInstanceDescriptor, accelerationStructureIndex) == 60,
              "Expected UserID instance descriptor accelerationStructureIndex at byte 60");

// Verified live Endfield 1.7.2 Volumetric Fog Light Scattering + Temporal metallib (MTLB_04766).
static constexpr size_t kVolFogScatterLibSize = 29249;
static constexpr uint8_t kVolFogScatterLibSHA256[CC_SHA256_DIGEST_LENGTH] = {
    0xb0, 0xda, 0x4d, 0xa4, 0xea, 0x31, 0xa0, 0xf1,
    0xf6, 0x00, 0xb4, 0xff, 0xec, 0x82, 0xe1, 0x9c,
    0x18, 0x5e, 0x33, 0x36, 0x8d, 0xbd, 0x16, 0xcf,
    0x8c, 0x7a, 0x4e, 0x62, 0xf1, 0x34, 0x71, 0xad,
};

enum class ASBuildAction : uint8_t {
    OriginalBuild = 0,
    BuildWithDescriptor = 1,
    RefitWithDescriptor = 2,
};

struct ASBuildDecision {
    ASBuildAction action = ASBuildAction::OriginalBuild;
    MTLInstanceAccelerationStructureDescriptor* descriptor = nil;
};

struct Counters {
    // TLAS Refit
    std::atomic<uint64_t> sizeQueryAdjusted{0};
    std::atomic<uint64_t> tlasRefitsApplied{0};
    std::atomic<uint64_t> tlasBuildsWithRefitUsage{0};
    std::atomic<uint64_t> tlasFallbackFirstBuild{0};
    std::atomic<uint64_t> tlasFallbackPeriodicRebuild{0};
    std::atomic<uint64_t> tlasFallbackTopologyChanged{0};
    std::atomic<uint64_t> tlasFallbackDescShapeChanged{0};
    std::atomic<uint64_t> tlasFallbackPrivateInstBuf{0};
    std::atomic<uint64_t> tlasFallbackUnsupportedDescType{0};
    std::atomic<uint64_t> tlasFallbackUndersizedAS{0};
    std::atomic<uint64_t> tlasFallbackUndersizedScratch{0};
    std::atomic<uint64_t> tlasFallbackUntracked{0};
    std::atomic<uint64_t> tlasFallbackCrossQueue{0};
    std::atomic<uint64_t> tlasFallbackMissingCB{0};
    std::atomic<uint64_t> tlasFallbackBadIndex{0};
    std::atomic<uint64_t> tlasFallbackEmpty{0};

    // VolFog Threadgroup
    std::atomic<uint64_t> volFogLibMatched{0};
    std::atomic<uint64_t> volFogFnMatched{0};
    std::atomic<uint64_t> volFogPsoMatched{0};
    std::atomic<uint64_t> volFogDispatchesReshaped{0};
    std::atomic<uint64_t> volFogSkippedLayout{0};
    std::atomic<uint64_t> volFogSkippedShape{0};

    // useResources dedup
    std::atomic<uint64_t> dedupCalls{0};
    std::atomic<uint64_t> dedupRawResources{0};
    std::atomic<uint64_t> dedupUniqueResources{0};
    std::atomic<uint64_t> dedupOverheadNs{0};
    std::atomic<uint64_t> dedupDriverCallNs{0};

    // Read-only cross-frame TLAS diagnostic (UFR_RT_TLAS_DIAG=1)
    std::atomic<uint64_t> diagTotalBuilds{0};
    std::atomic<uint64_t> diagEmptyBuilds{0};
    std::atomic<uint64_t> diagFirstOnStream{0};
    std::atomic<uint64_t> diagNonEmptyPairs{0};
    std::atomic<uint64_t> diagDescShapeMatched{0};
    std::atomic<uint64_t> diagTopologyMatched{0};
    std::atomic<uint64_t> diagTopologyAndBlasGenMatched{0};
    std::atomic<uint64_t> diagBlasRebuiltBetween{0};
    std::atomic<uint64_t> diagBlasRefittedBetween{0};
    std::atomic<uint64_t> diagTransformsChanged{0};
    std::atomic<uint64_t> diagTransformsIdentical{0};
    // Topology failure breakdown
    std::atomic<uint64_t> diagFailCountChanged{0};
    std::atomic<uint64_t> diagFailDescShapeChanged{0};
    std::atomic<uint64_t> diagFailBlasSetChanged{0};
    std::atomic<uint64_t> diagFailInstanceMapChanged{0};
    std::atomic<uint64_t> diagDeltaZero{0};
    std::atomic<uint64_t> diagDelta1to5{0};
    std::atomic<uint64_t> diagDelta6to20{0};
    std::atomic<uint64_t> diagDelta21Plus{0};
    // Heap & lifetime safety breakdown
    std::atomic<uint64_t> diagNonHeapTLAS{0};
    std::atomic<uint64_t> diagPrevAlive{0};
    std::atomic<uint64_t> diagPrevDead{0};
    std::atomic<uint64_t> diagPrevAliasable{0};
    std::atomic<uint64_t> diagSameObjectReused{0};
    std::atomic<uint64_t> diagSameHeap{0};
    std::atomic<uint64_t> diagDifferentHeap{0};
    std::atomic<uint64_t> diagExactSameOffset{0};
    std::atomic<uint64_t> diagPartialOverlapNewTLAS{0};
    std::atomic<uint64_t> diagDisjointSameHeap{0};
    std::atomic<uint64_t> diagOverlapOtherAS{0};
    std::atomic<uint64_t> diagOverlapBuffer{0};
    std::atomic<uint64_t> diagOverlapTexture{0};
    std::atomic<uint64_t> diagHeapHistoryOverflow{0};
    std::atomic<uint64_t> diagHeapSafe{0};
    // GPU dependency & descriptor sync
    std::atomic<uint64_t> diagSameQueue{0};
    std::atomic<uint64_t> diagCrossQueue{0};
    std::atomic<uint64_t> diagPrevCBCommitted{0};
    std::atomic<uint64_t> diagPrevCBUncommitted{0};
    std::atomic<uint64_t> diagUntrackedHazard{0};
    std::atomic<uint64_t> diagSizeChanged{0};
    std::atomic<uint64_t> diagGpuDepSafe{0};
    std::atomic<uint64_t> diagInstBufShared{0};
    std::atomic<uint64_t> diagInstBufPrivate{0};
    std::atomic<uint64_t> diagInstBufOtherMode{0};
    std::atomic<uint64_t> diagInstBufGpuTouched{0};
    std::atomic<uint64_t> diagInstBadIndex{0};
    std::atomic<uint64_t> diagInstNonFiniteMatrix{0};
    // Composite eligibility
    std::atomic<uint64_t> diagSafeOutOfPlaceEligible{0};
    std::atomic<uint64_t> diagSafeInPlaceSameOffsetEligible{0};
    // Frame cadence
    std::atomic<uint64_t> diagFramesWith1TLAS{0};
    std::atomic<uint64_t> diagFramesWith2PlusTLAS{0};
    std::atomic<uint64_t> diagFramesWith0TLAS{0};
    // Diagnostic CPU overhead
    std::atomic<uint64_t> diagOverheadNs{0};
    std::atomic<uint64_t> diagOverheadMaxNs{0};
    std::atomic<uint64_t> diagOverheadSamples{0};
};

enum class HeapResKind : uint8_t {
    AS = 1,
    Buffer = 2,
    Texture = 3,
};

struct HeapAllocEvent {
    uint64_t seq = 0;
    uint64_t resUniqueId = 0;
    NSUInteger offset = 0;
    NSUInteger size = 0;
    HeapResKind kind = HeapResKind::AS;
};

struct HeapTrackRecord {
    bool overflowed = false;
    MTLHeapType heapType = MTLHeapTypeAutomatic;
    NSUInteger heapSize = 0;
    std::vector<HeapAllocEvent> events;
};

struct TLASStreamKey {
    uintptr_t queuePtr = 0;
    uint32_t slotInFrame = 0;
    uint64_t labelHash = 0;
    bool operator==(const TLASStreamKey& o) const {
        return queuePtr == o.queuePtr && slotInFrame == o.slotInFrame && labelHash == o.labelHash;
    }
};

struct TLASStreamKeyHash {
    size_t operator()(const TLASStreamKey& k) const {
        return std::hash<uintptr_t>{}(k.queuePtr) ^
               (std::hash<uint32_t>{}(k.slotInFrame) << 1) ^
               (std::hash<uint64_t>{}(k.labelHash) << 2);
    }
};

struct TLASDiagStreamState {
    bool hasPrev = false;
    __weak id<MTLAccelerationStructure> prevTLAS = nil;
    uint64_t prevUniqueId = 0;
    uintptr_t prevHeapPtr = 0;
    MTLHeapType prevHeapType = MTLHeapTypeAutomatic;
    NSUInteger prevHeapOffset = 0;
    NSUInteger prevAllocSize = 0;
    NSUInteger prevAsSize = 0;
    uint64_t prevAllocSeq = 0;
    bool prevUntracked = false;
    __weak id<MTLCommandQueue> prevQueue = nil;
    uintptr_t prevCBPtr = 0;
    uint64_t prevCBCommitId = 0;
    NSUInteger prevInstanceCount = 0;
    MTLAccelerationStructureInstanceDescriptorType prevDescType =
        MTLAccelerationStructureInstanceDescriptorTypeDefault;
    NSUInteger prevStride = 0;
    uint64_t prevTransformHash = 0;
    std::vector<uint64_t> prevInstancedASIds;
    std::vector<uint64_t> prevResolvedBlasIds;
    std::vector<uint64_t> prevInstancedBlasBuildGens;
    std::vector<uint64_t> prevInstancedBlasRefitGens;
};

struct ConfigState {
    std::atomic<int> tlasRefitMode{0};
    std::atomic<uint32_t> tlasRebuildInterval{30};
    std::atomic<bool> volFogTGOpt{false};
    std::atomic<bool> useResourcesDedup{false};
    std::atomic<bool> tlasDiag{false};
    std::atomic<uint64_t> nextASUniqueId{1};
    std::atomic<uint64_t> nextHeapAllocSeq{1};
    std::atomic<uint64_t> nextCBSeq{1};
    std::mutex asStateMutex;
    std::mutex diagMutex;
    // Diag state (protected by diagMutex)
    std::unordered_map<uint64_t, uint64_t> blasBuildGen;
    std::unordered_map<uint64_t, uint64_t> blasRefitGen;
    std::unordered_map<uintptr_t, HeapTrackRecord> heapRecords;
    std::unordered_set<uintptr_t> seenTLASHeaps;
    std::unordered_set<uintptr_t> seenTLASQueues;
    std::unordered_set<std::string> seenTLASLabels;
    std::unordered_map<TLASStreamKey, TLASDiagStreamState, TLASStreamKeyHash> diagStreams;
    std::unordered_set<uintptr_t> committedCBs;
    std::unordered_set<uintptr_t> gpuTouchedBuffers;
    uint32_t nonEmptyBuildsInCurrentFrame = 0;
    Counters counters;
};

static inline ConfigState& State()
{
    static auto* s = new ConfigState();
    return *s;
}

static inline char kASUniqueIdKey = 0;
static inline char kTLASRefitStateKey = 0;
static inline char kASEncoderCBKey = 0;
static inline char kVolFogLibTagKey = 0;
static inline char kVolFogFnTagKey = 0;
static inline char kVolFogPsoTagKey = 0;
static inline char kComputeEncStateKey = 0;
static inline thread_local bool g_inInternalSizeQuery = false;

static inline uint64_t NowNs()
{
    static mach_timebase_info_data_t tb = [] {
        mach_timebase_info_data_t info{};
        mach_timebase_info(&info);
        return info;
    }();
    const uint64_t t = mach_absolute_time();
    return (t / tb.denom) * tb.numer + ((t % tb.denom) * tb.numer) / tb.denom;
}

static inline void Configure(int tlasRefitMode, int tlasRebuildInterval,
                             bool volFogTGOpt, bool useResourcesDedup,
                             bool tlasDiag = false)
{
    auto& st = State();
    st.tlasRefitMode.store(std::clamp(tlasRefitMode, 0, 2), std::memory_order_release);
    st.tlasRebuildInterval.store(
        static_cast<uint32_t>(std::clamp(tlasRebuildInterval, 1, 300)),
        std::memory_order_release);
    st.volFogTGOpt.store(volFogTGOpt, std::memory_order_release);
    st.useResourcesDedup.store(useResourcesDedup, std::memory_order_release);
    st.tlasDiag.store(tlasDiag, std::memory_order_release);
}

static inline int TLASRefitMode() { return State().tlasRefitMode.load(std::memory_order_acquire); }
static inline uint32_t TLASRebuildInterval() { return State().tlasRebuildInterval.load(std::memory_order_acquire); }
static inline bool VolFogTGOptEnabled() { return State().volFogTGOpt.load(std::memory_order_acquire); }
static inline bool UseResourcesDedupEnabled() { return State().useResourcesDedup.load(std::memory_order_acquire); }
static inline bool TLASDiagEnabled() { return State().tlasDiag.load(std::memory_order_acquire); }
static inline bool AnyEnabled()
{
    return TLASRefitMode() != 0 || VolFogTGOptEnabled() || UseResourcesDedupEnabled() || TLASDiagEnabled();
}

static inline void ResetCountersForTest()
{
    auto& c = State().counters;
    c.sizeQueryAdjusted.store(0);
    c.tlasRefitsApplied.store(0);
    c.tlasBuildsWithRefitUsage.store(0);
    c.tlasFallbackFirstBuild.store(0);
    c.tlasFallbackPeriodicRebuild.store(0);
    c.tlasFallbackTopologyChanged.store(0);
    c.tlasFallbackDescShapeChanged.store(0);
    c.tlasFallbackPrivateInstBuf.store(0);
    c.tlasFallbackUnsupportedDescType.store(0);
    c.tlasFallbackUndersizedAS.store(0);
    c.tlasFallbackUndersizedScratch.store(0);
    c.tlasFallbackUntracked.store(0);
    c.tlasFallbackCrossQueue.store(0);
    c.tlasFallbackMissingCB.store(0);
    c.tlasFallbackBadIndex.store(0);
    c.tlasFallbackEmpty.store(0);
    c.volFogLibMatched.store(0);
    c.volFogFnMatched.store(0);
    c.volFogPsoMatched.store(0);
    c.volFogDispatchesReshaped.store(0);
    c.volFogSkippedLayout.store(0);
    c.volFogSkippedShape.store(0);
    c.dedupCalls.store(0);
    c.dedupRawResources.store(0);
    c.dedupUniqueResources.store(0);
    c.dedupOverheadNs.store(0);
    c.dedupDriverCallNs.store(0);
    c.diagTotalBuilds.store(0);
    c.diagEmptyBuilds.store(0);
    c.diagFirstOnStream.store(0);
    c.diagNonEmptyPairs.store(0);
    c.diagDescShapeMatched.store(0);
    c.diagTopologyMatched.store(0);
    c.diagTopologyAndBlasGenMatched.store(0);
    c.diagBlasRebuiltBetween.store(0);
    c.diagBlasRefittedBetween.store(0);
    c.diagTransformsChanged.store(0);
    c.diagTransformsIdentical.store(0);
    c.diagFailCountChanged.store(0);
    c.diagFailDescShapeChanged.store(0);
    c.diagFailBlasSetChanged.store(0);
    c.diagFailInstanceMapChanged.store(0);
    c.diagDeltaZero.store(0);
    c.diagDelta1to5.store(0);
    c.diagDelta6to20.store(0);
    c.diagDelta21Plus.store(0);
    c.diagNonHeapTLAS.store(0);
    c.diagPrevAlive.store(0);
    c.diagPrevDead.store(0);
    c.diagPrevAliasable.store(0);
    c.diagSameObjectReused.store(0);
    c.diagSameHeap.store(0);
    c.diagDifferentHeap.store(0);
    c.diagExactSameOffset.store(0);
    c.diagPartialOverlapNewTLAS.store(0);
    c.diagDisjointSameHeap.store(0);
    c.diagOverlapOtherAS.store(0);
    c.diagOverlapBuffer.store(0);
    c.diagOverlapTexture.store(0);
    c.diagHeapHistoryOverflow.store(0);
    c.diagHeapSafe.store(0);
    c.diagSameQueue.store(0);
    c.diagCrossQueue.store(0);
    c.diagPrevCBCommitted.store(0);
    c.diagPrevCBUncommitted.store(0);
    c.diagUntrackedHazard.store(0);
    c.diagSizeChanged.store(0);
    c.diagGpuDepSafe.store(0);
    c.diagInstBufShared.store(0);
    c.diagInstBufPrivate.store(0);
    c.diagInstBufOtherMode.store(0);
    c.diagInstBufGpuTouched.store(0);
    c.diagInstBadIndex.store(0);
    c.diagInstNonFiniteMatrix.store(0);
    c.diagSafeOutOfPlaceEligible.store(0);
    c.diagSafeInPlaceSameOffsetEligible.store(0);
    c.diagFramesWith1TLAS.store(0);
    c.diagFramesWith2PlusTLAS.store(0);
    c.diagFramesWith0TLAS.store(0);
    c.diagOverheadNs.store(0);
    c.diagOverheadMaxNs.store(0);
    c.diagOverheadSamples.store(0);
    {
        auto& st = State();
        std::lock_guard<std::mutex> lock(st.diagMutex);
        st.blasBuildGen.clear();
        st.blasRefitGen.clear();
        st.heapRecords.clear();
        st.seenTLASHeaps.clear();
        st.seenTLASQueues.clear();
        st.seenTLASLabels.clear();
        st.diagStreams.clear();
        st.committedCBs.clear();
        st.gpuTouchedBuffers.clear();
        st.nonEmptyBuildsInCurrentFrame = 0;
    }
}

// ============================================================================
// P0-1: TLAS Refit
// ============================================================================

static inline uint64_t UniqueASIDLocked(id<MTLAccelerationStructure> as)
{
    if (!as) return 0;
    NSNumber* existing = objc_getAssociatedObject(as, &kASUniqueIdKey);
    if (existing) return existing.unsignedLongLongValue;
    const uint64_t assigned = State().nextASUniqueId.fetch_add(1, std::memory_order_relaxed);
    objc_setAssociatedObject(as, &kASUniqueIdKey, @(assigned), OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return assigned;
}

static inline void NoteASEncoderCB(id encoder, id cb)
{
    if (!encoder || !cb || (TLASRefitMode() == 0 && !TLASDiagEnabled())) return;
    UFRWeakCBBoxObj* box = [UFRWeakCBBoxObj new];
    box->cb = (id<MTLCommandBuffer>)cb;
    objc_setAssociatedObject(encoder, &kASEncoderCBKey, box, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

template <typename SizeFn>
static inline MTLAccelerationStructureSizes AdjustASSizes(
    id device, id descriptor, SizeFn&& callOriginal)
{
    MTLAccelerationStructureSizes orig = callOriginal(descriptor);
    if (g_inInternalSizeQuery || TLASRefitMode() == 0 || !descriptor ||
        ![descriptor isKindOfClass:[MTLInstanceAccelerationStructureDescriptor class]]) {
        return orig;
    }
    MTLInstanceAccelerationStructureDescriptor* inst =
        (MTLInstanceAccelerationStructureDescriptor*)descriptor;
    if (inst.usage & MTLAccelerationStructureUsageRefit) {
        orig.buildScratchBufferSize = std::max(orig.buildScratchBufferSize, orig.refitScratchBufferSize);
        return orig;
    }
    MTLInstanceAccelerationStructureDescriptor* copy = [inst copy];
    if (!copy) return orig;
    copy.usage = inst.usage | MTLAccelerationStructureUsageRefit;
    g_inInternalSizeQuery = true;
    MTLAccelerationStructureSizes refit = callOriginal(copy);
    g_inInternalSizeQuery = false;

    MTLAccelerationStructureSizes out{};
    out.accelerationStructureSize = std::max(orig.accelerationStructureSize, refit.accelerationStructureSize);
    out.buildScratchBufferSize = std::max(orig.buildScratchBufferSize,
                                          std::max(refit.buildScratchBufferSize, refit.refitScratchBufferSize));
    out.refitScratchBufferSize = std::max(orig.refitScratchBufferSize, refit.refitScratchBufferSize);
    State().counters.sizeQueryAdjusted.fetch_add(1, std::memory_order_relaxed);
    (void)device;
    return out;
}

static inline ASBuildDecision DecideTLASBuild(
    id encoder, id accelStructObj, id descriptorObj,
    id scratchObj, NSUInteger scratchOffset)
{
    ASBuildDecision dec{};
    const int mode = TLASRefitMode();
    if (mode == 0 || !encoder || !accelStructObj || !descriptorObj ||
        ![descriptorObj isKindOfClass:[MTLInstanceAccelerationStructureDescriptor class]]) {
        return dec;
    }
    id<MTLAccelerationStructure> tlas = (id<MTLAccelerationStructure>)accelStructObj;
    MTLInstanceAccelerationStructureDescriptor* inst =
        (MTLInstanceAccelerationStructureDescriptor*)descriptorObj;
    id<MTLBuffer> scratch = (id<MTLBuffer>)scratchObj;
    id<MTLDevice> dev = tlas.device;
    auto& c = State().counters;

    if (!dev || tlas.hazardTrackingMode == MTLHazardTrackingModeUntracked) {
        c.tlasFallbackUntracked.fetch_add(1, std::memory_order_relaxed);
        return dec;
    }

    MTLInstanceAccelerationStructureDescriptor* refitDesc = [inst copy];
    if (!refitDesc) return dec;
    refitDesc.usage = inst.usage | MTLAccelerationStructureUsageRefit;

    g_inInternalSizeQuery = true;
    MTLAccelerationStructureSizes need = [dev accelerationStructureSizesWithDescriptor:refitDesc];
    g_inInternalSizeQuery = false;

    if (tlas.size < need.accelerationStructureSize) {
        c.tlasFallbackUndersizedAS.fetch_add(1, std::memory_order_relaxed);
        return dec;
    }
    const NSUInteger needScratch = std::max(need.buildScratchBufferSize, need.refitScratchBufferSize);
    if (!scratch || scratchOffset > scratch.length || (scratch.length - scratchOffset) < needScratch) {
        c.tlasFallbackUndersizedScratch.fetch_add(1, std::memory_order_relaxed);
        return dec;
    }

    // Group B ablation: Build + UsageRefit only (isolates UsageRefit flag effect on build & traversal).
    if (mode == 1) {
        c.tlasBuildsWithRefitUsage.fetch_add(1, std::memory_order_relaxed);
        dec.action = ASBuildAction::BuildWithDescriptor;
        dec.descriptor = refitDesc;
        return dec;
    }

    // Group C: Strict TLAS Refit with full topology + descriptor + lifecycle + queue sync verification.
    UFRWeakCBBoxObj* cbBox = objc_getAssociatedObject(encoder, &kASEncoderCBKey);
    id<MTLCommandBuffer> cb = cbBox ? cbBox->cb : nil;
    id<MTLCommandQueue> queue = cb ? cb.commandQueue : nil;
    if (!cb || !queue) {
        c.tlasFallbackMissingCB.fetch_add(1, std::memory_order_relaxed);
        c.tlasBuildsWithRefitUsage.fetch_add(1, std::memory_order_relaxed);
        dec.action = ASBuildAction::BuildWithDescriptor;
        dec.descriptor = refitDesc;
        return dec;
    }

    const NSUInteger count = inst.instanceCount;
    NSArray<id<MTLAccelerationStructure>>* instAS = inst.instancedAccelerationStructures;
    const NSUInteger instASCount = instAS ? instAS.count : 0;
    if (count == 0 || instASCount == 0) {
        c.tlasFallbackEmpty.fetch_add(1, std::memory_order_relaxed);
        c.tlasBuildsWithRefitUsage.fetch_add(1, std::memory_order_relaxed);
        dec.action = ASBuildAction::BuildWithDescriptor;
        dec.descriptor = refitDesc;
        return dec;
    }

    const MTLAccelerationStructureInstanceDescriptorType descType = inst.instanceDescriptorType;
    NSUInteger minStride = 0;
    if (descType == MTLAccelerationStructureInstanceDescriptorTypeDefault) {
        minStride = sizeof(MTLAccelerationStructureInstanceDescriptor);
    } else if (descType == MTLAccelerationStructureInstanceDescriptorTypeUserID) {
        minStride = sizeof(MTLAccelerationStructureUserIDInstanceDescriptor);
    } else {
        c.tlasFallbackUnsupportedDescType.fetch_add(1, std::memory_order_relaxed);
        c.tlasBuildsWithRefitUsage.fetch_add(1, std::memory_order_relaxed);
        dec.action = ASBuildAction::BuildWithDescriptor;
        dec.descriptor = refitDesc;
        return dec;
    }

    const NSUInteger stride = inst.instanceDescriptorStride ? inst.instanceDescriptorStride : minStride;
    const NSUInteger descOffset = inst.instanceDescriptorBufferOffset;
    id<MTLBuffer> instBuf = inst.instanceDescriptorBuffer;
    if (stride < minStride || !instBuf || instBuf.storageMode == MTLStorageModePrivate) {
        c.tlasFallbackPrivateInstBuf.fetch_add(1, std::memory_order_relaxed);
        c.tlasBuildsWithRefitUsage.fetch_add(1, std::memory_order_relaxed);
        dec.action = ASBuildAction::BuildWithDescriptor;
        dec.descriptor = refitDesc;
        return dec;
    }
    const uint8_t* rawBase = static_cast<const uint8_t*>(instBuf.contents);
    if (!rawBase || descOffset > instBuf.length || count > (instBuf.length - descOffset) / stride) {
        c.tlasFallbackPrivateInstBuf.fetch_add(1, std::memory_order_relaxed);
        c.tlasBuildsWithRefitUsage.fetch_add(1, std::memory_order_relaxed);
        dec.action = ASBuildAction::BuildWithDescriptor;
        dec.descriptor = refitDesc;
        return dec;
    }

    auto& st = State();
    std::lock_guard<std::mutex> lock(st.asStateMutex);

    // Collect globally unique monotonic IDs for every referenced BLAS (immune to pointer-reuse ABA).
    std::vector<uint64_t> curInstASIds;
    curInstASIds.reserve(instASCount);
    for (NSUInteger i = 0; i < instASCount; ++i) {
        curInstASIds.push_back(UniqueASIDLocked(instAS[i]));
    }

    // Verify every single instance's actual accelerationStructureIndex -> resolved BLAS ID.
    std::vector<uint64_t> curResolvedIds;
    curResolvedIds.reserve(count);
    const uint8_t* ptr = rawBase + descOffset;
    for (NSUInteger i = 0; i < count; ++i) {
        uint32_t asIdx = 0;
        std::memcpy(&asIdx, ptr + i * stride + 60, sizeof(uint32_t));
        if (asIdx >= instASCount || curInstASIds[asIdx] == 0) {
            c.tlasFallbackBadIndex.fetch_add(1, std::memory_order_relaxed);
            c.tlasBuildsWithRefitUsage.fetch_add(1, std::memory_order_relaxed);
            dec.action = ASBuildAction::BuildWithDescriptor;
            dec.descriptor = refitDesc;
            return dec;
        }
        curResolvedIds.push_back(curInstASIds[asIdx]);
    }

    UFRTLASRefitStateObj* rs = objc_getAssociatedObject(tlas, &kTLASRefitStateKey);
    if (!rs) {
        rs = [UFRTLASRefitStateObj new];
        objc_setAssociatedObject(tlas, &kTLASRefitStateKey, rs, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }

    const uint32_t interval = TLASRebuildInterval();
    bool canRefit = true;
    if (!rs->builtWithRefitUsage) {
        canRefit = false;
        c.tlasFallbackFirstBuild.fetch_add(1, std::memory_order_relaxed);
    } else if (rs->lastQueue != queue) {
        // Cross-queue submission: conservatively rebuild on the new queue.
        canRefit = false;
        c.tlasFallbackCrossQueue.fetch_add(1, std::memory_order_relaxed);
    } else if (rs->refitsSinceRebuild + 1 >= interval) {
        canRefit = false;
        c.tlasFallbackPeriodicRebuild.fetch_add(1, std::memory_order_relaxed);
    } else if (rs->lastInstanceCount != count ||
               rs->lastDescriptorType != descType ||
               rs->lastDescriptorStride != stride ||
               rs->lastDescriptorOffset != descOffset) {
        canRefit = false;
        c.tlasFallbackDescShapeChanged.fetch_add(1, std::memory_order_relaxed);
    } else if (rs->lastInstancedASIds != curInstASIds ||
               rs->lastResolvedBlasIds != curResolvedIds) {
        canRefit = false;
        c.tlasFallbackTopologyChanged.fetch_add(1, std::memory_order_relaxed);
    }

    if (canRefit) {
        rs->refitsSinceRebuild += 1;
        rs->lastCB = cb;
        c.tlasRefitsApplied.fetch_add(1, std::memory_order_relaxed);
        dec.action = ASBuildAction::RefitWithDescriptor;
        dec.descriptor = refitDesc;
        return dec;
    }

    // Record exact verified topology for subsequent frames and issue a UsageRefit full build.
    rs->builtWithRefitUsage = true;
    rs->lastInstanceCount = count;
    rs->lastDescriptorType = descType;
    rs->lastDescriptorStride = stride;
    rs->lastDescriptorOffset = descOffset;
    rs->refitsSinceRebuild = 0;
    rs->lastInstancedASIds = std::move(curInstASIds);
    rs->lastResolvedBlasIds = std::move(curResolvedIds);
    rs->lastQueue = queue;
    rs->lastCB = cb;

    c.tlasBuildsWithRefitUsage.fetch_add(1, std::memory_order_relaxed);
    dec.action = ASBuildAction::BuildWithDescriptor;
    dec.descriptor = refitDesc;
    return dec;
}

// ============================================================================
// Read-only Cross-Frame TLAS Diagnostic (UFR_RT_TLAS_DIAG=1)
// Zero behavior modification, zero GPU waits, zero strong lifecycle retention.
// ============================================================================

static inline uint64_t HashLabelFNV1a(NSString* label)
{
    uint64_t h = 14695981039346656037ULL;
    if (!label || label.length == 0) return h;
    const char* s = label.UTF8String;
    if (!s) return h;
    for (; *s; ++s) {
        h ^= static_cast<uint8_t>(*s);
        h *= 1099511628211ULL;
    }
    return h;
}

static inline bool RangesOverlap(NSUInteger aOff, NSUInteger aSz, NSUInteger bOff, NSUInteger bSz)
{
    if (aSz == 0 || bSz == 0) return false;
    const uint64_t aStart = aOff;
    const uint64_t aEnd = aStart + aSz;
    const uint64_t bStart = bOff;
    const uint64_t bEnd = bStart + bSz;
    return aStart < bEnd && bStart < aEnd;
}

static inline void NoteHeapResourceAllocated(
    id heapObj, id resObj, HeapResKind kind, NSUInteger requestedOffset, NSUInteger requestedSize)
{
    if (!TLASDiagEnabled() || !heapObj || !resObj) return;
    id<MTLHeap> heap = (id<MTLHeap>)heapObj;
    id<MTLResource> res = (id<MTLResource>)resObj;
    const uintptr_t heapPtr = reinterpret_cast<uintptr_t>((__bridge const void*)heap);
    NSUInteger offset = requestedOffset;
    if ([res respondsToSelector:@selector(heapOffset)]) {
        offset = res.heapOffset;
    }
    NSUInteger allocSize = requestedSize;
    if ([res respondsToSelector:@selector(allocatedSize)]) {
        allocSize = std::max(allocSize, res.allocatedSize);
    }
    uint64_t resUid = 0;
    if (kind == HeapResKind::AS) {
        id<MTLAccelerationStructure> as = (id<MTLAccelerationStructure>)resObj;
        allocSize = std::max(allocSize, as.size);
        auto& st = State();
        std::lock_guard<std::mutex> asLock(st.asStateMutex);
        resUid = UniqueASIDLocked(as);
    }
    auto& st = State();
    const uint64_t seq = st.nextHeapAllocSeq.fetch_add(1, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(st.diagMutex);
    auto& rec = st.heapRecords[heapPtr];
    rec.heapType = heap.type;
    rec.heapSize = heap.size;
    if (rec.events.size() >= 4096) {
        if (st.seenTLASHeaps.count(heapPtr) == 0) {
            rec.events.erase(rec.events.begin(), rec.events.begin() + 2048);
        } else {
            rec.overflowed = true;
        }
    }
    if (!rec.overflowed) {
        rec.events.push_back(HeapAllocEvent{seq, resUid, offset, allocSize, kind});
    }
}

static inline void NoteBLASBuild(id accelStructObj)
{
    if (!TLASDiagEnabled() || !accelStructObj) return;
    id<MTLAccelerationStructure> as = (id<MTLAccelerationStructure>)accelStructObj;
    auto& st = State();
    uint64_t uid = 0;
    {
        std::lock_guard<std::mutex> asLock(st.asStateMutex);
        uid = UniqueASIDLocked(as);
    }
    std::lock_guard<std::mutex> lock(st.diagMutex);
    st.blasBuildGen[uid] += 1;
}

static inline void NoteBLASRefit(id accelStructObj)
{
    if (!TLASDiagEnabled() || !accelStructObj) return;
    id<MTLAccelerationStructure> as = (id<MTLAccelerationStructure>)accelStructObj;
    auto& st = State();
    uint64_t uid = 0;
    {
        std::lock_guard<std::mutex> asLock(st.asStateMutex);
        uid = UniqueASIDLocked(as);
    }
    std::lock_guard<std::mutex> lock(st.diagMutex);
    st.blasRefitGen[uid] += 1;
}

static inline void NoteCBCommitted(id cb)
{
    if (!TLASDiagEnabled() || !cb) return;
    const uintptr_t p = reinterpret_cast<uintptr_t>((__bridge const void*)cb);
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.diagMutex);
    if (st.committedCBs.size() > 512) st.committedCBs.clear();
    st.committedCBs.insert(p);
}

static inline void NoteBufferGpuTouched(id bufObj)
{
    if (!TLASDiagEnabled() || !bufObj) return;
    id<MTLBuffer> buf = (id<MTLBuffer>)bufObj;
    if (buf.storageMode != MTLStorageModeShared) return;
    const uintptr_t p = reinterpret_cast<uintptr_t>((__bridge const void*)buf);
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.diagMutex);
    if (st.gpuTouchedBuffers.size() < 4096) st.gpuTouchedBuffers.insert(p);
}

static inline void NotePresent()
{
    if (!TLASDiagEnabled()) return;
    auto& st = State();
    uint32_t builds = 0;
    {
        std::lock_guard<std::mutex> lock(st.diagMutex);
        builds = st.nonEmptyBuildsInCurrentFrame;
        st.nonEmptyBuildsInCurrentFrame = 0;
        st.gpuTouchedBuffers.clear();
    }
    auto& c = st.counters;
    if (builds == 0) c.diagFramesWith0TLAS.fetch_add(1, std::memory_order_relaxed);
    else if (builds == 1) c.diagFramesWith1TLAS.fetch_add(1, std::memory_order_relaxed);
    else c.diagFramesWith2PlusTLAS.fetch_add(1, std::memory_order_relaxed);
}

static inline void ObserveTLASBuild(id encoder, id accelStructObj, id descriptorObj)
{
    if (!TLASDiagEnabled() || !encoder || !accelStructObj || !descriptorObj) return;
    if (![descriptorObj isKindOfClass:[MTLInstanceAccelerationStructureDescriptor class]]) {
        NoteBLASBuild(accelStructObj);
        return;
    }
    const uint64_t t0 = NowNs();
    auto& st = State();
    auto& c = st.counters;
    c.diagTotalBuilds.fetch_add(1, std::memory_order_relaxed);

    id<MTLAccelerationStructure> tlas = (id<MTLAccelerationStructure>)accelStructObj;
    MTLInstanceAccelerationStructureDescriptor* inst =
        (MTLInstanceAccelerationStructureDescriptor*)descriptorObj;

    const NSUInteger count = inst.instanceCount;
    NSArray<id<MTLAccelerationStructure>>* instAS = inst.instancedAccelerationStructures;
    const NSUInteger instASCount = instAS ? instAS.count : 0;
    if (count == 0 || instASCount == 0) {
        c.diagEmptyBuilds.fetch_add(1, std::memory_order_relaxed);
        const uint64_t dt = NowNs() - t0;
        c.diagOverheadNs.fetch_add(dt, std::memory_order_relaxed);
        c.diagOverheadSamples.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    UFRWeakCBBoxObj* cbBox = objc_getAssociatedObject(encoder, &kASEncoderCBKey);
    id<MTLCommandBuffer> cb = cbBox ? cbBox->cb : nil;
    id<MTLCommandQueue> queue = cb ? cb.commandQueue : nil;
    const uintptr_t queuePtr = reinterpret_cast<uintptr_t>((__bridge const void*)queue);
    const uintptr_t cbPtr = reinterpret_cast<uintptr_t>((__bridge const void*)cb);

    NSString* label = tlas.label;
    const uint64_t labelHash = HashLabelFNV1a(label);

    uint64_t curUid = 0;
    std::vector<uint64_t> curInstASIds;
    curInstASIds.reserve(instASCount);
    {
        std::lock_guard<std::mutex> asLock(st.asStateMutex);
        curUid = UniqueASIDLocked(tlas);
        for (NSUInteger i = 0; i < instASCount; ++i) {
            curInstASIds.push_back(UniqueASIDLocked(instAS[i]));
        }
    }

    const MTLAccelerationStructureInstanceDescriptorType descType = inst.instanceDescriptorType;
    NSUInteger minStride = 0;
    if (descType == MTLAccelerationStructureInstanceDescriptorTypeDefault) {
        minStride = sizeof(MTLAccelerationStructureInstanceDescriptor);
    } else if (descType == MTLAccelerationStructureInstanceDescriptorTypeUserID) {
        minStride = sizeof(MTLAccelerationStructureUserIDInstanceDescriptor);
    }
    const NSUInteger stride = inst.instanceDescriptorStride ? inst.instanceDescriptorStride : minStride;
    const NSUInteger descOffset = inst.instanceDescriptorBufferOffset;
    id<MTLBuffer> instBuf = inst.instanceDescriptorBuffer;

    bool instBufCpuReadable = false;
    bool instBufValid = false;
    bool hasBadIndex = false;
    bool hasNonFinite = false;
    uint64_t transformHash = 14695981039346656037ULL;
    std::vector<uint64_t> curResolvedIds;

    if (instBuf) {
        const MTLStorageMode sm = instBuf.storageMode;
        if (sm == MTLStorageModeShared) {
            c.diagInstBufShared.fetch_add(1, std::memory_order_relaxed);
            instBufCpuReadable = true;
        } else if (sm == MTLStorageModePrivate) {
            c.diagInstBufPrivate.fetch_add(1, std::memory_order_relaxed);
        } else {
            c.diagInstBufOtherMode.fetch_add(1, std::memory_order_relaxed);
            instBufCpuReadable = (sm == MTLStorageModeManaged);
        }
    } else {
        c.diagInstBufPrivate.fetch_add(1, std::memory_order_relaxed);
    }

    if (instBufCpuReadable && minStride > 0 && stride >= minStride) {
        const uint8_t* rawBase = static_cast<const uint8_t*>(instBuf.contents);
        if (rawBase && descOffset <= instBuf.length && count <= (instBuf.length - descOffset) / stride) {
            instBufValid = true;
            curResolvedIds.reserve(count);
            const uint8_t* ptr = rawBase + descOffset;
            for (NSUInteger i = 0; i < count; ++i) {
                const uint8_t* elem = ptr + i * stride;
                uint32_t asIdx = 0;
                std::memcpy(&asIdx, elem + 60, sizeof(uint32_t));
                if (asIdx >= instASCount || curInstASIds[asIdx] == 0) {
                    hasBadIndex = true;
                    break;
                }
                curResolvedIds.push_back(curInstASIds[asIdx]);
                // Validate 4x3 float transform matrix (bytes 0..47) and hash for movement telemetry
                float mat[12];
                std::memcpy(mat, elem, sizeof(mat));
                for (int k = 0; k < 12; ++k) {
                    if (!std::isfinite(mat[k])) {
                        hasNonFinite = true;
                    }
                    uint32_t bits = 0;
                    std::memcpy(&bits, &mat[k], sizeof(uint32_t));
                    transformHash ^= bits;
                    transformHash *= 1099511628211ULL;
                }
            }
        }
    }
    if (hasBadIndex) c.diagInstBadIndex.fetch_add(1, std::memory_order_relaxed);
    if (hasNonFinite) c.diagInstNonFiniteMatrix.fetch_add(1, std::memory_order_relaxed);

    id<MTLHeap> curHeap = tlas.heap;
    const uintptr_t curHeapPtr = reinterpret_cast<uintptr_t>((__bridge const void*)curHeap);
    const NSUInteger curHeapOffset = curHeap ? tlas.heapOffset : 0;
    const NSUInteger curAsSize = tlas.size;
    const NSUInteger curAllocSize = std::max(curAsSize, tlas.allocatedSize);
    const bool curUntracked = (tlas.hazardTrackingMode == MTLHazardTrackingModeUntracked);
    if (!curHeap) c.diagNonHeapTLAS.fetch_add(1, std::memory_order_relaxed);

    const uint64_t curAllocSeq = st.nextHeapAllocSeq.load(std::memory_order_relaxed);

    {
        std::lock_guard<std::mutex> lock(st.diagMutex);
        const uint32_t slotInFrame = st.nonEmptyBuildsInCurrentFrame++;
        if (curHeapPtr) st.seenTLASHeaps.insert(curHeapPtr);
        if (queuePtr) st.seenTLASQueues.insert(queuePtr);
        if (label && label.length > 0 && st.seenTLASLabels.size() < 32) {
            st.seenTLASLabels.insert(std::string(label.UTF8String));
        }

        const bool instBufGpuTouched =
            instBuf && st.gpuTouchedBuffers.count(reinterpret_cast<uintptr_t>((__bridge const void*)instBuf)) > 0;
        if (instBufGpuTouched) c.diagInstBufGpuTouched.fetch_add(1, std::memory_order_relaxed);

        std::vector<uint64_t> curBlasBuildGens;
        std::vector<uint64_t> curBlasRefitGens;
        curBlasBuildGens.reserve(instASCount);
        curBlasRefitGens.reserve(instASCount);
        for (uint64_t bid : curInstASIds) {
            auto bit = st.blasBuildGen.find(bid);
            curBlasBuildGens.push_back(bit != st.blasBuildGen.end() ? bit->second : 0);
            auto rit = st.blasRefitGen.find(bid);
            curBlasRefitGens.push_back(rit != st.blasRefitGen.end() ? rit->second : 0);
        }

        const TLASStreamKey key{queuePtr, slotInFrame, labelHash};
        auto& stream = st.diagStreams[key];
        if (!stream.hasPrev) {
            c.diagFirstOnStream.fetch_add(1, std::memory_order_relaxed);
        } else {
            c.diagNonEmptyPairs.fetch_add(1, std::memory_order_relaxed);

            // 1. Instance count delta & topology comparison
            const NSUInteger delta = (count >= stream.prevInstanceCount)
                ? (count - stream.prevInstanceCount)
                : (stream.prevInstanceCount - count);
            if (delta == 0) c.diagDeltaZero.fetch_add(1, std::memory_order_relaxed);
            else if (delta <= 5) c.diagDelta1to5.fetch_add(1, std::memory_order_relaxed);
            else if (delta <= 20) c.diagDelta6to20.fetch_add(1, std::memory_order_relaxed);
            else c.diagDelta21Plus.fetch_add(1, std::memory_order_relaxed);

            const bool descShapeMatched =
                (count == stream.prevInstanceCount &&
                 descType == stream.prevDescType &&
                 stride == stream.prevStride);
            if (descShapeMatched) c.diagDescShapeMatched.fetch_add(1, std::memory_order_relaxed);

            bool topoAndBlasGenMatched = false;
            if (!instBufValid || hasBadIndex) {
                // Counted via instBuf/badIndex counters
            } else if (count != stream.prevInstanceCount) {
                c.diagFailCountChanged.fetch_add(1, std::memory_order_relaxed);
            } else if (descType != stream.prevDescType || stride != stream.prevStride) {
                c.diagFailDescShapeChanged.fetch_add(1, std::memory_order_relaxed);
            } else if (curInstASIds != stream.prevInstancedASIds) {
                c.diagFailBlasSetChanged.fetch_add(1, std::memory_order_relaxed);
            } else if (curResolvedIds != stream.prevResolvedBlasIds) {
                c.diagFailInstanceMapChanged.fetch_add(1, std::memory_order_relaxed);
            } else {
                c.diagTopologyMatched.fetch_add(1, std::memory_order_relaxed);
                if (curBlasBuildGens == stream.prevInstancedBlasBuildGens) {
                    topoAndBlasGenMatched = true;
                    c.diagTopologyAndBlasGenMatched.fetch_add(1, std::memory_order_relaxed);
                } else {
                    c.diagBlasRebuiltBetween.fetch_add(1, std::memory_order_relaxed);
                }
                if (curBlasRefitGens != stream.prevInstancedBlasRefitGens) {
                    c.diagBlasRefittedBetween.fetch_add(1, std::memory_order_relaxed);
                }
                if (transformHash != stream.prevTransformHash) {
                    c.diagTransformsChanged.fetch_add(1, std::memory_order_relaxed);
                } else {
                    c.diagTransformsIdentical.fetch_add(1, std::memory_order_relaxed);
                }
            }

            // 2. Heap, lifetime & aliasing safety check
            id<MTLAccelerationStructure> prevStrong = stream.prevTLAS;
            const bool prevAlive = (prevStrong != nil);
            const bool sameObj = (prevAlive && prevStrong == tlas) || (curUid == stream.prevUniqueId);
            if (prevAlive) c.diagPrevAlive.fetch_add(1, std::memory_order_relaxed);
            else c.diagPrevDead.fetch_add(1, std::memory_order_relaxed);
            if (sameObj) c.diagSameObjectReused.fetch_add(1, std::memory_order_relaxed);

            const bool prevAliasable = prevAlive ? [prevStrong isAliasable] : false;
            if (prevAliasable) c.diagPrevAliasable.fetch_add(1, std::memory_order_relaxed);

            bool disjointMem = true;
            if (stream.prevHeapPtr != 0 && curHeapPtr != 0) {
                if (stream.prevHeapPtr == curHeapPtr) {
                    c.diagSameHeap.fetch_add(1, std::memory_order_relaxed);
                    if (stream.prevHeapOffset == curHeapOffset) {
                        disjointMem = false;
                        c.diagExactSameOffset.fetch_add(1, std::memory_order_relaxed);
                    } else if (RangesOverlap(stream.prevHeapOffset, stream.prevAllocSize,
                                             curHeapOffset, curAllocSize)) {
                        disjointMem = false;
                        c.diagPartialOverlapNewTLAS.fetch_add(1, std::memory_order_relaxed);
                    } else {
                        c.diagDisjointSameHeap.fetch_add(1, std::memory_order_relaxed);
                    }
                } else {
                    c.diagDifferentHeap.fetch_add(1, std::memory_order_relaxed);
                }
            }

            bool overlapOtherAS = false;
            bool overlapBuf = false;
            bool overlapTex = false;
            bool historyOverflow = false;
            if (stream.prevHeapPtr != 0) {
                auto hit = st.heapRecords.find(stream.prevHeapPtr);
                if (hit != st.heapRecords.end()) {
                    historyOverflow = hit->second.overflowed;
                    for (const auto& ev : hit->second.events) {
                        if (ev.seq < stream.prevAllocSeq) continue;
                        if (ev.kind == HeapResKind::AS && ev.resUniqueId == curUid) continue;
                        if (RangesOverlap(stream.prevHeapOffset, stream.prevAllocSize, ev.offset, ev.size)) {
                            if (ev.kind == HeapResKind::AS) overlapOtherAS = true;
                            else if (ev.kind == HeapResKind::Buffer) overlapBuf = true;
                            else if (ev.kind == HeapResKind::Texture) overlapTex = true;
                        }
                    }
                    // Prune events older than the oldest remaining stream on this heap.
                    uint64_t minSeq = curAllocSeq;
                    for (const auto& kv : st.diagStreams) {
                        if (&kv.second == &stream || !kv.second.hasPrev) continue;
                        if (kv.second.prevHeapPtr == stream.prevHeapPtr) {
                            minSeq = std::min(minSeq, kv.second.prevAllocSeq);
                        }
                    }
                    auto& evs = hit->second.events;
                    evs.erase(
                        std::remove_if(evs.begin(), evs.end(),
                            [minSeq](const HeapAllocEvent& ev) { return ev.seq < minSeq; }),
                        evs.end());
                    if (evs.size() < 4096) hit->second.overflowed = false;
                }
            }
            if (overlapOtherAS) c.diagOverlapOtherAS.fetch_add(1, std::memory_order_relaxed);
            if (overlapBuf) c.diagOverlapBuffer.fetch_add(1, std::memory_order_relaxed);
            if (overlapTex) c.diagOverlapTexture.fetch_add(1, std::memory_order_relaxed);
            if (historyOverflow) c.diagHeapHistoryOverflow.fetch_add(1, std::memory_order_relaxed);

            const bool noThirdPartyOverlap =
                !overlapOtherAS && !overlapBuf && !overlapTex && !historyOverflow;
            // On Automatic heaps, makeAliasable lets the driver silently reuse memory.
            // On Placement heaps, Metal marks placed resources isAliasable=YES at creation,
            // and all memory reuse occurs via explicit offset allocations tracked above.
            const bool automaticAliasUnsafe =
                (stream.prevHeapPtr != 0 && stream.prevHeapType == MTLHeapTypeAutomatic && prevAliasable);
            const bool heapSafeOutOfPlace =
                prevAlive && !automaticAliasUnsafe && !sameObj && disjointMem && noThirdPartyOverlap;
            if (heapSafeOutOfPlace) c.diagHeapSafe.fetch_add(1, std::memory_order_relaxed);

            // 3. GPU dependency check
            const bool sameQueue = (queue != nil && stream.prevQueue == queue);
            if (sameQueue) c.diagSameQueue.fetch_add(1, std::memory_order_relaxed);
            else c.diagCrossQueue.fetch_add(1, std::memory_order_relaxed);

            const bool prevCommitted =
                (stream.prevCBPtr != 0) &&
                (stream.prevCBPtr == cbPtr || st.committedCBs.count(stream.prevCBPtr) > 0);
            if (prevCommitted) c.diagPrevCBCommitted.fetch_add(1, std::memory_order_relaxed);
            else c.diagPrevCBUncommitted.fetch_add(1, std::memory_order_relaxed);

            if (curUntracked || stream.prevUntracked) {
                c.diagUntrackedHazard.fetch_add(1, std::memory_order_relaxed);
            }
            if (curAsSize != stream.prevAsSize) {
                c.diagSizeChanged.fetch_add(1, std::memory_order_relaxed);
            }
            const bool gpuDepSafe = sameQueue && prevCommitted && !curUntracked && !stream.prevUntracked;
            if (gpuDepSafe) c.diagGpuDepSafe.fetch_add(1, std::memory_order_relaxed);

            // 4. Composite safe eligibility
            const bool syncSafe = instBufValid && !hasBadIndex && !hasNonFinite && !instBufGpuTouched;
            if (topoAndBlasGenMatched && heapSafeOutOfPlace && gpuDepSafe && syncSafe) {
                c.diagSafeOutOfPlaceEligible.fetch_add(1, std::memory_order_relaxed);
            }
            if (topoAndBlasGenMatched && sameObj && !prevAliasable && noThirdPartyOverlap && gpuDepSafe && syncSafe) {
                c.diagSafeInPlaceSameOffsetEligible.fetch_add(1, std::memory_order_relaxed);
            }
        }

        // Update stream state (strictly __weak ref to tlas, zero lifecycle alteration!)
        stream.hasPrev = true;
        stream.prevTLAS = tlas;
        stream.prevUniqueId = curUid;
        stream.prevHeapPtr = curHeapPtr;
        stream.prevHeapType = curHeap ? curHeap.type : MTLHeapTypeAutomatic;
        stream.prevHeapOffset = curHeapOffset;
        stream.prevAllocSize = curAllocSize;
        stream.prevAsSize = curAsSize;
        stream.prevAllocSeq = curAllocSeq;
        stream.prevUntracked = curUntracked;
        stream.prevQueue = queue;
        stream.prevCBPtr = cbPtr;
        stream.prevInstanceCount = count;
        stream.prevDescType = descType;
        stream.prevStride = stride;
        stream.prevTransformHash = transformHash;
        stream.prevInstancedASIds = std::move(curInstASIds);
        stream.prevResolvedBlasIds = std::move(curResolvedIds);
        stream.prevInstancedBlasBuildGens = std::move(curBlasBuildGens);
        stream.prevInstancedBlasRefitGens = std::move(curBlasRefitGens);
    }

    const uint64_t dt = NowNs() - t0;
    c.diagOverheadNs.fetch_add(dt, std::memory_order_relaxed);
    c.diagOverheadSamples.fetch_add(1, std::memory_order_relaxed);
    uint64_t prevMax = c.diagOverheadMaxNs.load(std::memory_order_relaxed);
    while (dt > prevMax && !c.diagOverheadMaxNs.compare_exchange_weak(prevMax, dt, std::memory_order_relaxed)) {}
}

// ============================================================================
// P0-2: Volumetric Fog Threadgroup (4-Factor Joint Identity Verification)
// ============================================================================

static inline void NoteLibraryCreatedFromData(id library, dispatch_data_t data)
{
    if (!VolFogTGOptEnabled() || !library || !data) return;
    if (dispatch_data_get_size(data) != kVolFogScatterLibSize) return;
    const void* buf = nullptr;
    size_t mappedSize = 0;
    dispatch_data_t contiguous = dispatch_data_create_map(data, &buf, &mappedSize);
    if (!contiguous || !buf || mappedSize != kVolFogScatterLibSize) return;
    uint8_t digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(buf, static_cast<CC_LONG>(mappedSize), digest);
    if (std::memcmp(digest, kVolFogScatterLibSHA256, CC_SHA256_DIGEST_LENGTH) == 0) {
        objc_setAssociatedObject(library, &kVolFogLibTagKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        State().counters.volFogLibMatched.fetch_add(1, std::memory_order_relaxed);
    }
}

static inline void NoteFunctionCreated(id fn, id library, NSString* name)
{
    if (!VolFogTGOptEnabled() || !fn || !library || !name) return;
    if (!objc_getAssociatedObject(library, &kVolFogLibTagKey)) return;
    if ([name isEqualToString:@"computeMain"]) {
        objc_setAssociatedObject(fn, &kVolFogFnTagKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        State().counters.volFogFnMatched.fetch_add(1, std::memory_order_relaxed);
    }
}

static inline void NoteComputePipelineCreated(id psoObj, id fnOrDesc)
{
    if (!VolFogTGOptEnabled() || !psoObj || !fnOrDesc) return;
    id fn = [fnOrDesc isKindOfClass:[MTLComputePipelineDescriptor class]]
        ? ((MTLComputePipelineDescriptor*)fnOrDesc).computeFunction
        : fnOrDesc;
    if (!fn || !objc_getAssociatedObject(fn, &kVolFogFnTagKey)) return;
    id<MTLComputePipelineState> pso = (id<MTLComputePipelineState>)psoObj;
    if (pso.staticThreadgroupMemoryLength != 0 || pso.maxTotalThreadsPerThreadgroup < 64) return;
    objc_setAssociatedObject(pso, &kVolFogPsoTagKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    State().counters.volFogPsoMatched.fetch_add(1, std::memory_order_relaxed);
}

static inline UFRComputeVolFogEncStateObj* ComputeEncState(id encoder, bool create)
{
    if (!encoder) return nil;
    UFRComputeVolFogEncStateObj* st = objc_getAssociatedObject(encoder, &kComputeEncStateKey);
    if (!st && create) {
        st = [UFRComputeVolFogEncStateObj new];
        objc_setAssociatedObject(encoder, &kComputeEncStateKey, st, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    return st;
}

static inline void NoteComputePipelineBound(id encoder, id pso)
{
    if (!VolFogTGOptEnabled() || !encoder) return;
    const bool isVolFog = pso && objc_getAssociatedObject(pso, &kVolFogPsoTagKey) != nil;
    if (UFRComputeVolFogEncStateObj* st = ComputeEncState(encoder, isVolFog)) {
        st->currentPsoIsVolFog = isVolFog;
    }
}

static inline void NoteComputeTextureBound(id encoder, id<MTLTexture> tex, NSUInteger index)
{
    if (!VolFogTGOptEnabled() || !encoder) return;
    if (index != 4 && index != 5) return;
    const bool is3D128 = tex && tex.textureType == MTLTextureType3D && tex.depth == 128;
    UFRComputeVolFogEncStateObj* st = ComputeEncState(encoder, is3D128);
    if (!st) return;
    if (index == 4) st->tex4 = tex;
    else st->tex5 = tex;
}

static inline void NoteComputeTexturesBound(id encoder,
                                            const id<MTLTexture> __unsafe_unretained* textures,
                                            NSRange range)
{
    if (!VolFogTGOptEnabled() || !encoder || !textures || range.length == 0) return;
    const NSUInteger end = range.location + range.length;
    if (4 >= range.location && 4 < end) NoteComputeTextureBound(encoder, textures[4 - range.location], 4);
    if (5 >= range.location && 5 < end) NoteComputeTextureBound(encoder, textures[5 - range.location], 5);
}

static inline bool FilterComputeDispatch(id encoder, MTLSize& grid, MTLSize& tg)
{
    if (!VolFogTGOptEnabled() || !encoder) return false;
    UFRComputeVolFogEncStateObj* st = ComputeEncState(encoder, false);
    if (!st || !st->currentPsoIsVolFog) return false;

    // Factor 3: Resource layout verification (both 3D history texture_4 & 3D RGBA16F output rw_image_0, depth=128).
    id<MTLTexture> t4 = st->tex4;
    id<MTLTexture> t5 = st->tex5;
    if (!t4 || !t5 ||
        t4.textureType != MTLTextureType3D || t4.depth != 128 ||
        t5.textureType != MTLTextureType3D || t5.depth != 128 ||
        t5.pixelFormat != MTLPixelFormatRGBA16Float) {
        State().counters.volFogSkippedLayout.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    // Factor 4: Dispatch shape verification ((gx, gy, 128) x (8, 8, 1) -> (gx*2, gy*2, 32) x (4, 4, 4)).
    if (tg.width != 8 || tg.height != 8 || tg.depth != 1 ||
        grid.depth != 128 || grid.width == 0 || grid.height == 0) {
        State().counters.volFogSkippedShape.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    grid = MTLSizeMake(grid.width * 2, grid.height * 2, 32);
    tg = MTLSizeMake(4, 4, 4);
    State().counters.volFogDispatchesReshaped.fetch_add(1, std::memory_order_relaxed);
    return true;
}

// ============================================================================
// P0-3: Compute useResources:count:usage: Pointer Deduplication
// ============================================================================

template <typename OrigFn>
static inline void CallUseResourcesDedup(
    const id __unsafe_unretained* resources, NSUInteger count,
    MTLResourceUsage usage, OrigFn&& callOriginal)
{
    if (!UseResourcesDedupEnabled() || !resources || count <= 64) {
        callOriginal(resources, count, usage);
        return;
    }

    const uint64_t t0 = NowNs();

    // Thread-local generation-stamped open-addressed pointer hash table (zero heap churn, zero per-call memset).
    struct DedupScratch {
        std::vector<uintptr_t> keys;
        std::vector<uint32_t> stamps;
        std::vector<id __unsafe_unretained> unique;
        uint32_t gen = 0;

        void prepare(size_t n) {
            size_t cap = 256;
            while (cap < n * 2) cap <<= 1;
            if (keys.size() < cap) {
                keys.assign(cap, 0);
                stamps.assign(cap, 0);
                gen = 0;
            }
            if (++gen == 0) {
                std::fill(stamps.begin(), stamps.end(), 0);
                gen = 1;
            }
            unique.clear();
            if (unique.capacity() < n) unique.reserve(n);
        }
    };
    static thread_local DedupScratch tls;
    tls.prepare(static_cast<size_t>(count));

    const size_t mask = tls.keys.size() - 1;
    const uint32_t curGen = tls.gen;
    for (NSUInteger i = 0; i < count; ++i) {
        id __unsafe_unretained res = resources[i];
        if (!res) continue;
        const uintptr_t p = reinterpret_cast<uintptr_t>((__bridge const void*)res);
        // Pointer hash (aligned pointers shift right by 4).
        size_t slot = ((p >> 4) ^ (p >> 17)) & mask;
        bool seen = false;
        while (tls.stamps[slot] == curGen) {
            if (tls.keys[slot] == p) {
                seen = true;
                break;
            }
            slot = (slot + 1) & mask;
        }
        if (!seen) {
            tls.stamps[slot] = curGen;
            tls.keys[slot] = p;
            tls.unique.push_back(res);
        }
    }

    const uint64_t t1 = NowNs();
    const NSUInteger uniqueCount = static_cast<NSUInteger>(tls.unique.size());
    if (uniqueCount > 0) {
        callOriginal(tls.unique.data(), uniqueCount, usage);
    }
    const uint64_t t2 = NowNs();

    auto& c = State().counters;
    c.dedupCalls.fetch_add(1, std::memory_order_relaxed);
    c.dedupRawResources.fetch_add(count, std::memory_order_relaxed);
    c.dedupUniqueResources.fetch_add(uniqueCount, std::memory_order_relaxed);
    c.dedupOverheadNs.fetch_add(t1 - t0, std::memory_order_relaxed);
    c.dedupDriverCallNs.fetch_add(t2 - t1, std::memory_order_relaxed);
}

// ============================================================================
// Telemetry / Status Export
// ============================================================================

static inline NSDictionary* StatusDictionary()
{
    auto& c = State().counters;
    const uint64_t rawR = c.dedupRawResources.load(std::memory_order_relaxed);
    const uint64_t uniqR = c.dedupUniqueResources.load(std::memory_order_relaxed);
    const uint64_t dedupCalls = c.dedupCalls.load(std::memory_order_relaxed);
    const uint64_t ovNs = c.dedupOverheadNs.load(std::memory_order_relaxed);
    const uint64_t drvNs = c.dedupDriverCallNs.load(std::memory_order_relaxed);
    const uint64_t diagPairs = c.diagNonEmptyPairs.load(std::memory_order_relaxed);
    const uint64_t diagSamples = c.diagOverheadSamples.load(std::memory_order_relaxed);
    const uint64_t diagOvNs = c.diagOverheadNs.load(std::memory_order_relaxed);
    const uint64_t diagOvMaxNs = c.diagOverheadMaxNs.load(std::memory_order_relaxed);
    const uint64_t diagTopo = c.diagTopologyMatched.load(std::memory_order_relaxed);
    const uint64_t diagTopoGen = c.diagTopologyAndBlasGenMatched.load(std::memory_order_relaxed);
    const uint64_t diagHeapSafe = c.diagHeapSafe.load(std::memory_order_relaxed);
    const uint64_t diagGpuSafe = c.diagGpuDepSafe.load(std::memory_order_relaxed);
    const uint64_t diagSafeOop = c.diagSafeOutOfPlaceEligible.load(std::memory_order_relaxed);
    const uint64_t diagSafeIp = c.diagSafeInPlaceSameOffsetEligible.load(std::memory_order_relaxed);
    auto pct = [diagPairs](uint64_t n) -> double {
        return diagPairs ? (100.0 * double(n) / double(diagPairs)) : 0.0;
    };
    size_t distinctStreams = 0, distinctHeaps = 0, distinctQueues = 0;
    NSMutableArray* labelsArr = [NSMutableArray array];
    NSMutableArray* heapInfoArr = [NSMutableArray array];
    {
        auto& st = State();
        std::lock_guard<std::mutex> lock(st.diagMutex);
        distinctStreams = st.diagStreams.size();
        distinctHeaps = st.seenTLASHeaps.size();
        distinctQueues = st.seenTLASQueues.size();
        for (const auto& s : st.seenTLASLabels) {
            [labelsArr addObject:[NSString stringWithUTF8String:s.c_str()]];
        }
        for (uintptr_t hp : st.seenTLASHeaps) {
            auto hit = st.heapRecords.find(hp);
            if (hit != st.heapRecords.end()) {
                [heapInfoArr addObject:@{
                    @"heapType": hit->second.heapType == MTLHeapTypePlacement ? @"placement" : @"automatic",
                    @"heapSizeBytes": @(hit->second.heapSize),
                    @"overflowed": @(hit->second.overflowed),
                }];
            }
        }
    }
    return @{
        @"schema": @"ufr-native-render-opt-v2",
        @"config": @{
            @"tlasRefitMode": @(TLASRefitMode()),
            @"tlasRebuildInterval": @(TLASRebuildInterval()),
            @"volFogTGOpt": @(VolFogTGOptEnabled()),
            @"useResourcesDedup": @(UseResourcesDedupEnabled()),
            @"tlasDiag": @(TLASDiagEnabled()),
        },
        @"tlasDiag": @{
            @"totalBuilds": @(c.diagTotalBuilds.load(std::memory_order_relaxed)),
            @"emptyBuilds": @(c.diagEmptyBuilds.load(std::memory_order_relaxed)),
            @"firstOnStream": @(c.diagFirstOnStream.load(std::memory_order_relaxed)),
            @"nonEmptyPairs": @(diagPairs),
            @"distinctLogicalStreams": @(distinctStreams),
            @"distinctHeaps": @(distinctHeaps),
            @"distinctQueues": @(distinctQueues),
            @"labels": labelsArr,
            @"heaps": heapInfoArr,
            @"ratesPct": @{
                @"topologyMatchPct": @(pct(diagTopo)),
                @"topologyAndBlasGenMatchPct": @(pct(diagTopoGen)),
                @"heapSafePct": @(pct(diagHeapSafe)),
                @"gpuDepSafePct": @(pct(diagGpuSafe)),
                @"safeOutOfPlaceRefitPct": @(pct(diagSafeOop)),
                @"safeInPlaceSameObjPct": @(pct(diagSafeIp)),
            },
            @"topology": @{
                @"descShapeMatched": @(c.diagDescShapeMatched.load(std::memory_order_relaxed)),
                @"topologyMatched": @(diagTopo),
                @"topologyAndBlasGenMatched": @(diagTopoGen),
                @"blasRebuiltBetween": @(c.diagBlasRebuiltBetween.load(std::memory_order_relaxed)),
                @"blasRefittedBetween": @(c.diagBlasRefittedBetween.load(std::memory_order_relaxed)),
                @"transformsChanged": @(c.diagTransformsChanged.load(std::memory_order_relaxed)),
                @"transformsIdentical": @(c.diagTransformsIdentical.load(std::memory_order_relaxed)),
                @"failCountChanged": @(c.diagFailCountChanged.load(std::memory_order_relaxed)),
                @"failDescShapeChanged": @(c.diagFailDescShapeChanged.load(std::memory_order_relaxed)),
                @"failBlasSetChanged": @(c.diagFailBlasSetChanged.load(std::memory_order_relaxed)),
                @"failInstanceMapChanged": @(c.diagFailInstanceMapChanged.load(std::memory_order_relaxed)),
                @"instCountDelta": @{
                    @"zero": @(c.diagDeltaZero.load(std::memory_order_relaxed)),
                    @"d1to5": @(c.diagDelta1to5.load(std::memory_order_relaxed)),
                    @"d6to20": @(c.diagDelta6to20.load(std::memory_order_relaxed)),
                    @"d21Plus": @(c.diagDelta21Plus.load(std::memory_order_relaxed)),
                },
            },
            @"heapSafety": @{
                @"nonHeapTLAS": @(c.diagNonHeapTLAS.load(std::memory_order_relaxed)),
                @"prevAlive": @(c.diagPrevAlive.load(std::memory_order_relaxed)),
                @"prevDead": @(c.diagPrevDead.load(std::memory_order_relaxed)),
                @"prevAliasable": @(c.diagPrevAliasable.load(std::memory_order_relaxed)),
                @"sameObjectReused": @(c.diagSameObjectReused.load(std::memory_order_relaxed)),
                @"sameHeap": @(c.diagSameHeap.load(std::memory_order_relaxed)),
                @"differentHeap": @(c.diagDifferentHeap.load(std::memory_order_relaxed)),
                @"exactSameOffset": @(c.diagExactSameOffset.load(std::memory_order_relaxed)),
                @"partialOverlapNewTLAS": @(c.diagPartialOverlapNewTLAS.load(std::memory_order_relaxed)),
                @"disjointSameHeap": @(c.diagDisjointSameHeap.load(std::memory_order_relaxed)),
                @"overlapOtherAS": @(c.diagOverlapOtherAS.load(std::memory_order_relaxed)),
                @"overlapBuffer": @(c.diagOverlapBuffer.load(std::memory_order_relaxed)),
                @"overlapTexture": @(c.diagOverlapTexture.load(std::memory_order_relaxed)),
                @"historyOverflow": @(c.diagHeapHistoryOverflow.load(std::memory_order_relaxed)),
                @"heapSafe": @(diagHeapSafe),
            },
            @"gpuDepAndSync": @{
                @"sameQueue": @(c.diagSameQueue.load(std::memory_order_relaxed)),
                @"crossQueue": @(c.diagCrossQueue.load(std::memory_order_relaxed)),
                @"prevCBCommitted": @(c.diagPrevCBCommitted.load(std::memory_order_relaxed)),
                @"prevCBUncommitted": @(c.diagPrevCBUncommitted.load(std::memory_order_relaxed)),
                @"untrackedHazard": @(c.diagUntrackedHazard.load(std::memory_order_relaxed)),
                @"sizeChanged": @(c.diagSizeChanged.load(std::memory_order_relaxed)),
                @"gpuDepSafe": @(diagGpuSafe),
                @"instBufShared": @(c.diagInstBufShared.load(std::memory_order_relaxed)),
                @"instBufPrivate": @(c.diagInstBufPrivate.load(std::memory_order_relaxed)),
                @"instBufOtherMode": @(c.diagInstBufOtherMode.load(std::memory_order_relaxed)),
                @"instBufGpuTouched": @(c.diagInstBufGpuTouched.load(std::memory_order_relaxed)),
                @"instBadIndex": @(c.diagInstBadIndex.load(std::memory_order_relaxed)),
                @"instNonFiniteMatrix": @(c.diagInstNonFiniteMatrix.load(std::memory_order_relaxed)),
            },
            @"composite": @{
                @"safeOutOfPlaceEligible": @(diagSafeOop),
                @"safeInPlaceSameObjEligible": @(diagSafeIp),
            },
            @"frameCadence": @{
                @"framesWith0TLAS": @(c.diagFramesWith0TLAS.load(std::memory_order_relaxed)),
                @"framesWith1TLAS": @(c.diagFramesWith1TLAS.load(std::memory_order_relaxed)),
                @"framesWith2PlusTLAS": @(c.diagFramesWith2PlusTLAS.load(std::memory_order_relaxed)),
            },
            @"overhead": @{
                @"samples": @(diagSamples),
                @"meanUs": @(diagSamples ? (double(diagOvNs) / 1000.0 / double(diagSamples)) : 0.0),
                @"maxUs": @(double(diagOvMaxNs) / 1000.0),
            },
        },
        @"tlasRefit": @{
            @"sizeQueryAdjusted": @(c.sizeQueryAdjusted.load(std::memory_order_relaxed)),
            @"refitsApplied": @(c.tlasRefitsApplied.load(std::memory_order_relaxed)),
            @"buildsWithRefitUsage": @(c.tlasBuildsWithRefitUsage.load(std::memory_order_relaxed)),
            @"fallbacks": @{
                @"firstBuild": @(c.tlasFallbackFirstBuild.load(std::memory_order_relaxed)),
                @"periodicRebuild": @(c.tlasFallbackPeriodicRebuild.load(std::memory_order_relaxed)),
                @"topologyChanged": @(c.tlasFallbackTopologyChanged.load(std::memory_order_relaxed)),
                @"descShapeChanged": @(c.tlasFallbackDescShapeChanged.load(std::memory_order_relaxed)),
                @"privateInstBuf": @(c.tlasFallbackPrivateInstBuf.load(std::memory_order_relaxed)),
                @"unsupportedDescType": @(c.tlasFallbackUnsupportedDescType.load(std::memory_order_relaxed)),
                @"undersizedAS": @(c.tlasFallbackUndersizedAS.load(std::memory_order_relaxed)),
                @"undersizedScratch": @(c.tlasFallbackUndersizedScratch.load(std::memory_order_relaxed)),
                @"untracked": @(c.tlasFallbackUntracked.load(std::memory_order_relaxed)),
                @"crossQueue": @(c.tlasFallbackCrossQueue.load(std::memory_order_relaxed)),
                @"missingCB": @(c.tlasFallbackMissingCB.load(std::memory_order_relaxed)),
                @"badIndex": @(c.tlasFallbackBadIndex.load(std::memory_order_relaxed)),
                @"empty": @(c.tlasFallbackEmpty.load(std::memory_order_relaxed)),
            },
        },
        @"volFogTG": @{
            @"libMatched": @(c.volFogLibMatched.load(std::memory_order_relaxed)),
            @"fnMatched": @(c.volFogFnMatched.load(std::memory_order_relaxed)),
            @"psoMatched": @(c.volFogPsoMatched.load(std::memory_order_relaxed)),
            @"dispatchesReshaped": @(c.volFogDispatchesReshaped.load(std::memory_order_relaxed)),
            @"skippedLayout": @(c.volFogSkippedLayout.load(std::memory_order_relaxed)),
            @"skippedShape": @(c.volFogSkippedShape.load(std::memory_order_relaxed)),
        },
        @"useResourcesDedup": @{
            @"calls": @(dedupCalls),
            @"rawResources": @(rawR),
            @"uniqueResources": @(uniqR),
            @"savedResources": @(rawR >= uniqR ? (rawR - uniqR) : 0ULL),
            @"dedupOverheadMeanUs": @(dedupCalls ? (double(ovNs) / 1000.0 / double(dedupCalls)) : 0.0),
            @"driverCallMeanUs": @(dedupCalls ? (double(drvNs) / 1000.0 / double(dedupCalls)) : 0.0),
        },
    };
}

static inline void WriteStatusFile(NSDictionary* dict)
{
    if (!dict) return;
    NSData* json = [NSJSONSerialization dataWithJSONObject:dict options:NSJSONWritingPrettyPrinted error:nil];
    if (!json) return;
    NSString* dir = NSTemporaryDirectory();
    NSString* target = [dir stringByAppendingPathComponent:@"ufr-native-render-opt.status.json"];
    NSString* tmp = [dir stringByAppendingPathComponent:@"ufr-native-render-opt.status.json.tmp"];
    if ([json writeToFile:tmp atomically:NO]) {
        rename(tmp.fileSystemRepresentation, target.fileSystemRepresentation);
    }
}

} // namespace UFRNativeRenderOpt
