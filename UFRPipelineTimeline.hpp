// Unified same-frame CPU/GPU pipeline timeline diagnostic (UFR_PIPELINE_TIMELINE=1, default 0).
// Read-only instrumentation: zero GPU stalls, zero resource lifecycle changes, zero overhead when disabled.
#pragma once

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <unistd.h>
#include <unordered_map>
#include <vector>

#define UFR_PIPELINE_TIMELINE_API 1

namespace UFRPipelineTimeline {

struct CBTiming {
    uint64_t cbId = 0;
    uint32_t queueId = 0;
    double commitHost = 0;
    double scheduledHost = 0;
    double gpuStart = 0;
    double gpuEnd = 0;
    double completedHost = 0;
    bool error = false;
};

struct PresentStage {
    uint64_t presentFrameId = 0;
    bool submitted = false;
    bool isGenerated = false;
    double pacerTargetTime = 0;
    double acquireDisplayEnterHost = 0;
    double acquireDisplayExitHost = 0;
    double acquireDisplayWaitMs = 0;
    CBTiming cb;
    double presentedTime = 0;
};

struct FrameRecord {
    uint64_t sourceFrameId = 0;
    bool fgActive = false;
    bool candidate = false;
    uint32_t slotIndex = 0;
    uint64_t sourceSerial = 0;
    uint32_t borrowedAtAcquire = 0;

    // Unity Main Thread & Render Thread host timestamps (CACurrentMediaTime seconds)
    double mainThreadTickHost = 0;
    double mainThreadIntervalMs = 0;
    double renderPathStartHost = 0;
    double acquireEnterHost = 0;
    double acquireExitHost = 0;
    double backpressureWaitMs = 0;

    // Queue 1: gameCB + optional fiCB
    CBTiming gameCB;
    bool hasFI = false;
    double fiReadyHost = 0;
    CBTiming fiCB;

    // Queue 2 (FG ON) or direct Queue 1 (FG OFF)
    PresentStage gen;
    PresentStage real;

    // SlotLease release timestamp (FG ON)
    double slotLeaseReleasedHost = 0;
};

struct LimiterSnapshot {
    int targetFrameRate = 0;
    int vSyncCount = 0;
    int fgProducerLimit = 0;
    int maxInFlight = 0;
    double pacerLeadPeriods = 0;
    int displayLinkPreferredFps = 0;
    double displayLinkMin = 0;
    double displayLinkMax = 0;
    double displayLinkPref = 0;
    int displaySyncEnabled = -1; // -1 unknown, 0 NO, 1 YES
};

struct StatWindow {
    static constexpr size_t kCap = 256;
    std::array<double, kCap> vals{};
    size_t count = 0;
    size_t next = 0;
    uint64_t total = 0;

    void add(double v) {
        if (!std::isfinite(v)) return;
        vals[next] = v;
        next = (next + 1) % kCap;
        if (count < kCap) ++count;
        ++total;
    }
    void clear() { count = 0; next = 0; total = 0; }
    NSDictionary* toDict() const {
        if (count == 0) {
            return @{@"count": @(total), @"p50": @(0.0), @"p95": @(0.0), @"p99": @(0.0), @"max": @(0.0)};
        }
        std::array<double, kCap> s = vals;
        std::sort(s.begin(), s.begin() + count);
        auto pct = [&](double q) -> double {
            const size_t idx = std::min(count - 1, static_cast<size_t>(std::ceil(q * double(count)) - 1.0));
            return s[idx];
        };
        return @{
            @"count": @(total),
            @"p50": @(pct(0.50)),
            @"p95": @(pct(0.95)),
            @"p99": @(pct(0.99)),
            @"max": @(s[count - 1])
        };
    }
};

struct RuntimeState {
    std::atomic<bool> enabled{false};
    std::mutex mutex;
    double startedAt = 0;
    double lastFlushAt = 0;
    uint64_t snapshots = 0;

    uint64_t nextSourceId = 0;
    uint64_t nextPresentId = 0;
    uint64_t nextCBId = 0;
    uint32_t nextQueueId = 0;
    std::unordered_map<uintptr_t, uint32_t> queueIds;

    // Main thread & Render thread latest observations
    double lastMainTickHost = 0;
    double lastMainIntervalMs = 0;
    double pendingRenderStartHost = 0;
    double pendingDirectDrawableEnter = 0;
    double pendingDirectDrawableExit = 0;
    uint64_t pendingDirectSourceId = 0;

    // Active / recent frames indexed by sourceFrameId
    static constexpr size_t kHistoryCap = 256;
    std::deque<uint64_t> order;
    std::unordered_map<uint64_t, FrameRecord> frames;
    // Map FG ordinal -> sourceFrameId, and sourceSerial -> sourceFrameId
    std::unordered_map<uint64_t, uint64_t> fgOrdinalToSource;
    std::unordered_map<uint64_t, uint64_t> fgSerialToSource;

    // Explicit separate counters (never divide total FPS by 2)
    uint64_t realFramesPresented = 0;
    uint64_t generatedFramesPresented = 0;
    uint64_t directFramesPresented = 0;
    double firstRealPresentedAt = 0;
    double lastRealPresentedAt = 0;
    double firstGenPresentedAt = 0;
    double lastGenPresentedAt = 0;
    double firstAnyPresentedAt = 0;
    double lastAnyPresentedAt = 0;

    // Rolling summary windows (ms)
    StatWindow mainThreadIntervalMs;
    StatWindow renderStartToAcquireMs;
    StatWindow backpressureWaitMs;
    StatWindow acquireToGameCommitMs;
    StatWindow gameCommitToScheduledMs;
    StatWindow gameScheduledToGpuStartMs;
    StatWindow gameCommitToGpuStartMs;
    StatWindow gameGpuExecMs;
    StatWindow gameGpuEndToCompletedMs;
    StatWindow fiCommitToScheduledMs;
    StatWindow fiCommitToGpuStartMs;
    StatWindow fiGpuExecMs;
    StatWindow gameGpuEndToFiGpuStartMs;
    StatWindow genPacerWaitMs;
    StatWindow genAcquireDisplayMs;
    StatWindow genCommitToGpuStartMs;
    StatWindow genEventWaitAfterFiGpuEndMs;
    StatWindow genGpuExecMs;
    StatWindow genTargetToActualMs;
    StatWindow realPacerWaitMs;
    StatWindow realAcquireDisplayMs;
    StatWindow realCommitToGpuStartMs;
    StatWindow realGpuExecMs;
    StatWindow prodEndToRealTargetMs;
    StatWindow realTargetToActualMs;
    StatWindow gameGpuEndToSlotLeaseReleaseMs;
    StatWindow acquireToSlotLeaseReleaseMs;
    StatWindow sourceToRealPresentedMs;
    StatWindow realPresentedIntervalMs;
    StatWindow allPresentedIntervalMs;

    LimiterSnapshot limiter;
};

static inline RuntimeState& State() {
    static auto* s = new RuntimeState();
    return *s;
}

static inline bool Enabled() {
    return State().enabled.load(std::memory_order_relaxed);
}

static inline void Configure(bool enable) {
    auto& st = State();
    const bool prev = st.enabled.exchange(enable, std::memory_order_acq_rel);
    if (enable && !prev) {
        std::lock_guard<std::mutex> lock(st.mutex);
        const double now = CACurrentMediaTime();
        st.startedAt = now;
        st.lastFlushAt = now;
    }
}

static inline void ResetForTesting() {
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    const double now = CACurrentMediaTime();
    st.startedAt = now;
    st.lastFlushAt = now;
    st.snapshots = 0;
    st.nextSourceId = 0;
    st.nextPresentId = 0;
    st.nextCBId = 0;
    st.nextQueueId = 0;
    st.queueIds.clear();
    st.lastMainTickHost = 0;
    st.lastMainIntervalMs = 0;
    st.pendingRenderStartHost = 0;
    st.pendingDirectDrawableEnter = 0;
    st.pendingDirectDrawableExit = 0;
    st.pendingDirectSourceId = 0;
    st.order.clear();
    st.frames.clear();
    st.fgOrdinalToSource.clear();
    st.fgSerialToSource.clear();
    st.realFramesPresented = 0;
    st.generatedFramesPresented = 0;
    st.directFramesPresented = 0;
    st.firstRealPresentedAt = st.lastRealPresentedAt = 0;
    st.firstGenPresentedAt = st.lastGenPresentedAt = 0;
    st.firstAnyPresentedAt = st.lastAnyPresentedAt = 0;
    st.mainThreadIntervalMs.clear();
    st.renderStartToAcquireMs.clear();
    st.backpressureWaitMs.clear();
    st.acquireToGameCommitMs.clear();
    st.gameCommitToScheduledMs.clear();
    st.gameScheduledToGpuStartMs.clear();
    st.gameCommitToGpuStartMs.clear();
    st.gameGpuExecMs.clear();
    st.gameGpuEndToCompletedMs.clear();
    st.fiCommitToScheduledMs.clear();
    st.fiCommitToGpuStartMs.clear();
    st.fiGpuExecMs.clear();
    st.gameGpuEndToFiGpuStartMs.clear();
    st.genPacerWaitMs.clear();
    st.genAcquireDisplayMs.clear();
    st.genCommitToGpuStartMs.clear();
    st.genEventWaitAfterFiGpuEndMs.clear();
    st.genGpuExecMs.clear();
    st.genTargetToActualMs.clear();
    st.realPacerWaitMs.clear();
    st.realAcquireDisplayMs.clear();
    st.realCommitToGpuStartMs.clear();
    st.realGpuExecMs.clear();
    st.prodEndToRealTargetMs.clear();
    st.realTargetToActualMs.clear();
    st.gameGpuEndToSlotLeaseReleaseMs.clear();
    st.acquireToSlotLeaseReleaseMs.clear();
    st.sourceToRealPresentedMs.clear();
    st.realPresentedIntervalMs.clear();
    st.allPresentedIntervalMs.clear();
}

static inline uint32_t QueueIdLocked(RuntimeState& st, id<MTLCommandQueue> q) {
    if (!q) return 0;
    const uintptr_t key = reinterpret_cast<uintptr_t>((__bridge void*)q);
    auto it = st.queueIds.find(key);
    if (it != st.queueIds.end()) return it->second;
    const uint32_t idVal = ++st.nextQueueId;
    if (st.queueIds.size() < 64) st.queueIds[key] = idVal;
    return idVal;
}

static inline FrameRecord& CreateFrameLocked(RuntimeState& st, uint64_t sourceId) {
    while (st.order.size() >= RuntimeState::kHistoryCap) {
        const uint64_t oldId = st.order.front();
        st.order.pop_front();
        st.frames.erase(oldId);
    }
    st.order.push_back(sourceId);
    auto& f = st.frames[sourceId];
    f.sourceFrameId = sourceId;
    return f;
}

static inline void PruneOldMapLocked(std::unordered_map<uint64_t, uint64_t>& m, uint64_t minSourceId) {
    if (m.size() <= 512) return;
    for (auto it = m.begin(); it != m.end(); ) {
        if (it->second < minSourceId) it = m.erase(it);
        else ++it;
    }
}

static inline void UpdateLimiterState(int targetFps, int vsyncCount, int fgProdLimit,
                                      int maxInFlight, double pacerLead,
                                      int linkPrefFps, double linkMin, double linkMax, double linkPref,
                                      int displaySyncEnabled = -1) {
    if (!Enabled()) return;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.limiter.targetFrameRate = targetFps;
    st.limiter.vSyncCount = vsyncCount;
    st.limiter.fgProducerLimit = fgProdLimit;
    st.limiter.maxInFlight = maxInFlight;
    st.limiter.pacerLeadPeriods = pacerLead;
    st.limiter.displayLinkPreferredFps = linkPrefFps;
    st.limiter.displayLinkMin = linkMin;
    st.limiter.displayLinkMax = linkMax;
    st.limiter.displayLinkPref = linkPref;
    if (displaySyncEnabled >= 0) st.limiter.displaySyncEnabled = displaySyncEnabled;
}

static inline void NoteDisplaySyncEnabled(bool enabled) {
    if (!Enabled()) return;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.limiter.displaySyncEnabled = enabled ? 1 : 0;
}

static inline void NoteMainThreadTick(double now = 0) {
    if (!Enabled()) return;
    const double t = now > 0 ? now : CACurrentMediaTime();
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (st.lastMainTickHost > 0 && t >= st.lastMainTickHost) {
        st.lastMainIntervalMs = (t - st.lastMainTickHost) * 1000.0;
        st.mainThreadIntervalMs.add(st.lastMainIntervalMs);
    }
    st.lastMainTickHost = t;
}

static inline void NoteRenderPathStart(double now = 0) {
    if (!Enabled()) return;
    const double t = now > 0 ? now : CACurrentMediaTime();
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.pendingRenderStartHost = t;
}

// FG ON: called from UFROffscreenPresentV1::Detail::AcquireSource
static inline uint64_t NoteFGAcquireSource(uint64_t sourceSerial, uint32_t slotIndex,
                                           uint32_t borrowedAfterAcquire,
                                           double acquireEnterHost, double acquireExitHost,
                                           double backpressureWaitMs) {
    if (!Enabled()) return 0;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    const uint64_t sid = ++st.nextSourceId;
    FrameRecord& f = CreateFrameLocked(st, sid);
    f.fgActive = true;
    f.slotIndex = slotIndex;
    f.sourceSerial = sourceSerial;
    f.borrowedAtAcquire = borrowedAfterAcquire;
    f.mainThreadTickHost = st.lastMainTickHost;
    f.mainThreadIntervalMs = st.lastMainIntervalMs;
    f.renderPathStartHost = st.pendingRenderStartHost;
    f.acquireEnterHost = acquireEnterHost;
    f.acquireExitHost = acquireExitHost;
    f.backpressureWaitMs = backpressureWaitMs;
    st.fgSerialToSource[sourceSerial] = sid;
    if (!st.order.empty()) PruneOldMapLocked(st.fgSerialToSource, st.order.front());
    if (f.renderPathStartHost > 0 && acquireEnterHost >= f.renderPathStartHost) {
        st.renderStartToAcquireMs.add((acquireEnterHost - f.renderPathStartHost) * 1000.0);
    }
    st.backpressureWaitMs.add(backpressureWaitMs);
    return sid;
}

// FG ON: bind ordinal + attach gameCB handlers in Presenter::consume
static inline void NoteFGGameCB(uint64_t sourceSerial, uint64_t ordinal, bool candidate,
                                double sourceStartHost, double commitHost, id<MTLCommandBuffer> cb) {
    if (!Enabled() || !cb) return;
    uint64_t sid = 0;
    uint64_t cbId = 0;
    {
        auto& st = State();
        std::lock_guard<std::mutex> lock(st.mutex);
        auto it = st.fgSerialToSource.find(sourceSerial);
        if (it != st.fgSerialToSource.end()) {
            sid = it->second;
        } else {
            sid = ++st.nextSourceId;
            CreateFrameLocked(st, sid);
        }
        st.fgOrdinalToSource[ordinal] = sid;
        if (!st.order.empty()) PruneOldMapLocked(st.fgOrdinalToSource, st.order.front());
        auto fit = st.frames.find(sid);
        if (fit == st.frames.end()) return;
        FrameRecord& f = fit->second;
        f.fgActive = true;
        f.candidate = candidate;
        if (sourceStartHost > 0 && f.renderPathStartHost <= 0) f.renderPathStartHost = sourceStartHost;
        cbId = ++st.nextCBId;
        f.gameCB.cbId = cbId;
        f.gameCB.queueId = QueueIdLocked(st, cb.commandQueue);
        f.gameCB.commitHost = commitHost;
        if (f.acquireExitHost > 0 && commitHost >= f.acquireExitHost) {
            st.acquireToGameCommitMs.add((commitHost - f.acquireExitHost) * 1000.0);
        }
    }
    if (cb.status == MTLCommandBufferStatusNotEnqueued || cb.status == MTLCommandBufferStatusEnqueued) {
        [cb addScheduledHandler:^(id<MTLCommandBuffer> scheduled) {
            (void)scheduled;
            if (!Enabled()) return;
            const double schedHost = CACurrentMediaTime();
            auto& st = State();
            std::lock_guard<std::mutex> lock(st.mutex);
            auto fit = st.frames.find(sid);
            if (fit == st.frames.end() || fit->second.gameCB.cbId != cbId) return;
            fit->second.gameCB.scheduledHost = schedHost;
            if (fit->second.gameCB.commitHost > 0 && schedHost >= fit->second.gameCB.commitHost) {
                st.gameCommitToScheduledMs.add((schedHost - fit->second.gameCB.commitHost) * 1000.0);
            }
        }];
        [cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
            if (!Enabled() || !done) return;
            const double compHost = CACurrentMediaTime();
            const double gs = done.GPUStartTime;
            const double ge = done.GPUEndTime;
            const bool err = (done.status == MTLCommandBufferStatusError || done.error != nil);
            auto& st = State();
            std::lock_guard<std::mutex> lock(st.mutex);
            auto fit = st.frames.find(sid);
            if (fit == st.frames.end() || fit->second.gameCB.cbId != cbId) return;
            auto& gc = fit->second.gameCB;
            gc.gpuStart = gs;
            gc.gpuEnd = ge;
            gc.completedHost = compHost;
            gc.error = err;
            if (gs > 0 && ge >= gs) {
                st.gameGpuExecMs.add((ge - gs) * 1000.0);
                if (gc.commitHost > 0 && gs >= gc.commitHost)
                    st.gameCommitToGpuStartMs.add((gs - gc.commitHost) * 1000.0);
                if (gc.scheduledHost > 0 && gs >= gc.scheduledHost)
                    st.gameScheduledToGpuStartMs.add((gs - gc.scheduledHost) * 1000.0);
                if (compHost >= ge)
                    st.gameGpuEndToCompletedMs.add((compHost - ge) * 1000.0);
            }
        }];
    }
}

// FG ON: attach fiCB handlers right before [fiCB commit]
static inline void NoteFGFICB(uint64_t ordinal, double fiCommitHost, id<MTLCommandBuffer> fiCB) {
    if (!Enabled() || !fiCB) return;
    uint64_t sid = 0;
    uint64_t cbId = 0;
    {
        auto& st = State();
        std::lock_guard<std::mutex> lock(st.mutex);
        auto it = st.fgOrdinalToSource.find(ordinal);
        if (it == st.fgOrdinalToSource.end()) return;
        sid = it->second;
        auto fit = st.frames.find(sid);
        if (fit == st.frames.end()) return;
        FrameRecord& f = fit->second;
        f.hasFI = true;
        cbId = ++st.nextCBId;
        f.fiCB.cbId = cbId;
        f.fiCB.queueId = QueueIdLocked(st, fiCB.commandQueue);
        f.fiCB.commitHost = fiCommitHost;
    }
    [fiCB addScheduledHandler:^(id<MTLCommandBuffer> scheduled) {
        (void)scheduled;
        if (!Enabled()) return;
        const double schedHost = CACurrentMediaTime();
        auto& st = State();
        std::lock_guard<std::mutex> lock(st.mutex);
        auto fit = st.frames.find(sid);
        if (fit == st.frames.end() || fit->second.fiCB.cbId != cbId) return;
        fit->second.fiCB.scheduledHost = schedHost;
        if (fit->second.fiCB.commitHost > 0 && schedHost >= fit->second.fiCB.commitHost)
            st.fiCommitToScheduledMs.add((schedHost - fit->second.fiCB.commitHost) * 1000.0);
    }];
    [fiCB addCompletedHandler:^(id<MTLCommandBuffer> done) {
        if (!Enabled() || !done) return;
        const double compHost = CACurrentMediaTime();
        const double gs = done.GPUStartTime;
        const double ge = done.GPUEndTime;
        const bool err = (done.status == MTLCommandBufferStatusError || done.error != nil);
        auto& st = State();
        std::lock_guard<std::mutex> lock(st.mutex);
        auto fit = st.frames.find(sid);
        if (fit == st.frames.end() || fit->second.fiCB.cbId != cbId) return;
        auto& f = fit->second;
        f.fiCB.gpuStart = gs;
        f.fiCB.gpuEnd = ge;
        f.fiCB.completedHost = compHost;
        f.fiCB.error = err;
        if (gs > 0 && ge >= gs) {
            st.fiGpuExecMs.add((ge - gs) * 1000.0);
            if (f.fiCB.commitHost > 0 && gs >= f.fiCB.commitHost)
                st.fiCommitToGpuStartMs.add((gs - f.fiCB.commitHost) * 1000.0);
            if (f.gameCB.gpuEnd > 0)
                st.gameGpuEndToFiGpuStartMs.add((gs - f.gameCB.gpuEnd) * 1000.0);
        }
    }];
}

static inline void NoteFGFIReady(uint64_t ordinal, double readyHost) {
    if (!Enabled()) return;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    auto it = st.fgOrdinalToSource.find(ordinal);
    if (it == st.fgOrdinalToSource.end()) return;
    auto fit = st.frames.find(it->second);
    if (fit != st.frames.end()) fit->second.fiReadyHost = readyHost;
}

// FG ON: called from UFROffscreenPresentV1::Detail::Submit & CopyCompleted
static inline void NoteFGPresentSubmit(uint64_t ordinal, bool isGenerated, double targetTime,
                                       double acquireEnter, double acquireExit, double acquireMs,
                                       double submitHost) {
    if (!Enabled()) return;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    auto it = st.fgOrdinalToSource.find(ordinal);
    if (it == st.fgOrdinalToSource.end()) return;
    auto fit = st.frames.find(it->second);
    if (fit == st.frames.end()) return;
    auto& f = fit->second;
    auto& p = isGenerated ? f.gen : f.real;
    p.submitted = true;
    p.isGenerated = isGenerated;
    p.presentFrameId = ++st.nextPresentId;
    p.pacerTargetTime = targetTime;
    p.acquireDisplayEnterHost = acquireEnter;
    p.acquireDisplayExitHost = acquireExit;
    p.acquireDisplayWaitMs = acquireMs;
    p.cb.commitHost = submitHost;
    if (isGenerated) {
        st.genAcquireDisplayMs.add(acquireMs);
        if (f.gameCB.gpuEnd > 0 && submitHost >= f.gameCB.gpuEnd)
            st.genPacerWaitMs.add((submitHost - f.gameCB.gpuEnd) * 1000.0);
    } else {
        st.realAcquireDisplayMs.add(acquireMs);
        if (f.gameCB.gpuEnd > 0 && submitHost >= f.gameCB.gpuEnd)
            st.realPacerWaitMs.add((submitHost - f.gameCB.gpuEnd) * 1000.0);
        if (f.gameCB.gpuEnd > 0 && targetTime > 0)
            st.prodEndToRealTargetMs.add((targetTime - f.gameCB.gpuEnd) * 1000.0);
    }
}

static inline void NoteFGPresentCopyCompleted(uint64_t ordinal, bool isGenerated, id<MTLCommandBuffer> cb) {
    if (!Enabled() || !cb) return;
    const double compHost = CACurrentMediaTime();
    const double gs = cb.GPUStartTime;
    const double ge = cb.GPUEndTime;
    const bool err = (cb.status == MTLCommandBufferStatusError || cb.error != nil);
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    auto it = st.fgOrdinalToSource.find(ordinal);
    if (it == st.fgOrdinalToSource.end()) return;
    auto fit = st.frames.find(it->second);
    if (fit == st.frames.end()) return;
    auto& f = fit->second;
    auto& p = isGenerated ? f.gen : f.real;
    if (!p.cb.cbId) p.cb.cbId = ++st.nextCBId;
    p.cb.queueId = QueueIdLocked(st, cb.commandQueue);
    p.cb.gpuStart = gs;
    p.cb.gpuEnd = ge;
    p.cb.completedHost = compHost;
    p.cb.error = err;
    if (gs > 0 && ge >= gs) {
        const double execMs = (ge - gs) * 1000.0;
        if (isGenerated) {
            st.genGpuExecMs.add(execMs);
            if (p.cb.commitHost > 0 && gs >= p.cb.commitHost)
                st.genCommitToGpuStartMs.add((gs - p.cb.commitHost) * 1000.0);
            if (f.fiCB.gpuEnd > 0)
                st.genEventWaitAfterFiGpuEndMs.add((gs - f.fiCB.gpuEnd) * 1000.0);
        } else {
            st.realGpuExecMs.add(execMs);
            if (p.cb.commitHost > 0 && gs >= p.cb.commitHost)
                st.realCommitToGpuStartMs.add((gs - p.cb.commitHost) * 1000.0);
        }
    }
}

static inline void NoteFGPresented(uint64_t ordinal, bool isGenerated, double actualTime) {
    if (!Enabled() || !(actualTime > 0)) return;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (st.firstAnyPresentedAt <= 0) st.firstAnyPresentedAt = actualTime;
    if (st.lastAnyPresentedAt > 0 && actualTime >= st.lastAnyPresentedAt)
        st.allPresentedIntervalMs.add((actualTime - st.lastAnyPresentedAt) * 1000.0);
    st.lastAnyPresentedAt = actualTime;

    if (isGenerated) {
        ++st.generatedFramesPresented;
        if (st.firstGenPresentedAt <= 0) st.firstGenPresentedAt = actualTime;
        st.lastGenPresentedAt = actualTime;
    } else {
        ++st.realFramesPresented;
        if (st.firstRealPresentedAt <= 0) st.firstRealPresentedAt = actualTime;
        if (st.lastRealPresentedAt > 0 && actualTime >= st.lastRealPresentedAt)
            st.realPresentedIntervalMs.add((actualTime - st.lastRealPresentedAt) * 1000.0);
        st.lastRealPresentedAt = actualTime;
    }

    auto it = st.fgOrdinalToSource.find(ordinal);
    if (it == st.fgOrdinalToSource.end()) return;
    auto fit = st.frames.find(it->second);
    if (fit == st.frames.end()) return;
    auto& f = fit->second;
    auto& p = isGenerated ? f.gen : f.real;
    p.presentedTime = actualTime;
    if (isGenerated) {
        if (p.pacerTargetTime > 0) st.genTargetToActualMs.add((actualTime - p.pacerTargetTime) * 1000.0);
    } else {
        if (p.pacerTargetTime > 0) st.realTargetToActualMs.add((actualTime - p.pacerTargetTime) * 1000.0);
        const double srcStart = f.renderPathStartHost > 0 ? f.renderPathStartHost : f.acquireEnterHost;
        if (srcStart > 0 && actualTime >= srcStart)
            st.sourceToRealPresentedMs.add((actualTime - srcStart) * 1000.0);
    }
}

static inline void NoteFGSlotLeaseReleased(uint64_t sourceSerial) {
    if (!Enabled() || !sourceSerial) return;
    const double now = CACurrentMediaTime();
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    auto it = st.fgSerialToSource.find(sourceSerial);
    if (it == st.fgSerialToSource.end()) return;
    auto fit = st.frames.find(it->second);
    if (fit == st.frames.end()) return;
    auto& f = fit->second;
    f.slotLeaseReleasedHost = now;
    if (f.gameCB.gpuEnd > 0 && now >= f.gameCB.gpuEnd)
        st.gameGpuEndToSlotLeaseReleaseMs.add((now - f.gameCB.gpuEnd) * 1000.0);
    if (f.acquireEnterHost > 0 && now >= f.acquireEnterHost)
        st.acquireToSlotLeaseReleaseMs.add((now - f.acquireEnterHost) * 1000.0);
}

// FG OFF direct present path (called from CAMetalLayer nextDrawable + presentDrawable*)
static inline void NoteDirectNextDrawable(double enterHost, double exitHost, CAMetalLayer* layer) {
    if (!Enabled()) return;
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.pendingDirectDrawableEnter = enterHost;
    st.pendingDirectDrawableExit = exitHost;
    if (layer && [layer respondsToSelector:@selector(displaySyncEnabled)]) {
        st.limiter.displaySyncEnabled = layer.displaySyncEnabled ? 1 : 0;
    }
}

static inline void NoteDirectPresent(id<MTLCommandBuffer> cb, id<MTLDrawable> drawable, double requestedTime = 0) {
    if (!Enabled() || !cb || !drawable) return;
    const double commitHost = CACurrentMediaTime();
    uint64_t sid = 0;
    uint64_t cbId = 0;
    {
        auto& st = State();
        std::lock_guard<std::mutex> lock(st.mutex);
        sid = ++st.nextSourceId;
        FrameRecord& f = CreateFrameLocked(st, sid);
        f.fgActive = false;
        f.mainThreadTickHost = st.lastMainTickHost;
        f.mainThreadIntervalMs = st.lastMainIntervalMs;
        f.renderPathStartHost = st.pendingRenderStartHost;
        f.acquireEnterHost = st.pendingDirectDrawableEnter;
        f.acquireExitHost = st.pendingDirectDrawableExit;
        if (f.acquireEnterHost > 0 && f.acquireExitHost >= f.acquireEnterHost) {
            f.real.acquireDisplayEnterHost = f.acquireEnterHost;
            f.real.acquireDisplayExitHost = f.acquireExitHost;
            f.real.acquireDisplayWaitMs = (f.acquireExitHost - f.acquireEnterHost) * 1000.0;
            st.realAcquireDisplayMs.add(f.real.acquireDisplayWaitMs);
        }
        cbId = ++st.nextCBId;
        f.gameCB.cbId = cbId;
        f.gameCB.queueId = QueueIdLocked(st, cb.commandQueue);
        f.gameCB.commitHost = commitHost;
        f.real.submitted = true;
        f.real.isGenerated = false;
        f.real.presentFrameId = ++st.nextPresentId;
        f.real.pacerTargetTime = requestedTime;
        f.real.cb.cbId = cbId;
        f.real.cb.queueId = f.gameCB.queueId;
        f.real.cb.commitHost = commitHost;
        if (f.acquireExitHost > 0 && commitHost >= f.acquireExitHost) {
            st.acquireToGameCommitMs.add((commitHost - f.acquireExitHost) * 1000.0);
        }
    }
    if (cb.status == MTLCommandBufferStatusNotEnqueued || cb.status == MTLCommandBufferStatusEnqueued) {
        [cb addScheduledHandler:^(id<MTLCommandBuffer> scheduled) {
            (void)scheduled;
            if (!Enabled()) return;
            const double schedHost = CACurrentMediaTime();
            auto& st = State();
            std::lock_guard<std::mutex> lock(st.mutex);
            auto fit = st.frames.find(sid);
            if (fit == st.frames.end() || fit->second.gameCB.cbId != cbId) return;
            fit->second.gameCB.scheduledHost = schedHost;
            fit->second.real.cb.scheduledHost = schedHost;
            if (fit->second.gameCB.commitHost > 0 && schedHost >= fit->second.gameCB.commitHost)
                st.gameCommitToScheduledMs.add((schedHost - fit->second.gameCB.commitHost) * 1000.0);
        }];
        [cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
            if (!Enabled() || !done) return;
            const double compHost = CACurrentMediaTime();
            const double gs = done.GPUStartTime;
            const double ge = done.GPUEndTime;
            const bool err = (done.status == MTLCommandBufferStatusError || done.error != nil);
            auto& st = State();
            std::lock_guard<std::mutex> lock(st.mutex);
            auto fit = st.frames.find(sid);
            if (fit == st.frames.end() || fit->second.gameCB.cbId != cbId) return;
            auto& gc = fit->second.gameCB;
            gc.gpuStart = gs; gc.gpuEnd = ge; gc.completedHost = compHost; gc.error = err;
            fit->second.real.cb = gc;
            if (gs > 0 && ge >= gs) {
                st.gameGpuExecMs.add((ge - gs) * 1000.0);
                if (gc.commitHost > 0 && gs >= gc.commitHost)
                    st.gameCommitToGpuStartMs.add((gs - gc.commitHost) * 1000.0);
                if (gc.scheduledHost > 0 && gs >= gc.scheduledHost)
                    st.gameScheduledToGpuStartMs.add((gs - gc.scheduledHost) * 1000.0);
                if (compHost >= ge)
                    st.gameGpuEndToCompletedMs.add((compHost - ge) * 1000.0);
            }
        }];
    }
    if ([drawable respondsToSelector:@selector(addPresentedHandler:)]) {
        [drawable addPresentedHandler:^(id<MTLDrawable> presented) {
            if (!Enabled() || !presented) return;
            const double actual = presented.presentedTime;
            if (!(actual > 0)) return;
            auto& st = State();
            std::lock_guard<std::mutex> lock(st.mutex);
            ++st.directFramesPresented;
            ++st.realFramesPresented;
            if (st.firstAnyPresentedAt <= 0) st.firstAnyPresentedAt = actual;
            if (st.lastAnyPresentedAt > 0 && actual >= st.lastAnyPresentedAt)
                st.allPresentedIntervalMs.add((actual - st.lastAnyPresentedAt) * 1000.0);
            st.lastAnyPresentedAt = actual;
            if (st.firstRealPresentedAt <= 0) st.firstRealPresentedAt = actual;
            if (st.lastRealPresentedAt > 0 && actual >= st.lastRealPresentedAt)
                st.realPresentedIntervalMs.add((actual - st.lastRealPresentedAt) * 1000.0);
            st.lastRealPresentedAt = actual;
            auto fit = st.frames.find(sid);
            if (fit != st.frames.end()) {
                auto& f = fit->second;
                f.real.presentedTime = actual;
                const double srcStart = f.renderPathStartHost > 0 ? f.renderPathStartHost : f.acquireEnterHost;
                if (srcStart > 0 && actual >= srcStart)
                    st.sourceToRealPresentedMs.add((actual - srcStart) * 1000.0);
            }
        }];
    }
}

static inline NSDictionary* CBToDict(const CBTiming& c, double origin) {
    auto rel = [&](double t) -> NSNumber* { return t > 0 ? @((t - origin) * 1000.0) : @(0.0); };
    return @{
        @"cbId": @(c.cbId),
        @"queueId": @(c.queueId),
        @"commitMs": rel(c.commitHost),
        @"scheduledMs": rel(c.scheduledHost),
        @"gpuStartMs": rel(c.gpuStart),
        @"gpuEndMs": rel(c.gpuEnd),
        @"completedMs": rel(c.completedHost),
        @"gpuExecMs": (c.gpuStart > 0 && c.gpuEnd >= c.gpuStart) ? @((c.gpuEnd - c.gpuStart) * 1000.0) : @(0.0),
        @"error": @(c.error)
    };
}

static inline NSDictionary* Snapshot(size_t maxRecentFrames = 40) {
    auto& st = State();
    std::lock_guard<std::mutex> lock(st.mutex);
    const double now = CACurrentMediaTime();
    const double elapsedSec = std::max(0.0, now - st.startedAt);
    const double realSpan = (st.lastRealPresentedAt > st.firstRealPresentedAt) ? (st.lastRealPresentedAt - st.firstRealPresentedAt) : 0.0;
    const double genSpan = (st.lastGenPresentedAt > st.firstGenPresentedAt) ? (st.lastGenPresentedAt - st.firstGenPresentedAt) : 0.0;
    const double anySpan = (st.lastAnyPresentedAt > st.firstAnyPresentedAt) ? (st.lastAnyPresentedAt - st.firstAnyPresentedAt) : 0.0;
    const double realFps = (st.realFramesPresented > 1 && realSpan > 0.05) ? double(st.realFramesPresented - 1) / realSpan : 0.0;
    const double genFps = (st.generatedFramesPresented > 1 && genSpan > 0.05) ? double(st.generatedFramesPresented - 1) / genSpan : 0.0;
    const uint64_t totalPres = st.realFramesPresented + st.generatedFramesPresented;
    const double totalFps = (totalPres > 1 && anySpan > 0.05) ? double(totalPres - 1) / anySpan : 0.0;

    NSMutableArray* recent = [NSMutableArray array];
    const size_t n = st.order.size();
    const size_t startIdx = n > maxRecentFrames ? (n - maxRecentFrames) : 0;
    double origin = 0;
    if (startIdx < n) {
        auto it0 = st.frames.find(st.order[startIdx]);
        if (it0 != st.frames.end()) {
            const auto& f0 = it0->second;
            origin = f0.acquireEnterHost > 0 ? f0.acquireEnterHost :
                     (f0.gameCB.commitHost > 0 ? f0.gameCB.commitHost : st.startedAt);
        }
    }
    if (origin <= 0) origin = st.startedAt;
    auto rel = [&](double t) -> NSNumber* { return t > 0 ? @((t - origin) * 1000.0) : @(0.0); };

    for (size_t i = startIdx; i < n; ++i) {
        auto it = st.frames.find(st.order[i]);
        if (it == st.frames.end()) continue;
        const auto& f = it->second;
        [recent addObject:@{
            @"sourceFrameId": @(f.sourceFrameId),
            @"fgActive": @(f.fgActive),
            @"candidate": @(f.candidate),
            @"resourceGen": @{@"slotIndex": @(f.slotIndex), @"sourceSerial": @(f.sourceSerial)},
            @"borrowedAtAcquire": @(f.borrowedAtAcquire),
            @"mainTickMs": rel(f.mainThreadTickHost),
            @"mainIntervalMs": @(f.mainThreadIntervalMs),
            @"renderStartMs": rel(f.renderPathStartHost),
            @"acquireEnterMs": rel(f.acquireEnterHost),
            @"acquireExitMs": rel(f.acquireExitHost),
            @"backpressureWaitMs": @(f.backpressureWaitMs),
            @"gameCB": CBToDict(f.gameCB, origin),
            @"hasFI": @(f.hasFI),
            @"fiReadyMs": rel(f.fiReadyHost),
            @"fiCB": CBToDict(f.fiCB, origin),
            @"genPresent": @{
                @"submitted": @(f.gen.submitted),
                @"presentFrameId": @(f.gen.presentFrameId),
                @"pacerTargetMs": rel(f.gen.pacerTargetTime),
                @"acquireDisplayWaitMs": @(f.gen.acquireDisplayWaitMs),
                @"cb": CBToDict(f.gen.cb, origin),
                @"presentedMs": rel(f.gen.presentedTime)
            },
            @"realPresent": @{
                @"submitted": @(f.real.submitted),
                @"presentFrameId": @(f.real.presentFrameId),
                @"pacerTargetMs": rel(f.real.pacerTargetTime),
                @"acquireDisplayWaitMs": @(f.real.acquireDisplayWaitMs),
                @"cb": CBToDict(f.real.cb, origin),
                @"presentedMs": rel(f.real.presentedTime)
            },
            @"slotLeaseReleasedMs": rel(f.slotLeaseReleasedHost)
        }];
    }

    return @{
        @"schema": @"ufr-pipeline-timeline-v1",
        @"pid": @(getpid()),
        @"snapshotIndex": @(++st.snapshots),
        @"elapsedSeconds": @(elapsedSec),
        @"clockDomain": @"CACurrentMediaTime",
        @"counts": @{
            @"realFramesPresented": @(st.realFramesPresented),
            @"generatedFramesPresented": @(st.generatedFramesPresented),
            @"directFramesPresented": @(st.directFramesPresented),
            @"totalFramesPresented": @(totalPres),
            @"realSourceFps": @(realFps),
            @"generatedFps": @(genFps),
            @"totalPresentedFps": @(totalFps)
        },
        @"limiter": @{
            @"targetFrameRate": @(st.limiter.targetFrameRate),
            @"vSyncCount": @(st.limiter.vSyncCount),
            @"fgProducerLimit": @(st.limiter.fgProducerLimit),
            @"maxInFlight": @(st.limiter.maxInFlight),
            @"pacerLeadPeriods": @(st.limiter.pacerLeadPeriods),
            @"displayLinkPreferredFps": @(st.limiter.displayLinkPreferredFps),
            @"displayLinkRange": @[@(st.limiter.displayLinkMin), @(st.limiter.displayLinkMax), @(st.limiter.displayLinkPref)],
            @"displaySyncEnabled": @(st.limiter.displaySyncEnabled)
        },
        @"summaryMs": @{
            @"mainThreadInterval": st.mainThreadIntervalMs.toDict(),
            @"renderStartToAcquire": st.renderStartToAcquireMs.toDict(),
            @"backpressureWait": st.backpressureWaitMs.toDict(),
            @"acquireToGameCommit": st.acquireToGameCommitMs.toDict(),
            @"gameCommitToScheduled": st.gameCommitToScheduledMs.toDict(),
            @"gameScheduledToGpuStart": st.gameScheduledToGpuStartMs.toDict(),
            @"gameCommitToGpuStart": st.gameCommitToGpuStartMs.toDict(),
            @"gameGpuExec": st.gameGpuExecMs.toDict(),
            @"gameGpuEndToCompleted": st.gameGpuEndToCompletedMs.toDict(),
            @"fiCommitToScheduled": st.fiCommitToScheduledMs.toDict(),
            @"fiCommitToGpuStart": st.fiCommitToGpuStartMs.toDict(),
            @"fiGpuExec": st.fiGpuExecMs.toDict(),
            @"gameGpuEndToFiGpuStart": st.gameGpuEndToFiGpuStartMs.toDict(),
            @"genPacerWait": st.genPacerWaitMs.toDict(),
            @"genAcquireDisplay": st.genAcquireDisplayMs.toDict(),
            @"genCommitToGpuStart": st.genCommitToGpuStartMs.toDict(),
            @"genEventWaitAfterFiGpuEnd": st.genEventWaitAfterFiGpuEndMs.toDict(),
            @"genGpuExec": st.genGpuExecMs.toDict(),
            @"genTargetToActual": st.genTargetToActualMs.toDict(),
            @"realPacerWait": st.realPacerWaitMs.toDict(),
            @"realAcquireDisplay": st.realAcquireDisplayMs.toDict(),
            @"realCommitToGpuStart": st.realCommitToGpuStartMs.toDict(),
            @"realGpuExec": st.realGpuExecMs.toDict(),
            @"prodEndToRealTarget": st.prodEndToRealTargetMs.toDict(),
            @"realTargetToActual": st.realTargetToActualMs.toDict(),
            @"gameGpuEndToSlotLeaseRelease": st.gameGpuEndToSlotLeaseReleaseMs.toDict(),
            @"acquireToSlotLeaseRelease": st.acquireToSlotLeaseReleaseMs.toDict(),
            @"sourceToRealPresented": st.sourceToRealPresentedMs.toDict(),
            @"realPresentedInterval": st.realPresentedIntervalMs.toDict(),
            @"allPresentedInterval": st.allPresentedIntervalMs.toDict()
        },
        @"recentFrames": recent
    };
}

static inline bool WriteStatusFile(NSString* directory = nil) {
    if (!Enabled()) return false;
    NSDictionary* snap = Snapshot();
    if (!snap) return false;
    NSString* dir = directory ?: NSTemporaryDirectory();
    if (!dir.length) return false;
    NSData* json = [NSJSONSerialization dataWithJSONObject:snap options:NSJSONWritingPrettyPrinted error:nil];
    if (!json) return false;
    NSString* path = [dir stringByAppendingPathComponent:@"ufr-pipeline-timeline.json"];
    return [json writeToFile:path options:NSDataWritingAtomic error:nil];
}

static inline void TickFlush(double intervalSeconds = 2.0, NSString* directory = nil) {
    if (!Enabled()) return;
    const double now = CACurrentMediaTime();
    {
        auto& st = State();
        std::lock_guard<std::mutex> lock(st.mutex);
        if (now - st.lastFlushAt < intervalSeconds) return;
        st.lastFlushAt = now;
    }
    WriteStatusFile(directory);
}

} // namespace UFRPipelineTimeline
