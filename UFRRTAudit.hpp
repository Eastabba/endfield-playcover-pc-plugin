// Opt-in real-time Metal GPU & Ray Tracing profiler (UFR_RT_AUDIT=1 lightweight / 2 detailed).
// Measures:
// - BLAS/TLAS build/refit/compact geometry & unique AS counts
// - Direct AS binds + indirect useResource: (single vs batched useResources:count:) CPU call shape
// - Non-overlapping CB GPU wall-clock (GPUStartTime/GPUEndTime)
// - Pass-level hardware GPU timestamps via public MTLCounterSampleBuffer (MTLCommonCounterSetTimestamp,
//   Stage Boundary sampling with zero GPU barriers, non-blocking ring buffer + async resolve)
#pragma once
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace UFRRTAudit {

static constexpr int kRingSize = 32;
static constexpr NSUInteger kSlotsPerBuffer = 256; // up to 128 encoders per CB

static void ReleaseRingSlot(int slot);

} // namespace UFRRTAudit

@interface UFRRTAuditRingGuard : NSObject {
@public
    std::atomic<int> _slot;
}
- (instancetype)initWithSlot:(int)slot;
- (int)takeSlot;
@end

@implementation UFRRTAuditRingGuard
- (instancetype)initWithSlot:(int)slot
{
    if ((self = [super init])) {
        _slot.store(slot, std::memory_order_release);
    }
    return self;
}
- (int)takeSlot
{
    return _slot.exchange(-1, std::memory_order_acq_rel);
}
- (void)dealloc
{
    const int s = _slot.exchange(-1, std::memory_order_acq_rel);
    if (s >= 0) UFRRTAudit::ReleaseRingSlot(s);
}
@end

namespace UFRRTAudit {

static char g_cbRingGuardKey;

struct Interval {
    double start = 0;
    double end = 0;
};

static inline double MergedIntervalMs(std::vector<Interval> intervals)
{
    if (intervals.empty()) return 0.0;
    std::sort(intervals.begin(), intervals.end(),
              [](const Interval& a, const Interval& b) { return a.start < b.start; });
    double total = 0.0;
    double curStart = intervals[0].start;
    double curEnd = intervals[0].end;
    for (size_t i = 1; i < intervals.size(); ++i) {
        if (intervals[i].start <= curEnd) {
            if (intervals[i].end > curEnd) curEnd = intervals[i].end;
        } else {
            total += (curEnd - curStart);
            curStart = intervals[i].start;
            curEnd = intervals[i].end;
        }
    }
    total += (curEnd - curStart);
    return total * 1000.0;
}

struct BucketStats {
    uint64_t count = 0;
    double sumMs = 0.0;
    double maxMs = 0.0;
    std::vector<double> durationsMs;
    std::vector<Interval> intervals;

    void add(double start, double end) {
        const double ms = (end - start) * 1000.0;
        ++count;
        sumMs += ms;
        if (ms > maxMs) maxMs = ms;
        if (durationsMs.size() < 4096) durationsMs.push_back(ms);
        if (intervals.size() < 16384) intervals.push_back({start, end});
    }
    void clear() {
        count = 0;
        sumMs = 0.0;
        maxMs = 0.0;
        durationsMs.clear();
        intervals.clear();
    }
    NSDictionary* toDictionary(double windowSec, uint64_t perMainFrameDenom = 0) const {
        double p50 = 0.0, p95 = 0.0, p99 = 0.0;
        if (!durationsMs.empty()) {
            std::vector<double> sorted = durationsMs;
            std::sort(sorted.begin(), sorted.end());
            p50 = sorted[sorted.size() / 2];
            p95 = sorted[std::min(sorted.size() - 1, (sorted.size() * 95) / 100)];
            p99 = sorted[std::min(sorted.size() - 1, (sorted.size() * 99) / 100)];
        }
        const double mergedMs = MergedIntervalMs(intervals);
        NSMutableDictionary* d = [@{
            @"count": @(count),
            @"sumGpuMs": @(sumMs),
            @"mergedGpuMs": @(mergedMs),
            @"meanMs": @(count ? sumMs / double(count) : 0.0),
            @"p50Ms": @(p50),
            @"p95Ms": @(p95),
            @"p99Ms": @(p99),
            @"maxMs": @(maxMs),
            @"mergedMsPerSec": @(windowSec > 0.05 ? mergedMs / windowSec : 0.0)
        } mutableCopy];
        if (perMainFrameDenom > 0) {
            d[@"perSampledMainFrameMs"] = @(sumMs / double(perMainFrameDenom));
        }
        return d;
    }
};

struct PassRecord {
    uint32_t encoderId = 0;
    int kind = 0; // 0=AS, 1=Compute, 2=Render, 3=Blit
    int16_t startSlot = -1;
    int16_t endSlot = -1;
    // AS metadata
    uint32_t blasBuilds = 0;
    uint32_t tlasBuilds = 0;
    uint32_t blasRefits = 0;
    uint32_t tlasRefits = 0;
    uint32_t asCompacts = 0;
    // Compute / RT metadata
    uint32_t computeASBinds = 0;
    uint32_t renderASBinds = 0;
    uint32_t useResourceSingleCalls = 0;
    uint32_t useResourcesBatchCalls = 0;
    uint32_t useResourcesASItems = 0;
    uint32_t computeDispatches = 0;
    uint32_t maxGridW = 0, maxGridH = 0, maxGridD = 0;
    std::string pipelineLabel;
    std::string encoderLabel;
    std::string debugGroup;
    // Render metadata
    uint32_t renderColorW = 0, renderColorH = 0;
    uint32_t renderColorFormat = 0;
    uint32_t renderDraws = 0;
    uint8_t renderColorCount = 0;
    bool renderHasDepth = false;

    bool hasASConsume() const {
        return (computeASBinds + renderASBinds + useResourcesASItems) > 0;
    }
};

struct ComputePassAggregate {
    BucketStats timing;
    uint64_t dispatches = 0;
    uint64_t useResourceSingleCalls = 0;
    uint64_t useResourcesBatchCalls = 0;
    uint64_t useResourcesASItems = 0;
    bool isRTConsumer = false;
    std::string key;
};

struct RenderBucketAggregate {
    BucketStats timing;
    uint64_t draws = 0;
    std::string key;
};

struct BlitPassAggregate {
    BucketStats timing;
    std::string key;
};

struct CBState {
    uint64_t cbId = 0;
    int ringSlot = -1;
    uint16_t nextCounterSlot = 0;
    bool sampleCounters = false;
    uint32_t asEncoders = 0;
    uint32_t blasBuilds = 0;
    uint32_t tlasBuilds = 0;
    uint32_t blasRefits = 0;
    uint32_t tlasRefits = 0;
    uint32_t asCopies = 0;
    uint32_t asCompacts = 0;
    uint32_t renderEncoders = 0;
    uint32_t computeEncoders = 0;
    uint32_t blitEncoders = 0;
    uint32_t computeASBinds = 0;
    uint32_t renderASBinds = 0;
    uint32_t useResourceAS = 0;
    std::vector<PassRecord> passes;

    bool hasASWork() const {
        return (blasBuilds + tlasBuilds + blasRefits + tlasRefits + asCopies + asCompacts) > 0;
    }
    bool hasASConsume() const {
        return (computeASBinds + renderASBinds + useResourceAS) > 0;
    }
};

struct RingEntry {
    id<MTLCounterSampleBuffer> buffer = nil;
    bool inUse = false;
};

struct CounterCaps {
    bool probed = false;
    bool supported = false;
    bool atStageBoundary = false;
    bool atDrawBoundary = false;
    bool atDispatchBoundary = false;
    bool atBlitBoundary = false;
    double calibrationRatio = 1.0;
};

struct WindowCounters {
    double startedSec = 0.0;
    uint64_t blasBuilds = 0, tlasBuilds = 0;
    uint64_t blasRefits = 0, tlasRefits = 0;
    uint64_t asCopies = 0, asCompacts = 0;
    uint64_t blasBuildTriangles = 0, blasRefitTriangles = 0;
    uint64_t tlasBuildInstances = 0, tlasRefitInstances = 0;
    uint64_t tlasInstancedASCountSum = 0;
    uint64_t usageRefit = 0, usageFastBuild = 0, usageExtendedLimits = 0;
    uint64_t asBuiltBytes = 0, asRefittedBytes = 0;
    uint64_t computeASBinds = 0, vertexASBinds = 0, fragmentASBinds = 0, tileASBinds = 0, argumentASBinds = 0;
    uint64_t computeASUseResource = 0, renderASUseResource = 0;
    uint64_t computeUseResourceSingleCalls = 0, computeUseResourcesBatchCalls = 0;
    uint64_t renderUseResourceSingleCalls = 0, renderUseResourcesBatchCalls = 0;
    std::unordered_set<uintptr_t> uniqueBuilt;
    std::unordered_set<uintptr_t> uniqueRefitted;
    std::unordered_set<uintptr_t> uniqueConsumed;
    BucketStats asOnlyCB;
    BucketStats asMixedCB;
    BucketStats rtConsumeOnlyCB;
    BucketStats otherCB;

    // Pass-level hardware timestamp stats (Stage Boundary, zero GPU barriers)
    uint64_t sampledCBs = 0;
    uint64_t sampledMainASCBs = 0;
    uint64_t ringExhaustedDrops = 0;
    uint64_t resolvedPasses = 0;
    uint64_t invalidTimestampPasses = 0;
    double sampledCBWallClockGpuMs = 0.0;
    double sampledMainASCBWallClockGpuMs = 0.0;
    BucketStats passAS;
    BucketStats passASWithTLAS;
    BucketStats passASBLASOnly;
    BucketStats passRTCompute;
    BucketStats passOtherCompute;
    BucketStats passRender;
    BucketStats passBlit;
    std::vector<Interval> sampledMainASPassIntervals;
    std::vector<Interval> allSampledPassIntervals;
    std::unordered_map<std::string, ComputePassAggregate> computeGroups;
    std::unordered_map<std::string, RenderBucketAggregate> renderGroups;
    std::unordered_map<std::string, BlitPassAggregate> blitGroups;

    void reset(double nowSec) {
        startedSec = nowSec;
        blasBuilds = tlasBuilds = blasRefits = tlasRefits = asCopies = asCompacts = 0;
        blasBuildTriangles = blasRefitTriangles = tlasBuildInstances = tlasRefitInstances = 0;
        tlasInstancedASCountSum = 0;
        usageRefit = usageFastBuild = usageExtendedLimits = 0;
        asBuiltBytes = asRefittedBytes = 0;
        computeASBinds = vertexASBinds = fragmentASBinds = tileASBinds = argumentASBinds = 0;
        computeASUseResource = renderASUseResource = 0;
        computeUseResourceSingleCalls = computeUseResourcesBatchCalls = 0;
        renderUseResourceSingleCalls = renderUseResourcesBatchCalls = 0;
        uniqueBuilt.clear();
        uniqueRefitted.clear();
        uniqueConsumed.clear();
        asOnlyCB.clear();
        asMixedCB.clear();
        rtConsumeOnlyCB.clear();
        otherCB.clear();
        sampledCBs = sampledMainASCBs = ringExhaustedDrops = 0;
        resolvedPasses = invalidTimestampPasses = 0;
        sampledCBWallClockGpuMs = sampledMainASCBWallClockGpuMs = 0.0;
        passAS.clear();
        passASWithTLAS.clear();
        passASBLASOnly.clear();
        passRTCompute.clear();
        passOtherCompute.clear();
        passRender.clear();
        passBlit.clear();
        sampledMainASPassIntervals.clear();
        allSampledPassIntervals.clear();
        computeGroups.clear();
        renderGroups.clear();
        blitGroups.clear();
    }
};

struct Runtime {
    std::atomic<int> mode{0}; // 0=off, 1=lightweight, 2=detailed
    std::atomic<uint32_t> stride{4};
    std::atomic<uint64_t> nextCBId{1};
    std::atomic<uint32_t> nextEncoderId{1};
    std::mutex mutex;
    CounterCaps caps;
    RingEntry ring[kRingSize];
    std::unordered_map<uintptr_t, CBState> activeCBs;
    std::unordered_map<uintptr_t, std::pair<uintptr_t, uint32_t>> encoderToCBAndIdx;
    std::unordered_map<uintptr_t, std::string> computePipelineFunctions;
    WindowCounters window;
    uint64_t snapshots = 0;
};

static inline Runtime& State()
{
    static auto* s = new Runtime();
    return *s;
}

static inline int Mode()
{
    return State().mode.load(std::memory_order_acquire);
}

static inline bool Enabled()
{
    return Mode() > 0;
}

static inline void ReleaseRingSlot(int slot)
{
    if (slot < 0 || slot >= kRingSize) return;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.ring[slot].inUse = false;
}

static inline void EnsureCounterPoolLocked(Runtime& st, id<MTLDevice> device)
{
    if (st.caps.probed || !device) return;
    st.caps.probed = true;
    st.caps.atStageBoundary = [device supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary];
    st.caps.atDrawBoundary = [device supportsCounterSampling:MTLCounterSamplingPointAtDrawBoundary];
    st.caps.atDispatchBoundary = [device supportsCounterSampling:MTLCounterSamplingPointAtDispatchBoundary];
    st.caps.atBlitBoundary = [device supportsCounterSampling:MTLCounterSamplingPointAtBlitBoundary];
    if (!st.caps.atStageBoundary) return;

    id<MTLCounterSet> tsSet = nil;
    for (id<MTLCounterSet> cs in device.counterSets) {
        if ([cs.name isEqualToString:MTLCommonCounterSetTimestamp]) {
            tsSet = cs;
            break;
        }
    }
    if (!tsSet) return;

    // Sample GPU/CPU timestamps once for domain ratio verification.
    if ([device respondsToSelector:@selector(sampleTimestamps:gpuTimestamp:)]) {
        MTLTimestamp cpu0 = 0, gpu0 = 0, cpu1 = 0, gpu1 = 0;
        [device sampleTimestamps:&cpu0 gpuTimestamp:&gpu0];
        usleep(1000);
        [device sampleTimestamps:&cpu1 gpuTimestamp:&gpu1];
        if (gpu1 > gpu0 && cpu1 > cpu0) {
            const double ratio = double(cpu1 - cpu0) / double(gpu1 - gpu0);
            if (std::isfinite(ratio) && ratio > 0.01 && ratio < 100.0)
                st.caps.calibrationRatio = ratio;
        }
    }

    MTLCounterSampleBufferDescriptor* desc = [MTLCounterSampleBufferDescriptor new];
    desc.counterSet = tsSet;
    desc.storageMode = MTLStorageModeShared;
    desc.sampleCount = kSlotsPerBuffer;
    int created = 0;
    for (int i = 0; i < kRingSize; ++i) {
        NSError* err = nil;
        id<MTLCounterSampleBuffer> buf = [device newCounterSampleBufferWithDescriptor:desc error:&err];
        if (!buf) break;
        st.ring[i].buffer = buf;
        st.ring[i].inUse = false;
        ++created;
    }
    st.caps.supported = (created > 0);
}

static inline void Configure(int mode, double nowSec = 0.0, uint32_t strideOverride = 0)
{
    auto& st = State();
    const int clamped = (mode < 0) ? 0 : (mode > 2 ? 2 : mode);
    const uint32_t strideVal = strideOverride > 0 ? strideOverride : (clamped == 2 ? 1u : 4u);
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        st.activeCBs.clear();
        st.encoderToCBAndIdx.clear();
        st.window.reset(nowSec);
        st.snapshots = 0;
    }
    st.stride.store(strideVal, std::memory_order_release);
    st.mode.store(clamped, std::memory_order_release);
}

// Backward-compatible overload
static inline void Configure(bool enabled, double nowSec = 0.0)
{
    Configure(enabled ? 2 : 0, nowSec, enabled ? 1u : 4u);
}

static inline CBState& EnsureCBStateLocked(Runtime& st, id cb)
{
    if (st.activeCBs.size() > 4096) st.activeCBs.clear();
    const uintptr_t cbKey = reinterpret_cast<uintptr_t>(cb);
    auto it = st.activeCBs.find(cbKey);
    if (it != st.activeCBs.end()) return it->second;

    CBState state;
    state.cbId = st.nextCBId.fetch_add(1, std::memory_order_relaxed);
    const uint32_t stride = std::max<uint32_t>(1, st.stride.load(std::memory_order_relaxed));
    const bool wantsSample = ((state.cbId % stride) == 0);
    if (wantsSample && [cb respondsToSelector:@selector(device)] && [cb respondsToSelector:@selector(commit)]) {
        id<MTLDevice> dev = [(id<MTLCommandBuffer>)cb device];
        EnsureCounterPoolLocked(st, dev);
        if (st.caps.supported) {
            int found = -1;
            for (int i = 0; i < kRingSize; ++i) {
                if (st.ring[i].buffer && !st.ring[i].inUse) {
                    st.ring[i].inUse = true;
                    found = i;
                    break;
                }
            }
            if (found >= 0) {
                state.ringSlot = found;
                state.sampleCounters = true;
                UFRRTAuditRingGuard* guard = [[UFRRTAuditRingGuard alloc] initWithSlot:found];
                objc_setAssociatedObject(cb, &g_cbRingGuardKey, guard, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            } else {
                ++st.window.ringExhaustedDrops;
            }
        }
    }
    auto res = st.activeCBs.emplace(cbKey, std::move(state));
    return res.first->second;
}

struct PendingPassSlot {
    id<MTLCounterSampleBuffer> sampleBuffer = nil;
    int16_t startSlot = -1;
    int16_t endSlot = -1;
};

static inline PendingPassSlot ReservePassSampleSlots(id cb)
{
    PendingPassSlot out;
    if (!Enabled() || !cb) return out;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    auto& rec = EnsureCBStateLocked(st, cb);
    if (!rec.sampleCounters || rec.ringSlot < 0) return out;
    if (rec.nextCounterSlot + 2 > kSlotsPerBuffer) return out;
    out.sampleBuffer = st.ring[rec.ringSlot].buffer;
    out.startSlot = static_cast<int16_t>(rec.nextCounterSlot);
    out.endSlot = static_cast<int16_t>(rec.nextCounterSlot + 1);
    rec.nextCounterSlot += 2;
    return out;
}

// Descriptor helpers: attach Stage Boundary counter sampling without modifying caller's descriptor
// and without overwriting any existing sampleBuffer attachment.
static inline id PrepareASPassDescriptor(id cb, id baseDescObj, PendingPassSlot& outSlot)
{
    outSlot = {};
    if (!Enabled() || !cb) return baseDescObj;
    if (@available(macOS 13.0, iOS 16.0, macCatalyst 16.0, *)) {
        MTLAccelerationStructurePassDescriptor* baseDesc = (MTLAccelerationStructurePassDescriptor*)baseDescObj;
        if (baseDesc && baseDesc.sampleBufferAttachments[0].sampleBuffer != nil) return baseDescObj;
        outSlot = ReservePassSampleSlots(cb);
        if (!outSlot.sampleBuffer) return baseDescObj;
        MTLAccelerationStructurePassDescriptor* desc = baseDesc
            ? [baseDesc copy] : [MTLAccelerationStructurePassDescriptor accelerationStructurePassDescriptor];
        desc.sampleBufferAttachments[0].sampleBuffer = outSlot.sampleBuffer;
        desc.sampleBufferAttachments[0].startOfEncoderSampleIndex = static_cast<NSUInteger>(outSlot.startSlot);
        desc.sampleBufferAttachments[0].endOfEncoderSampleIndex = static_cast<NSUInteger>(outSlot.endSlot);
        return desc;
    }
    return baseDescObj;
}

static inline MTLComputePassDescriptor* PrepareComputePassDescriptor(
    id cb, MTLComputePassDescriptor* baseDesc, MTLDispatchType dispatchType, PendingPassSlot& outSlot)
{
    outSlot = {};
    if (!Enabled() || !cb) return baseDesc;
    if (baseDesc && baseDesc.sampleBufferAttachments[0].sampleBuffer != nil) return baseDesc;
    outSlot = ReservePassSampleSlots(cb);
    if (!outSlot.sampleBuffer) return baseDesc;
    MTLComputePassDescriptor* desc = baseDesc
        ? [baseDesc copy] : [MTLComputePassDescriptor computePassDescriptor];
    if (!baseDesc) desc.dispatchType = dispatchType;
    desc.sampleBufferAttachments[0].sampleBuffer = outSlot.sampleBuffer;
    desc.sampleBufferAttachments[0].startOfEncoderSampleIndex = static_cast<NSUInteger>(outSlot.startSlot);
    desc.sampleBufferAttachments[0].endOfEncoderSampleIndex = static_cast<NSUInteger>(outSlot.endSlot);
    return desc;
}

static inline MTLBlitPassDescriptor* PrepareBlitPassDescriptor(
    id cb, MTLBlitPassDescriptor* baseDesc, PendingPassSlot& outSlot)
{
    outSlot = {};
    if (!Enabled() || !cb) return baseDesc;
    if (baseDesc && baseDesc.sampleBufferAttachments[0].sampleBuffer != nil) return baseDesc;
    outSlot = ReservePassSampleSlots(cb);
    if (!outSlot.sampleBuffer) return baseDesc;
    MTLBlitPassDescriptor* desc = baseDesc
        ? [baseDesc copy] : [MTLBlitPassDescriptor blitPassDescriptor];
    desc.sampleBufferAttachments[0].sampleBuffer = outSlot.sampleBuffer;
    desc.sampleBufferAttachments[0].startOfEncoderSampleIndex = static_cast<NSUInteger>(outSlot.startSlot);
    desc.sampleBufferAttachments[0].endOfEncoderSampleIndex = static_cast<NSUInteger>(outSlot.endSlot);
    return desc;
}

static inline MTLRenderPassDescriptor* PrepareRenderPassDescriptor(
    id cb, MTLRenderPassDescriptor* baseDesc, PendingPassSlot& outSlot)
{
    outSlot = {};
    if (!Enabled() || !cb || !baseDesc) return baseDesc;
    if (baseDesc.sampleBufferAttachments[0].sampleBuffer != nil) return baseDesc;
    outSlot = ReservePassSampleSlots(cb);
    if (!outSlot.sampleBuffer) return baseDesc;
    MTLRenderPassDescriptor* desc = [baseDesc copy];
    desc.sampleBufferAttachments[0].sampleBuffer = outSlot.sampleBuffer;
    desc.sampleBufferAttachments[0].startOfVertexSampleIndex = static_cast<NSUInteger>(outSlot.startSlot);
    desc.sampleBufferAttachments[0].endOfVertexSampleIndex = MTLCounterDontSample;
    desc.sampleBufferAttachments[0].startOfFragmentSampleIndex = MTLCounterDontSample;
    desc.sampleBufferAttachments[0].endOfFragmentSampleIndex = static_cast<NSUInteger>(outSlot.endSlot);
    return desc;
}

static inline void NoteEncoderCreated(id cb, id encoder, int kind,
                                      PendingPassSlot slot = {},
                                      MTLRenderPassDescriptor* renderDesc = nil)
{
    // kind: 0=AS, 1=Compute, 2=Render, 3=Blit
    if (!Enabled() || !cb || !encoder) return;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (st.encoderToCBAndIdx.size() > 8192) st.encoderToCBAndIdx.clear();
    const uintptr_t cbKey = reinterpret_cast<uintptr_t>(cb);
    const uintptr_t encKey = reinterpret_cast<uintptr_t>(encoder);
    auto& rec = EnsureCBStateLocked(st, cb);
    if (kind == 0) ++rec.asEncoders;
    else if (kind == 1) ++rec.computeEncoders;
    else if (kind == 2) ++rec.renderEncoders;
    else if (kind == 3) ++rec.blitEncoders;

    PassRecord pass;
    pass.encoderId = st.nextEncoderId.fetch_add(1, std::memory_order_relaxed);
    pass.kind = kind;
    pass.startSlot = slot.startSlot;
    pass.endSlot = slot.endSlot;
    if ([encoder respondsToSelector:@selector(label)]) {
        NSString* lbl = [(id<MTLCommandEncoder>)encoder label];
        if (lbl.length > 0) {
            pass.encoderLabel = lbl.UTF8String;
            if (pass.encoderLabel.size() > 64) pass.encoderLabel.resize(64);
        }
    }
    if (kind == 2 && renderDesc) {
        for (NSUInteger i = 0; i < 8; ++i) {
            id<MTLTexture> tex = renderDesc.colorAttachments[i].texture;
            if (!tex) continue;
            if (pass.renderColorFormat == 0) pass.renderColorFormat = static_cast<uint32_t>(tex.pixelFormat);
            ++pass.renderColorCount;
            if (tex.width > pass.renderColorW) pass.renderColorW = static_cast<uint32_t>(tex.width);
            if (tex.height > pass.renderColorH) pass.renderColorH = static_cast<uint32_t>(tex.height);
        }
        if (renderDesc.depthAttachment.texture) {
            pass.renderHasDepth = true;
            if (pass.renderColorW == 0) {
                pass.renderColorW = static_cast<uint32_t>(renderDesc.depthAttachment.texture.width);
                pass.renderColorH = static_cast<uint32_t>(renderDesc.depthAttachment.texture.height);
            }
        }
    }
    const uint32_t passIdx = static_cast<uint32_t>(rec.passes.size());
    rec.passes.push_back(std::move(pass));
    st.encoderToCBAndIdx[encKey] = {cbKey, passIdx};
}

static inline PassRecord* FindPassLocked(Runtime& st, id encoder, CBState*& outCB)
{
    outCB = nullptr;
    if (!encoder) return nullptr;
    auto it = st.encoderToCBAndIdx.find(reinterpret_cast<uintptr_t>(encoder));
    if (it == st.encoderToCBAndIdx.end()) return nullptr;
    auto cbIt = st.activeCBs.find(it->second.first);
    if (cbIt == st.activeCBs.end()) return nullptr;
    outCB = &cbIt->second;
    if (it->second.second < cbIt->second.passes.size())
        return &cbIt->second.passes[it->second.second];
    return nullptr;
}

static inline void InspectDescriptor(id descriptor, bool& outIsTLAS, uint64_t& outWorkUnits,
                                     uint64_t& outInstancedASCount, uint64_t& outUsage)
{
    outIsTLAS = false;
    outWorkUnits = 0;
    outInstancedASCount = 0;
    outUsage = 0;
    if (!descriptor) return;
    if ([descriptor isKindOfClass:[MTLAccelerationStructureDescriptor class]]) {
        outUsage = static_cast<uint64_t>(((MTLAccelerationStructureDescriptor*)descriptor).usage);
    }
    if ([descriptor isKindOfClass:[MTLInstanceAccelerationStructureDescriptor class]]) {
        outIsTLAS = true;
        auto* inst = (MTLInstanceAccelerationStructureDescriptor*)descriptor;
        outWorkUnits = static_cast<uint64_t>(inst.instanceCount);
        outInstancedASCount = static_cast<uint64_t>(inst.instancedAccelerationStructures.count);
    } else if ([descriptor isKindOfClass:[MTLPrimitiveAccelerationStructureDescriptor class]]) {
        auto* prim = (MTLPrimitiveAccelerationStructureDescriptor*)descriptor;
        for (MTLAccelerationStructureGeometryDescriptor* geom in prim.geometryDescriptors) {
            if ([geom isKindOfClass:[MTLAccelerationStructureTriangleGeometryDescriptor class]]) {
                outWorkUnits += static_cast<uint64_t>(((MTLAccelerationStructureTriangleGeometryDescriptor*)geom).triangleCount);
            } else if ([geom isKindOfClass:[MTLAccelerationStructureBoundingBoxGeometryDescriptor class]]) {
                outWorkUnits += static_cast<uint64_t>(((MTLAccelerationStructureBoundingBoxGeometryDescriptor*)geom).boundingBoxCount);
            }
        }
    }
}

static inline void NoteASBuild(id encoder, id accelStruct, id descriptor)
{
    if (!Enabled()) return;
    bool isTLAS = false;
    uint64_t workUnits = 0, instASCount = 0, usage = 0;
    InspectDescriptor(descriptor, isTLAS, workUnits, instASCount, usage);
    uint64_t bytes = 0;
    if (accelStruct && [accelStruct respondsToSelector:@selector(size)])
        bytes = static_cast<uint64_t>([(id<MTLAccelerationStructure>)accelStruct size]);

    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    auto& w = st.window;
    if (isTLAS) {
        ++w.tlasBuilds;
        w.tlasBuildInstances += workUnits;
        w.tlasInstancedASCountSum += instASCount;
    } else {
        ++w.blasBuilds;
        w.blasBuildTriangles += workUnits;
    }
    if (usage & MTLAccelerationStructureUsageRefit) ++w.usageRefit;
    if (usage & MTLAccelerationStructureUsagePreferFastBuild) ++w.usageFastBuild;
    if (@available(macOS 13.0, iOS 16.0, *)) {
        if (usage & MTLAccelerationStructureUsageExtendedLimits) ++w.usageExtendedLimits;
    }
    w.asBuiltBytes += bytes;
    if (accelStruct && w.uniqueBuilt.size() < 65536)
        w.uniqueBuilt.insert(reinterpret_cast<uintptr_t>(accelStruct));

    CBState* cb = nullptr;
    PassRecord* pass = FindPassLocked(st, encoder, cb);
    if (cb) {
        if (isTLAS) ++cb->tlasBuilds;
        else ++cb->blasBuilds;
    }
    if (pass) {
        if (isTLAS) ++pass->tlasBuilds;
        else ++pass->blasBuilds;
    }
}

static inline void NoteASRefit(id encoder, id sourceAS, id descriptor, id destAS)
{
    if (!Enabled()) return;
    bool isTLAS = false;
    uint64_t workUnits = 0, instASCount = 0, usage = 0;
    InspectDescriptor(descriptor, isTLAS, workUnits, instASCount, usage);
    id targetAS = destAS ?: sourceAS;
    uint64_t bytes = 0;
    if (targetAS && [targetAS respondsToSelector:@selector(size)])
        bytes = static_cast<uint64_t>([(id<MTLAccelerationStructure>)targetAS size]);

    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    auto& w = st.window;
    if (isTLAS) {
        ++w.tlasRefits;
        w.tlasRefitInstances += workUnits;
        w.tlasInstancedASCountSum += instASCount;
    } else {
        ++w.blasRefits;
        w.blasRefitTriangles += workUnits;
    }
    w.asRefittedBytes += bytes;
    if (targetAS && w.uniqueRefitted.size() < 65536)
        w.uniqueRefitted.insert(reinterpret_cast<uintptr_t>(targetAS));

    CBState* cb = nullptr;
    PassRecord* pass = FindPassLocked(st, encoder, cb);
    if (cb) {
        if (isTLAS) ++cb->tlasRefits;
        else ++cb->blasRefits;
    }
    if (pass) {
        if (isTLAS) ++pass->tlasRefits;
        else ++pass->blasRefits;
    }
}

static inline void NoteASCopy(id encoder, bool compact)
{
    if (!Enabled()) return;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (compact) ++st.window.asCompacts;
    else ++st.window.asCopies;
    CBState* cb = nullptr;
    PassRecord* pass = FindPassLocked(st, encoder, cb);
    if (cb) {
        if (compact) ++cb->asCompacts;
        else ++cb->asCopies;
    }
    if (pass && compact) ++pass->asCompacts;
}

static inline void NoteASBind(id encoder, id accelStruct, int stage)
{
    // stage: 0=compute, 1=vertex, 2=fragment, 3=tile, 4=argument
    if (!Enabled()) return;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    auto& w = st.window;
    if (stage == 0) ++w.computeASBinds;
    else if (stage == 1) ++w.vertexASBinds;
    else if (stage == 2) ++w.fragmentASBinds;
    else if (stage == 3) ++w.tileASBinds;
    else if (stage == 4) ++w.argumentASBinds;
    if (accelStruct && w.uniqueConsumed.size() < 65536)
        w.uniqueConsumed.insert(reinterpret_cast<uintptr_t>(accelStruct));

    CBState* cb = nullptr;
    PassRecord* pass = FindPassLocked(st, encoder, cb);
    if (cb) {
        if (stage == 0) ++cb->computeASBinds;
        else if (stage >= 1 && stage <= 3) ++cb->renderASBinds;
    }
    if (pass) {
        if (stage == 0) ++pass->computeASBinds;
        else if (stage >= 1 && stage <= 3) ++pass->renderASBinds;
    }
}

static inline void NoteUseResource(id encoder, id resource, bool isCompute)
{
    if (!Enabled() || !resource) return;
    if (![resource conformsToProtocol:@protocol(MTLAccelerationStructure)]) return;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (isCompute) {
        ++st.window.computeASUseResource;
        ++st.window.computeUseResourceSingleCalls;
    } else {
        ++st.window.renderASUseResource;
        ++st.window.renderUseResourceSingleCalls;
    }
    if (st.window.uniqueConsumed.size() < 65536)
        st.window.uniqueConsumed.insert(reinterpret_cast<uintptr_t>(resource));
    CBState* cb = nullptr;
    PassRecord* pass = FindPassLocked(st, encoder, cb);
    if (cb) ++cb->useResourceAS;
    if (pass) {
        ++pass->useResourceSingleCalls;
        ++pass->useResourcesASItems;
    }
}

static inline void NoteUseResources(id encoder, const id __unsafe_unretained* resources, NSUInteger count, bool isCompute)
{
    if (!Enabled() || !resources || count == 0) return;
    // Fast scan outside the lock so non-AS batches take zero mutex contention.
    uint64_t asCount = 0;
    uintptr_t firstSampled[16];
    size_t sampledN = 0;
    for (NSUInteger i = 0; i < count; ++i) {
        id r = resources[i];
        if (r && [r conformsToProtocol:@protocol(MTLAccelerationStructure)]) {
            ++asCount;
            if (sampledN < 16) firstSampled[sampledN++] = reinterpret_cast<uintptr_t>(r);
        }
    }
    if (asCount == 0) return;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (isCompute) {
        st.window.computeASUseResource += asCount;
        ++st.window.computeUseResourcesBatchCalls;
    } else {
        st.window.renderASUseResource += asCount;
        ++st.window.renderUseResourcesBatchCalls;
    }
    if (st.window.uniqueConsumed.size() < 65536) {
        for (NSUInteger i = 0; i < count && st.window.uniqueConsumed.size() < 65536; ++i) {
            id r = resources[i];
            if (r && [r conformsToProtocol:@protocol(MTLAccelerationStructure)])
                st.window.uniqueConsumed.insert(reinterpret_cast<uintptr_t>(r));
        }
    }
    CBState* cb = nullptr;
    PassRecord* pass = FindPassLocked(st, encoder, cb);
    if (cb) cb->useResourceAS += static_cast<uint32_t>(asCount);
    if (pass) {
        ++pass->useResourcesBatchCalls;
        pass->useResourcesASItems += static_cast<uint32_t>(asCount);
    }
    (void)firstSampled;
}

static inline void NoteComputePipelineCreated(id pipeline, id funcOrDesc)
{
    if (!Enabled() || !pipeline || !funcOrDesc) return;
    id functionObj = funcOrDesc;
    if ([funcOrDesc respondsToSelector:@selector(computeFunction)]) {
        functionObj = [(MTLComputePipelineDescriptor*)funcOrDesc computeFunction];
    }
    if (!functionObj || ![functionObj respondsToSelector:@selector(name)]) return;
    NSString* fn = [(id<MTLFunction>)functionObj name];
    if (!fn.length) return;
    std::string s = fn.UTF8String;
    if (s.size() > 64) s.resize(64);
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (st.computePipelineFunctions.size() < 4096) {
        st.computePipelineFunctions[reinterpret_cast<uintptr_t>(pipeline)] = std::move(s);
    }
}

static inline void NoteDebugGroup(id encoder, NSString* group)
{
    if (!Enabled() || !encoder || !group.length) return;
    std::string g = group.UTF8String;
    if (g.size() > 64) g.resize(64);
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    CBState* cb = nullptr;
    PassRecord* pass = FindPassLocked(st, encoder, cb);
    if (pass && pass->debugGroup.empty()) pass->debugGroup = std::move(g);
}

static inline void NoteRenderDraw(id encoder)
{
    if (!Enabled() || !encoder) return;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    CBState* cb = nullptr;
    PassRecord* pass = FindPassLocked(st, encoder, cb);
    if (pass) ++pass->renderDraws;
}

static inline void NoteComputePipeline(id encoder, id pipeline)
{
    if (!Enabled() || !encoder || !pipeline) return;
    NSString* label = nil;
    if ([pipeline respondsToSelector:@selector(label)]) label = [(id<MTLComputePipelineState>)pipeline label];
    std::string name;
    if (label.length > 0) {
        name = label.UTF8String;
        if (name.size() > 64) name.resize(64);
    }
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (name.empty()) {
        auto fnIt = st.computePipelineFunctions.find(reinterpret_cast<uintptr_t>(pipeline));
        if (fnIt != st.computePipelineFunctions.end()) name = fnIt->second;
    }
    CBState* cb = nullptr;
    PassRecord* pass = FindPassLocked(st, encoder, cb);
    if (pass && !name.empty()) pass->pipelineLabel = std::move(name);
}

static inline void NoteComputeDispatch(id encoder, MTLSize grid, MTLSize tg, bool isThreadgroups)
{
    if (!Enabled() || !encoder) return;
    const uint64_t tw = isThreadgroups ? uint64_t(grid.width) * std::max<uint64_t>(1, tg.width) : uint64_t(grid.width);
    const uint64_t th = isThreadgroups ? uint64_t(grid.height) * std::max<uint64_t>(1, tg.height) : uint64_t(grid.height);
    const uint64_t td = isThreadgroups ? uint64_t(grid.depth) * std::max<uint64_t>(1, tg.depth) : uint64_t(grid.depth);
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    CBState* cb = nullptr;
    PassRecord* pass = FindPassLocked(st, encoder, cb);
    if (!pass) return;
    ++pass->computeDispatches;
    if (tw * std::max<uint64_t>(1, th) * std::max<uint64_t>(1, td) >=
        uint64_t(pass->maxGridW) * std::max<uint64_t>(1, pass->maxGridH) * std::max<uint64_t>(1, pass->maxGridD)) {
        pass->maxGridW = static_cast<uint32_t>(std::min<uint64_t>(tw, 65535));
        pass->maxGridH = static_cast<uint32_t>(std::min<uint64_t>(th, 65535));
        pass->maxGridD = static_cast<uint32_t>(std::min<uint64_t>(td, 65535));
    }
}

static inline const char* ShortPixelFormat(uint32_t fmt)
{
    switch (static_cast<MTLPixelFormat>(fmt)) {
        case MTLPixelFormatBGRA8Unorm: return "BGRA8";
        case MTLPixelFormatBGRA8Unorm_sRGB: return "BGRA8s";
        case MTLPixelFormatRGBA8Unorm: return "RGBA8";
        case MTLPixelFormatRGBA8Unorm_sRGB: return "RGBA8s";
        case MTLPixelFormatRGBA16Float: return "RGBA16F";
        case MTLPixelFormatRG11B10Float: return "RG11B10F";
        case MTLPixelFormatRGB10A2Unorm: return "RGB10A2";
        case MTLPixelFormatR16Float: return "R16F";
        case MTLPixelFormatRG16Float: return "RG16F";
        case MTLPixelFormatR32Float: return "R32F";
        case MTLPixelFormatRG32Float: return "RG32F";
        case MTLPixelFormatR8Unorm: return "R8";
        case MTLPixelFormatRG8Unorm: return "RG8";
        case MTLPixelFormatDepth32Float: return "D32F";
        case MTLPixelFormatDepth32Float_Stencil8: return "D32S8";
        default: return "F?";
    }
}

static inline std::string FormatComputePassKey(const PassRecord& p)
{
    char buf[224];
    const char* tag = p.hasASConsume() ? "RT" : "CMP";
    const char* lbl = !p.pipelineLabel.empty() ? p.pipelineLabel.c_str()
                    : (!p.debugGroup.empty() ? p.debugGroup.c_str()
                    : (!p.encoderLabel.empty() ? p.encoderLabel.c_str() : "unlabeled"));
    std::snprintf(buf, sizeof(buf), "%s|%s|%ux%ux%u", tag, lbl, p.maxGridW, p.maxGridH, p.maxGridD);
    return std::string(buf);
}

static inline std::string FormatRenderBucketKey(const PassRecord& p)
{
    char buf[224];
    const char* lbl = !p.debugGroup.empty() ? p.debugGroup.c_str()
                    : (!p.encoderLabel.empty() ? p.encoderLabel.c_str() : "");
    const char* fmt = p.renderColorCount > 0 ? ShortPixelFormat(p.renderColorFormat) : "noC";
    if (lbl[0] != '\0') {
        std::snprintf(buf, sizeof(buf), "%s|%ux%u(c%u:%s%s)", lbl, p.renderColorW, p.renderColorH,
                      (unsigned)p.renderColorCount, fmt, p.renderHasDepth ? "+D" : "");
    } else {
        std::snprintf(buf, sizeof(buf), "%ux%u(c%u:%s%s)", p.renderColorW, p.renderColorH,
                      (unsigned)p.renderColorCount, fmt, p.renderHasDepth ? "+D" : "");
    }
    return std::string(buf);
}

static inline std::string FormatBlitPassKey(const PassRecord& p)
{
    const char* lbl = !p.debugGroup.empty() ? p.debugGroup.c_str()
                    : (!p.encoderLabel.empty() ? p.encoderLabel.c_str() : "blit");
    return std::string(lbl);
}

static inline void NoteCommit(id cb)
{
    if (!Enabled() || !cb || ![cb respondsToSelector:@selector(addCompletedHandler:)]) return;
    CBState rec{};
    int claimedRingSlot = -1;
    id<MTLCounterSampleBuffer> sampleBuf = nil;
    double calRatio = 1.0;
    {
        auto& st = State();
        std::lock_guard<std::mutex> lock(st.mutex);
        const uintptr_t cbKey = reinterpret_cast<uintptr_t>(cb);
        auto it = st.activeCBs.find(cbKey);
        if (it != st.activeCBs.end()) {
            rec = std::move(it->second);
            st.activeCBs.erase(it);
        }
        if (st.encoderToCBAndIdx.size() > 1024) {
            for (auto eit = st.encoderToCBAndIdx.begin(); eit != st.encoderToCBAndIdx.end(); ) {
                if (eit->second.first == cbKey) eit = st.encoderToCBAndIdx.erase(eit);
                else ++eit;
            }
        }
        UFRRTAuditRingGuard* guard = objc_getAssociatedObject(cb, &g_cbRingGuardKey);
        if (guard) {
            claimedRingSlot = [guard takeSlot];
            objc_setAssociatedObject(cb, &g_cbRingGuardKey, nil, OBJC_ASSOCIATION_ASSIGN);
        }
        if (claimedRingSlot >= 0 && claimedRingSlot < kRingSize) {
            sampleBuf = st.ring[claimedRingSlot].buffer;
        }
        calRatio = st.caps.calibrationRatio;
    }

    auto statePtr = std::make_shared<CBState>(std::move(rec));
    [(id<MTLCommandBuffer>)cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
        const auto& c = *statePtr;
        const bool enabledNow = Enabled();
        NSData* resolved = nil;
        if (enabledNow && sampleBuf && c.nextCounterSlot > 0) {
            resolved = [sampleBuf resolveCounterRange:NSMakeRange(0, c.nextCounterSlot)];
        }
        const double start = done.GPUStartTime;
        const double end = done.GPUEndTime;
        const bool validCB = std::isfinite(start) && std::isfinite(end) && end > start && (end - start) <= 5.0;

        auto& st = State();
        std::lock_guard<std::mutex> lock(st.mutex);
        if (claimedRingSlot >= 0 && claimedRingSlot < kRingSize) {
            st.ring[claimedRingSlot].inUse = false;
        }
        if (!enabledNow) return;
        auto& w = st.window;
        if (validCB) {
            if (c.hasASWork()) {
                if (c.renderEncoders == 0 && c.computeEncoders == 0) w.asOnlyCB.add(start, end);
                else w.asMixedCB.add(start, end);
            } else if (c.hasASConsume()) {
                w.rtConsumeOnlyCB.add(start, end);
            } else {
                w.otherCB.add(start, end);
            }
        }

        if (resolved && resolved.length >= c.nextCounterSlot * sizeof(MTLCounterResultTimestamp)) {
            const auto* ts = reinterpret_cast<const MTLCounterResultTimestamp*>(resolved.bytes);
            ++w.sampledCBs;
            const bool isMainAS = c.hasASWork() && (c.tlasBuilds > 0 || c.blasRefits > 0 || c.blasBuilds > 0);
            if (isMainAS) ++w.sampledMainASCBs;
            if (validCB) {
                const double cbMs = (end - start) * 1000.0;
                w.sampledCBWallClockGpuMs += cbMs;
                if (isMainAS) w.sampledMainASCBWallClockGpuMs += cbMs;
            }
            for (const auto& p : c.passes) {
                if (p.startSlot < 0 || p.endSlot < 0 ||
                    static_cast<uint16_t>(p.endSlot) >= c.nextCounterSlot) continue;
                const uint64_t t0 = ts[p.startSlot].timestamp;
                const uint64_t t1 = ts[p.endSlot].timestamp;
                if (t0 == 0 || t1 == 0 || t0 == MTLCounterErrorValue || t1 == MTLCounterErrorValue || t1 < t0) {
                    ++w.invalidTimestampPasses;
                    continue;
                }
                const double s0 = (double(t0) * calRatio) * 1e-9;
                const double s1 = (double(t1) * calRatio) * 1e-9;
                if ((s1 - s0) > 2.0) {
                    ++w.invalidTimestampPasses;
                    continue;
                }
                ++w.resolvedPasses;
                if (w.allSampledPassIntervals.size() < 32768)
                    w.allSampledPassIntervals.push_back({s0, s1});
                if (isMainAS && w.sampledMainASPassIntervals.size() < 32768)
                    w.sampledMainASPassIntervals.push_back({s0, s1});

                if (p.kind == 0) {
                    w.passAS.add(s0, s1);
                    if (p.tlasBuilds > 0) w.passASWithTLAS.add(s0, s1);
                    else w.passASBLASOnly.add(s0, s1);
                } else if (p.kind == 1) {
                    if (p.hasASConsume()) w.passRTCompute.add(s0, s1);
                    else w.passOtherCompute.add(s0, s1);
                    const std::string key = FormatComputePassKey(p);
                    if (w.computeGroups.size() < 256 || w.computeGroups.count(key)) {
                        auto& g = w.computeGroups[key];
                        g.key = key;
                        g.isRTConsumer = p.hasASConsume();
                        g.timing.add(s0, s1);
                        g.dispatches += p.computeDispatches;
                        g.useResourceSingleCalls += p.useResourceSingleCalls;
                        g.useResourcesBatchCalls += p.useResourcesBatchCalls;
                        g.useResourcesASItems += p.useResourcesASItems;
                    }
                } else if (p.kind == 2) {
                    w.passRender.add(s0, s1);
                    const std::string key = FormatRenderBucketKey(p);
                    if (w.renderGroups.size() < 256 || w.renderGroups.count(key)) {
                        auto& g = w.renderGroups[key];
                        g.key = key;
                        g.timing.add(s0, s1);
                        g.draws += p.renderDraws;
                    }
                } else if (p.kind == 3) {
                    w.passBlit.add(s0, s1);
                    const std::string key = FormatBlitPassKey(p);
                    if (w.blitGroups.size() < 128 || w.blitGroups.count(key)) {
                        auto& g = w.blitGroups[key];
                        g.key = key;
                        g.timing.add(s0, s1);
                    }
                }
            }
        }
    }];
}

static inline NSDictionary* SnapshotAndReset(double nowSec, bool resetWindow = true)
{
    auto& st = State();
    WindowCounters snap;
    CounterCaps capsSnap;
    uint64_t snapshotIndex = 0;
    const int modeVal = Mode();
    const uint32_t strideVal = st.stride.load(std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        snap = st.window;
        capsSnap = st.caps;
        snapshotIndex = ++st.snapshots;
        if (resetWindow) st.window.reset(nowSec);
    }
    const double winSec = std::max(0.0, nowSec - snap.startedSec);
    std::vector<Interval> allIntervals;
    allIntervals.reserve(snap.asOnlyCB.intervals.size() + snap.asMixedCB.intervals.size() +
                         snap.rtConsumeOnlyCB.intervals.size() + snap.otherCB.intervals.size());
    allIntervals.insert(allIntervals.end(), snap.asOnlyCB.intervals.begin(), snap.asOnlyCB.intervals.end());
    allIntervals.insert(allIntervals.end(), snap.asMixedCB.intervals.begin(), snap.asMixedCB.intervals.end());
    allIntervals.insert(allIntervals.end(), snap.rtConsumeOnlyCB.intervals.begin(), snap.rtConsumeOnlyCB.intervals.end());
    allIntervals.insert(allIntervals.end(), snap.otherCB.intervals.begin(), snap.otherCB.intervals.end());

    std::vector<Interval> asWorkIntervals;
    asWorkIntervals.reserve(snap.asOnlyCB.intervals.size() + snap.asMixedCB.intervals.size());
    asWorkIntervals.insert(asWorkIntervals.end(), snap.asOnlyCB.intervals.begin(), snap.asOnlyCB.intervals.end());
    asWorkIntervals.insert(asWorkIntervals.end(), snap.asMixedCB.intervals.begin(), snap.asMixedCB.intervals.end());

    const double mergedAllMs = MergedIntervalMs(std::move(allIntervals));
    const double mergedASWorkMs = MergedIntervalMs(std::move(asWorkIntervals));
    const double mergedASOnlyMs = MergedIntervalMs(snap.asOnlyCB.intervals);
    const double mergedRTConsumeMs = MergedIntervalMs(snap.rtConsumeOnlyCB.intervals);
    const uint64_t totalConsumes = snap.computeASBinds + snap.vertexASBinds + snap.fragmentASBinds +
                                   snap.tileASBinds + snap.argumentASBinds +
                                   snap.computeASUseResource + snap.renderASUseResource;

    const double sumAllPassesMs = snap.passAS.sumMs + snap.passRTCompute.sumMs +
                                  snap.passOtherCompute.sumMs + snap.passRender.sumMs + snap.passBlit.sumMs;
    const double mergedAllPassesMs = MergedIntervalMs(snap.allSampledPassIntervals);
    const double mergedMainASPassesMs = MergedIntervalMs(snap.sampledMainASPassIntervals);
    const uint64_t mainDenom = snap.sampledMainASCBs;

    // Sort top compute groups by sumGpuMs
    std::vector<const ComputePassAggregate*> compList;
    compList.reserve(snap.computeGroups.size());
    for (const auto& kv : snap.computeGroups) compList.push_back(&kv.second);
    std::sort(compList.begin(), compList.end(),
              [](const ComputePassAggregate* a, const ComputePassAggregate* b) {
                  return a->timing.sumMs > b->timing.sumMs;
              });
    NSMutableArray* topCompute = [NSMutableArray array];
    for (size_t i = 0; i < std::min<size_t>(compList.size(), 32); ++i) {
        const auto* g = compList[i];
        NSMutableDictionary* d = [g->timing.toDictionary(winSec, mainDenom) mutableCopy];
        d[@"key"] = [NSString stringWithUTF8String:g->key.c_str()];
        d[@"isRTConsumer"] = @(g->isRTConsumer);
        d[@"dispatches"] = @(g->dispatches);
        d[@"useResourceSingleCalls"] = @(g->useResourceSingleCalls);
        d[@"useResourcesBatchCalls"] = @(g->useResourcesBatchCalls);
        d[@"useResourcesASItems"] = @(g->useResourcesASItems);
        [topCompute addObject:d];
    }

    // Sort top render buckets by sumGpuMs
    std::vector<const RenderBucketAggregate*> renList;
    renList.reserve(snap.renderGroups.size());
    for (const auto& kv : snap.renderGroups) renList.push_back(&kv.second);
    std::sort(renList.begin(), renList.end(),
              [](const RenderBucketAggregate* a, const RenderBucketAggregate* b) {
                  return a->timing.sumMs > b->timing.sumMs;
              });
    NSMutableArray* topRender = [NSMutableArray array];
    for (size_t i = 0; i < std::min<size_t>(renList.size(), 32); ++i) {
        const auto* g = renList[i];
        NSMutableDictionary* d = [g->timing.toDictionary(winSec, mainDenom) mutableCopy];
        d[@"bucket"] = [NSString stringWithUTF8String:g->key.c_str()];
        d[@"draws"] = @(g->draws);
        [topRender addObject:d];
    }

    // Sort top blit buckets by sumGpuMs
    std::vector<const BlitPassAggregate*> blitList;
    blitList.reserve(snap.blitGroups.size());
    for (const auto& kv : snap.blitGroups) blitList.push_back(&kv.second);
    std::sort(blitList.begin(), blitList.end(),
              [](const BlitPassAggregate* a, const BlitPassAggregate* b) {
                  return a->timing.sumMs > b->timing.sumMs;
              });
    NSMutableArray* topBlit = [NSMutableArray array];
    for (size_t i = 0; i < std::min<size_t>(blitList.size(), 32); ++i) {
        const auto* g = blitList[i];
        NSMutableDictionary* d = [g->timing.toDictionary(winSec, mainDenom) mutableCopy];
        d[@"key"] = [NSString stringWithUTF8String:g->key.c_str()];
        [topBlit addObject:d];
    }

    return @{
        @"schema": @"ufr-rt-audit-v2",
        @"pid": @(getpid()),
        @"mode": modeVal == 2 ? @"detailed" : @"lightweight",
        @"sampleStride": @(strideVal),
        @"snapshotIndex": @(snapshotIndex),
        @"windowSeconds": @(winSec),
        @"counterSampling": @{
            @"supported": @(capsSnap.supported),
            @"atStageBoundary": @(capsSnap.atStageBoundary),
            @"atDrawBoundary": @(capsSnap.atDrawBoundary),
            @"atDispatchBoundary": @(capsSnap.atDispatchBoundary),
            @"atBlitBoundary": @(capsSnap.atBlitBoundary),
            @"calibrationRatio": @(capsSnap.calibrationRatio),
            @"ringSize": @(kRingSize),
            @"sampledCBs": @(snap.sampledCBs),
            @"sampledMainASCBs": @(snap.sampledMainASCBs),
            @"ringExhaustedDrops": @(snap.ringExhaustedDrops),
            @"resolvedPasses": @(snap.resolvedPasses),
            @"invalidTimestampPasses": @(snap.invalidTimestampPasses)
        },
        @"asWork": @{
            @"blasBuilds": @(snap.blasBuilds),
            @"tlasBuilds": @(snap.tlasBuilds),
            @"blasRefits": @(snap.blasRefits),
            @"tlasRefits": @(snap.tlasRefits),
            @"asCopies": @(snap.asCopies),
            @"asCompacts": @(snap.asCompacts),
            @"blasBuildTriangles": @(snap.blasBuildTriangles),
            @"blasRefitTriangles": @(snap.blasRefitTriangles),
            @"tlasBuildInstances": @(snap.tlasBuildInstances),
            @"tlasRefitInstances": @(snap.tlasRefitInstances),
            @"tlasInstancedASCountSum": @(snap.tlasInstancedASCountSum),
            @"usageRefit": @(snap.usageRefit),
            @"usageFastBuild": @(snap.usageFastBuild),
            @"usageExtendedLimits": @(snap.usageExtendedLimits),
            @"asBuiltMB": @(double(snap.asBuiltBytes) / (1024.0 * 1024.0)),
            @"asRefittedMB": @(double(snap.asRefittedBytes) / (1024.0 * 1024.0)),
            @"uniqueBuilt": @(snap.uniqueBuilt.size()),
            @"uniqueRefitted": @(snap.uniqueRefitted.size())
        },
        @"asConsumption": @{
            @"totalConsumes": @(totalConsumes),
            @"computeASBinds": @(snap.computeASBinds),
            @"vertexASBinds": @(snap.vertexASBinds),
            @"fragmentASBinds": @(snap.fragmentASBinds),
            @"tileASBinds": @(snap.tileASBinds),
            @"argumentASBinds": @(snap.argumentASBinds),
            @"computeASUseResource": @(snap.computeASUseResource),
            @"computeUseResourceSingleCalls": @(snap.computeUseResourceSingleCalls),
            @"computeUseResourcesBatchCalls": @(snap.computeUseResourcesBatchCalls),
            @"renderASUseResource": @(snap.renderASUseResource),
            @"renderUseResourceSingleCalls": @(snap.renderUseResourceSingleCalls),
            @"renderUseResourcesBatchCalls": @(snap.renderUseResourcesBatchCalls),
            @"uniqueConsumed": @(snap.uniqueConsumed.size())
        },
        @"gpuTiming": @{
            @"mergedAllGpuMs": @(mergedAllMs),
            @"mergedAllMsPerSec": @(winSec > 0.05 ? mergedAllMs / winSec : 0.0),
            @"mergedASWorkGpuMs": @(mergedASWorkMs),
            @"mergedASWorkMsPerSec": @(winSec > 0.05 ? mergedASWorkMs / winSec : 0.0),
            @"mergedASOnlyGpuMs": @(mergedASOnlyMs),
            @"mergedASOnlyMsPerSec": @(winSec > 0.05 ? mergedASOnlyMs / winSec : 0.0),
            @"mergedRTConsumeGpuMs": @(mergedRTConsumeMs),
            @"mergedRTConsumeMsPerSec": @(winSec > 0.05 ? mergedRTConsumeMs / winSec : 0.0),
            @"asWorkShareOfAllGpuPercent": @(mergedAllMs > 0.01 ? 100.0 * mergedASWorkMs / mergedAllMs : 0.0),
            @"asOnlyShareOfAllGpuPercent": @(mergedAllMs > 0.01 ? 100.0 * mergedASOnlyMs / mergedAllMs : 0.0),
            @"asOnlyCB": snap.asOnlyCB.toDictionary(winSec),
            @"asMixedCB": snap.asMixedCB.toDictionary(winSec),
            @"rtConsumeOnlyCB": snap.rtConsumeOnlyCB.toDictionary(winSec),
            @"otherCB": snap.otherCB.toDictionary(winSec),
            @"passes": @{
                @"note": @"Independent stage-boundary pass durations can overlap on GPU; compare sumAllPassesGpuMs against mergedAllPassesGpuMs and sampledCBWallClockGpuMs.",
                @"sumAllPassesGpuMs": @(sumAllPassesMs),
                @"mergedAllPassesGpuMs": @(mergedAllPassesMs),
                @"mergedMainASPassesGpuMs": @(mergedMainASPassesMs),
                @"sampledCBWallClockGpuMs": @(snap.sampledCBWallClockGpuMs),
                @"sampledMainASCBWallClockGpuMs": @(snap.sampledMainASCBWallClockGpuMs),
                @"sampledMainASCBMeanWallMs": @(mainDenom ? snap.sampledMainASCBWallClockGpuMs / double(mainDenom) : 0.0),
                @"overlapRatio": @(mergedAllPassesMs > 0.01 ? sumAllPassesMs / mergedAllPassesMs : 0.0),
                @"asEncoder": snap.passAS.toDictionary(winSec, mainDenom),
                @"asEncoderWithTLAS": snap.passASWithTLAS.toDictionary(winSec, mainDenom),
                @"asEncoderBLASOnly": snap.passASBLASOnly.toDictionary(winSec, mainDenom),
                @"rtCompute": snap.passRTCompute.toDictionary(winSec, mainDenom),
                @"otherCompute": snap.passOtherCompute.toDictionary(winSec, mainDenom),
                @"render": snap.passRender.toDictionary(winSec, mainDenom),
                @"blit": snap.passBlit.toDictionary(winSec, mainDenom),
                @"topComputePasses": topCompute,
                @"topRenderBuckets": topRender,
                @"topBlitPasses": topBlit
            }
        }
    };
}

static inline bool WriteStatusFile(NSDictionary* snapshot, NSString* directory = nil)
{
    if (!snapshot) return false;
    NSString* dir = directory ?: NSTemporaryDirectory();
    if (!dir.length) return false;
    NSData* json = [NSJSONSerialization dataWithJSONObject:snapshot options:NSJSONWritingPrettyPrinted error:nil];
    if (!json) return false;
    NSString* path = [dir stringByAppendingPathComponent:@"ufr-rt-audit.status.json"];
    return [json writeToFile:path options:NSDataWritingAtomic error:nil];
}

} // namespace UFRRTAudit
