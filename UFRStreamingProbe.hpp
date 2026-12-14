// Read-only streaming and resource-residency probe state.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>

// Official Unity QualitySettings PC streaming IO floor + deep 5Hz streaming
// telemetry probe covering Texture2D, StreamingSceneV2, HGLODStreamingSystem,
// V2 HGTerrainStreamer queues, and V2 HGAdaptiveVT::ProcessFeedback page/retry
// execution counters.

struct UFRStreamingIOConfig {
    bool boostEnabled = true;
    int32_t maxFileIORequests = 48;     // DesktopSettings.ini: 48 (iOS MobileSettings.ini: 16)
    int32_t asyncUploadTimeSlice = 8;   // ms/frame (iOS default typically 2)
    int32_t asyncUploadBufferSize = 64; // MB (iOS default typically 4-16)
    int32_t renderersPerFrame = 1024;   // Unity default: 512
};

struct UFRStreamingIOSettingState {
    const char* name = nullptr;
    int32_t desired = 0;
    bool available = false;
    bool baselineCaptured = false;
    int32_t baseline = 0;
    int32_t lastRead = 0;
    bool accepted = false;
    bool rejected = false;
    int32_t rejectedValue = 0;
    uint64_t writes = 0;
};

struct UFRStreamingSample {
    double uptimeSec = 0.0;
    // Unity Texture scalars
    uint64_t streamingTextureCount = 0;
    int64_t streamingTextureCountDelta = 0;
    uint64_t pendingLoadCount = 0;
    uint64_t loadingCount = 0;
    uint64_t uploadCount = 0;
    int64_t uploadDelta = 0;
    uint64_t currentTextureBytes = 0;
    int64_t currentTextureBytesDelta = 0;
    uint64_t desiredTextureBytes = 0;
    uint64_t targetTextureBytes = 0;
    bool textureScalarsValid = false;
    // Managed / icall streaming states
    int32_t terrainState = -1;       // HGTerrainManager::QueryTerrainStreamingState (0=off, 1=streaming, 2=idle)
    int32_t lodStatus = -1;          // HGLODStreamingSystem::QueryLODStreamingStatus (0=idle, bit0=load, bit1=secondary, 4=disabled)
    int32_t terrainV3Enabled = -1;
    int32_t terrainMode = -1;
    int32_t hasAnyTerrain = -1;
    // StreamingSceneV2
    bool sceneValid = false;
    float sceneProgress = -1.0f;
    int32_t sceneStatus = -1;
    int32_t sceneMode = -1;
    // V2 HGAdaptiveVT::ProcessFeedback job (0x108a31e4) per-window deltas/peaks
    uint32_t vtPfCalls = 0;
    uint32_t vtPfFeedbackHits = 0;
    uint32_t vtPfAllSplatsZero = 0;
    uint32_t vtPfFbNzFrames = 0;
    uint32_t vtPfFbNzPxMax = 0;
    int32_t vtPfFbMipMin = -1;
    int32_t vtPfFbMipMax = -1;
    int32_t vtBaseMip = -1;
    int32_t vtCenterSectorLvl = -1;
    uint32_t vtPfClearHits = 0;
    uint32_t vtPfPagesSum = 0;
    uint32_t vtPfPagesMax = 0;
    uint32_t vtPfNonZeroFrames = 0;
    uint32_t vtPfRetryBeforePeak = 0;
    uint32_t vtPfRetryAfterPeak = 0;
    uint32_t vtPfRetryAfterLast = 0;
    uint32_t vtPfDirtyPeak = 0;
    int32_t vtCamX = 0;
    int32_t vtCamZ = 0;
    // V2 HGTerrainStreamer::Update (0x1087f10c) per-window peaks
    uint32_t tStrCalls = 0;
    uint32_t tStrPendSplatPeak = 0;
    uint32_t tStrInFlightSplatPeak = 0;
    uint32_t tStrPendAtlasPeak = 0;
    uint32_t tStrInFlightAtlasPeak = 0;
    uint32_t tStrCompletedPeak = 0;
};

struct UFRStreamingBurstSummary {
    double startSec = 0.0;
    double endSec = 0.0;
    uint32_t activeTicks = 0;
    uint32_t terrainActiveTicks = 0;
    uint32_t vtActiveTicks = 0;
    uint32_t vtRetryTicks = 0;
    uint32_t tStrActiveTicks = 0;
    uint32_t sceneActiveTicks = 0;
    uint32_t lodLoadTicks = 0;
    uint32_t lodSecondaryTicks = 0;
    uint32_t textureActiveTicks = 0;
    uint32_t vtPagesTotal = 0;
    uint32_t vtPagesPeakPerFrame = 0;
    uint32_t vtRetryPeak = 0;
    uint32_t tStrPendAtlasPeak = 0;
    uint32_t tStrPendSplatPeak = 0;
    float sceneMinProgress = 1.0f;
    uint64_t peakPending = 0;
    uint64_t peakLoading = 0;
    uint64_t totalUploads = 0;
    uint64_t startCurrentTextureBytes = 0;
    uint64_t endCurrentTextureBytes = 0;
    uint64_t startTextureCount = 0;
    uint64_t endTextureCount = 0;
    int32_t terrainMode = -1;
};

static inline bool ufr_streaming_io_should_write(int32_t current, int32_t desired,
                                                 bool rejected, int32_t rejectedValue)
{
    if (desired <= 0) return false;
    if (current >= desired) return false;
    if (rejected && rejectedValue == current) return false;
    return true;
}

static inline bool ufr_streaming_texture_active(const UFRStreamingSample& s)
{
    if (!s.textureScalarsValid) return false;
    constexpr int64_t kMemDeltaThreshold = 4LL * 1024LL * 1024LL;
    return s.pendingLoadCount > 0 || s.loadingCount > 0 || s.uploadDelta > 0 ||
           s.streamingTextureCountDelta != 0 ||
           s.currentTextureBytesDelta >= kMemDeltaThreshold ||
           s.currentTextureBytesDelta <= -kMemDeltaThreshold;
}

static inline bool ufr_streaming_vt_active(const UFRStreamingSample& s)
{
    return s.vtPfPagesSum > 0 || s.vtPfRetryBeforePeak > 0 || s.vtPfRetryAfterPeak > 0;
}

static inline bool ufr_streaming_tstr_active(const UFRStreamingSample& s)
{
    return s.terrainState == 1 ||
           s.tStrPendSplatPeak > 0 || s.tStrInFlightSplatPeak > 0 ||
           s.tStrPendAtlasPeak > 0 || s.tStrInFlightAtlasPeak > 0 ||
           s.tStrCompletedPeak > 0;
}

static inline bool ufr_streaming_scene_active(const UFRStreamingSample& s)
{
    if (!s.sceneValid) return false;
    return s.sceneStatus > 0 || (s.sceneProgress >= 0.0f && s.sceneProgress < 0.999f);
}

static inline bool ufr_streaming_terrain_active(const UFRStreamingSample& s)
{
    return s.terrainState == 1 || ufr_streaming_vt_active(s) || ufr_streaming_tstr_active(s);
}

static inline bool ufr_streaming_lod_load_active(const UFRStreamingSample& s)
{
    return s.lodStatus >= 0 && (s.lodStatus & 1) != 0;
}

static inline bool ufr_streaming_lod_secondary_active(const UFRStreamingSample& s)
{
    return s.lodStatus >= 0 && (s.lodStatus & 2) != 0;
}

static inline bool ufr_streaming_sample_is_active(const UFRStreamingSample& s)
{
    return ufr_streaming_texture_active(s) ||
           ufr_streaming_terrain_active(s) ||
           ufr_streaming_scene_active(s) ||
           ufr_streaming_lod_load_active(s) ||
           ufr_streaming_lod_secondary_active(s);
}

static inline bool ufr_streaming_sample_changed(const UFRStreamingSample& prev,
                                                const UFRStreamingSample& cur)
{
    return prev.terrainState != cur.terrainState ||
           prev.lodStatus != cur.lodStatus ||
           prev.terrainV3Enabled != cur.terrainV3Enabled ||
           prev.terrainMode != cur.terrainMode ||
           prev.hasAnyTerrain != cur.hasAnyTerrain ||
           prev.sceneValid != cur.sceneValid ||
           prev.sceneStatus != cur.sceneStatus ||
           prev.pendingLoadCount != cur.pendingLoadCount ||
           prev.loadingCount != cur.loadingCount ||
           (prev.vtPfAllSplatsZero > 0) != (cur.vtPfAllSplatsZero > 0) ||
           (prev.vtPfFbNzFrames > 0) != (cur.vtPfFbNzFrames > 0) ||
           cur.vtPfClearHits > 0 ||
           ufr_streaming_sample_is_active(prev) != ufr_streaming_sample_is_active(cur);
}

struct UFRStreamingBurstTracker {
    static constexpr size_t kMaxRecentSamples = 300;
    static constexpr size_t kMaxRecentBursts = 24;

    bool hasPrev = false;
    UFRStreamingSample prev{};
    bool burstActive = false;
    UFRStreamingBurstSummary currentBurst{};
    std::deque<UFRStreamingSample> recentSamples;
    std::deque<UFRStreamingBurstSummary> recentBursts;
    uint64_t totalTicks = 0;

    bool record(UFRStreamingSample sample, bool* burstStartedOut = nullptr,
                bool* burstEndedOut = nullptr, UFRStreamingBurstSummary* endedBurstOut = nullptr)
    {
        if (burstStartedOut) *burstStartedOut = false;
        if (burstEndedOut) *burstEndedOut = false;
        ++totalTicks;
        if (hasPrev && sample.textureScalarsValid && prev.textureScalarsValid) {
            sample.uploadDelta = sample.uploadCount >= prev.uploadCount
                ? (int64_t)(sample.uploadCount - prev.uploadCount) : 0;
            sample.streamingTextureCountDelta =
                (int64_t)sample.streamingTextureCount - (int64_t)prev.streamingTextureCount;
            sample.currentTextureBytesDelta =
                (int64_t)sample.currentTextureBytes - (int64_t)prev.currentTextureBytes;
        } else {
            sample.uploadDelta = 0;
            sample.streamingTextureCountDelta = 0;
            sample.currentTextureBytesDelta = 0;
        }

        const bool active = ufr_streaming_sample_is_active(sample);
        const bool interesting = !hasPrev || active || ufr_streaming_sample_changed(prev, sample);

        if (active) {
            if (!burstActive) {
                burstActive = true;
                currentBurst = {};
                currentBurst.startSec = sample.uptimeSec;
                currentBurst.startCurrentTextureBytes = sample.currentTextureBytes;
                currentBurst.startTextureCount = sample.streamingTextureCount;
                currentBurst.sceneMinProgress = 1.0f;
                currentBurst.terrainMode = sample.terrainMode;
                if (burstStartedOut) *burstStartedOut = true;
            }
            currentBurst.endSec = sample.uptimeSec;
            ++currentBurst.activeTicks;
            if (ufr_streaming_terrain_active(sample)) ++currentBurst.terrainActiveTicks;
            if (ufr_streaming_vt_active(sample)) ++currentBurst.vtActiveTicks;
            if (sample.vtPfRetryBeforePeak > 0 || sample.vtPfRetryAfterPeak > 0)
                ++currentBurst.vtRetryTicks;
            if (ufr_streaming_tstr_active(sample)) ++currentBurst.tStrActiveTicks;
            if (ufr_streaming_scene_active(sample)) ++currentBurst.sceneActiveTicks;
            if (ufr_streaming_lod_load_active(sample)) ++currentBurst.lodLoadTicks;
            if (ufr_streaming_lod_secondary_active(sample)) ++currentBurst.lodSecondaryTicks;
            if (ufr_streaming_texture_active(sample)) ++currentBurst.textureActiveTicks;
            currentBurst.vtPagesTotal += sample.vtPfPagesSum;
            if (sample.vtPfPagesMax > currentBurst.vtPagesPeakPerFrame)
                currentBurst.vtPagesPeakPerFrame = sample.vtPfPagesMax;
            uint32_t rPeak = std::max(sample.vtPfRetryBeforePeak, sample.vtPfRetryAfterPeak);
            if (rPeak > currentBurst.vtRetryPeak) currentBurst.vtRetryPeak = rPeak;
            if (sample.tStrPendAtlasPeak > currentBurst.tStrPendAtlasPeak)
                currentBurst.tStrPendAtlasPeak = sample.tStrPendAtlasPeak;
            if (sample.tStrPendSplatPeak > currentBurst.tStrPendSplatPeak)
                currentBurst.tStrPendSplatPeak = sample.tStrPendSplatPeak;
            if (sample.sceneValid && sample.sceneProgress >= 0.0f &&
                sample.sceneProgress < currentBurst.sceneMinProgress) {
                currentBurst.sceneMinProgress = sample.sceneProgress;
            }
            if (sample.pendingLoadCount > currentBurst.peakPending) currentBurst.peakPending = sample.pendingLoadCount;
            if (sample.loadingCount > currentBurst.peakLoading) currentBurst.peakLoading = sample.loadingCount;
            if (sample.uploadDelta > 0) currentBurst.totalUploads += (uint64_t)sample.uploadDelta;
            currentBurst.endCurrentTextureBytes = sample.currentTextureBytes;
            currentBurst.endTextureCount = sample.streamingTextureCount;
            if (sample.terrainMode >= 0) currentBurst.terrainMode = sample.terrainMode;
        } else if (burstActive) {
            currentBurst.endSec = sample.uptimeSec;
            currentBurst.endCurrentTextureBytes = sample.currentTextureBytes;
            currentBurst.endTextureCount = sample.streamingTextureCount;
            if (endedBurstOut) *endedBurstOut = currentBurst;
            if (burstEndedOut) *burstEndedOut = true;
            recentBursts.push_back(currentBurst);
            while (recentBursts.size() > kMaxRecentBursts) recentBursts.pop_front();
            burstActive = false;
        }

        if (interesting) {
            recentSamples.push_back(sample);
            while (recentSamples.size() > kMaxRecentSamples) recentSamples.pop_front();
        }
        prev = sample;
        hasPrev = true;
        return interesting;
    }
};

#ifndef UFR_STREAMING_PROBE_TESTING

struct UFRStreamingIOSettingRuntime {
    UFRStreamingIOSettingState state;
    const MethodInfo* getter = nullptr;
    const MethodInfo* setter = nullptr;
};

static bool g_streamingProbeReady = false;
static bool g_streamingProbeEnabled = true;
static UFRStreamingIOConfig g_streamingIOConfig{};
static UFRStreamingIOSettingRuntime g_streamingIOSettings[4] = {};
static const MethodInfo* g_streamingPersistentBufferGetter = nullptr;
static const MethodInfo* g_streamingMipmapsActiveGetter = nullptr;
static const MethodInfo* g_streamingMipmapsBudgetGetter = nullptr;
static const MethodInfo* g_streamingMipmapsMaxReductionGetter = nullptr;
static const MethodInfo* g_streamingTexCountGetter = nullptr;
static const MethodInfo* g_streamingTexPendingGetter = nullptr;
static const MethodInfo* g_streamingTexLoadingGetter = nullptr;
static const MethodInfo* g_streamingTexUploadGetter = nullptr;
static const MethodInfo* g_streamingTexCurrentMemGetter = nullptr;
static const MethodInfo* g_streamingTexDesiredMemGetter = nullptr;
static const MethodInfo* g_streamingTexTargetMemGetter = nullptr;

using UFRStreamingIcallI32 = int32_t (*)(void);
using UFRStreamingIcallU8 = uint8_t (*)(void);
static UFRStreamingIcallI32 g_icallQueryTerrainStreamingState = nullptr;
static UFRStreamingIcallI32 g_icallQueryLODStreamingStatus = nullptr;
static UFRStreamingIcallU8 g_icallGetEnableTerrainV3 = nullptr;
static UFRStreamingIcallI32 g_icallGetTerrainMode = nullptr;
static UFRStreamingIcallU8 g_icallHasAnyTerrain = nullptr;

static UFRStreamingBurstTracker g_streamingBurstTracker{};
static double g_streamingProbeLastWriteSec = -100.0;
static double g_streamingProbeLastActiveLogSec = -100.0;
static bool g_streamingIcallsResolvedTerrain = false;
static bool g_streamingIcallsResolvedTerrainV3 = false;
static bool g_streamingIcallsResolvedLOD = false;
static dispatch_source_t g_streamingProbeTimer = nullptr;

// Lock-free native telemetry hooks (1.7.2 UUID- and prologue-verified).
static void* g_origV2PfJob = nullptr;
static void* g_origV2StreamerUpdate = nullptr;
static bool g_v2PfHookInstalled = false;
static bool g_v2StreamerHookInstalled = false;

static std::atomic<uint32_t> g_vtPfWinCalls{0};
static std::atomic<uint32_t> g_vtPfWinFeedbackHits{0};
static std::atomic<uint32_t> g_vtPfWinAllSplatsZero{0};
static std::atomic<uint32_t> g_vtPfWinFbNzFrames{0};
static std::atomic<uint32_t> g_vtPfWinFbNzPxMax{0};
static std::atomic<int32_t> g_vtPfWinFbMipMin{999};
static std::atomic<int32_t> g_vtPfWinFbMipMax{-1};
static std::atomic<int32_t> g_vtPfLastBaseMip{-1};
static std::atomic<uint32_t> g_vtPfWinClearHits{0};
static std::atomic<uint32_t> g_vtPfWinPagesSum{0};
static std::atomic<uint32_t> g_vtPfWinPagesMax{0};
static std::atomic<uint32_t> g_vtPfWinNonZeroFrames{0};
static std::atomic<uint32_t> g_vtPfWinRetryBeforePeak{0};
static std::atomic<uint32_t> g_vtPfWinRetryAfterPeak{0};
static std::atomic<uint32_t> g_vtPfLastRetryAfter{0};
static std::atomic<uint32_t> g_vtPfWinDirtyPeak{0};
static std::atomic<int32_t> g_vtPfLastCamX{0};
static std::atomic<int32_t> g_vtPfLastCamZ{0};
static std::atomic<int32_t> g_vtPfLastCenterLvl{-1};
static std::atomic<uint64_t> g_vtPfLifetimeCalls{0};
static std::atomic<uint64_t> g_vtPfLifetimePages{0};

static std::atomic<uint32_t> g_tStrWinCalls{0};
static std::atomic<uint32_t> g_tStrWinPendSplatPeak{0};
static std::atomic<uint32_t> g_tStrWinInFlightSplatPeak{0};
static std::atomic<uint32_t> g_tStrWinPendAtlasPeak{0};
static std::atomic<uint32_t> g_tStrWinInFlightAtlasPeak{0};
static std::atomic<uint32_t> g_tStrWinCompletedPeak{0};
static std::atomic<uint64_t> g_tStrLifetimeCalls{0};

static inline void ufr_atomic_max_u32(std::atomic<uint32_t>& target, uint32_t value)
{
    uint32_t cur = target.load(std::memory_order_relaxed);
    while (value > cur && !target.compare_exchange_weak(cur, value, std::memory_order_relaxed)) {}
}

__attribute__((noinline))
static void ufr_hook_v2_pf_job(void* jobData)
{
    auto original = (void(*)(void*))__atomic_load_n(&g_origV2PfJob, __ATOMIC_ACQUIRE);
    if (!original) return;
    void* vtView = nullptr;
    bool hasFeedback = false;
    bool allSplatsZero = false;
    bool clearHit = false;
    uint32_t fbNzPx = 0;
    int32_t fbMipMin = 999;
    int32_t fbMipMax = -1;
    uint32_t retryBefore = 0;
    if (jobData) {
        const auto* jd = (const uint8_t*)jobData;
        auto** words = (void**)jobData;
        void* vtMgr = words[0];
        vtView = words[1];
        const uint32_t* fbPtr = (const uint32_t*)words[6];
        hasFeedback = fbPtr != nullptr;
        allSplatsZero = (*(const uint8_t*)(jd + 0x20)) == 0;
        if (vtMgr) g_vtPfLastBaseMip.store(*(const int32_t*)((const uint8_t*)vtMgr + 0x4), std::memory_order_relaxed);
        g_vtPfLastCamX.store(*(const int32_t*)(jd + 0x10), std::memory_order_relaxed);
        g_vtPfLastCamZ.store(*(const int32_t*)(jd + 0x14), std::memory_order_relaxed);
        if (vtView) {
            const auto* v = (const uint8_t*)vtView;
            uint64_t r = *(const uint64_t*)(v + 0x2c0);
            retryBefore = r > 0xffffffffu ? 0xffffffffu : (uint32_t)r;
            clearHit = (*(const uint8_t*)(v + 0x47c)) != 0;
            if (fbPtr) {
                int32_t fbW = *(const int32_t*)(v + 0x4c);
                int32_t fbH = *(const int32_t*)(v + 0x50);
                if (fbW > 0 && fbH > 0) {
                    uint64_t count = (uint64_t)fbW * (uint64_t)fbH;
                    if (count <= 262144u) {
                        uint32_t nz = 0;
                        for (uint64_t i = 0; i < count; ++i) {
                            uint32_t px = fbPtr[i];
                            if (px != 0u) {
                                ++nz;
                                int32_t m = (int32_t)((px >> 24) & 0x7fu);
                                if (m <= 8) {
                                    if (m < fbMipMin) fbMipMin = m;
                                    if (m > fbMipMax) fbMipMax = m;
                                }
                            }
                        }
                        fbNzPx = nz;
                    }
                }
            }
        }
    }
    original(jobData);
    g_vtPfWinCalls.fetch_add(1, std::memory_order_relaxed);
    g_vtPfLifetimeCalls.fetch_add(1, std::memory_order_relaxed);
    if (hasFeedback) g_vtPfWinFeedbackHits.fetch_add(1, std::memory_order_relaxed);
    if (allSplatsZero) g_vtPfWinAllSplatsZero.fetch_add(1, std::memory_order_relaxed);
    if (clearHit) g_vtPfWinClearHits.fetch_add(1, std::memory_order_relaxed);
    if (fbNzPx > 0) {
        g_vtPfWinFbNzFrames.fetch_add(1, std::memory_order_relaxed);
        ufr_atomic_max_u32(g_vtPfWinFbNzPxMax, fbNzPx);
        if (fbMipMax >= 0) {
            int32_t curMin = g_vtPfWinFbMipMin.load(std::memory_order_relaxed);
            while (fbMipMin < curMin && !g_vtPfWinFbMipMin.compare_exchange_weak(curMin, fbMipMin, std::memory_order_relaxed)) {}
            int32_t curMax = g_vtPfWinFbMipMax.load(std::memory_order_relaxed);
            while (fbMipMax > curMax && !g_vtPfWinFbMipMax.compare_exchange_weak(curMax, fbMipMax, std::memory_order_relaxed)) {}
        }
    }
    ufr_atomic_max_u32(g_vtPfWinRetryBeforePeak, retryBefore);
    if (vtView) {
        const auto* v = (const uint8_t*)vtView;
        uint32_t pages = *(const uint32_t*)(v + 0x28c);
        uint64_t rAfter64 = *(const uint64_t*)(v + 0x2c0);
        uint32_t retryAfter = rAfter64 > 0xffffffffu ? 0xffffffffu : (uint32_t)rAfter64;
        uint32_t dirty = *(const uint32_t*)(v + 0x2d4);
        const uint32_t* indMap = *(const uint32_t* const*)(v + 0x1a0);
        if (indMap) {
            uint32_t ctrEntry = indMap[8 * 16 + 8];
            int32_t ctrLvl = ctrEntry ? (int32_t)((ctrEntry >> 20) & 0x3ffu) : -1;
            g_vtPfLastCenterLvl.store(ctrLvl, std::memory_order_relaxed);
        }
        g_vtPfWinPagesSum.fetch_add(pages, std::memory_order_relaxed);
        g_vtPfLifetimePages.fetch_add(pages, std::memory_order_relaxed);
        if (pages > 0) g_vtPfWinNonZeroFrames.fetch_add(1, std::memory_order_relaxed);
        ufr_atomic_max_u32(g_vtPfWinPagesMax, pages);
        ufr_atomic_max_u32(g_vtPfWinRetryAfterPeak, retryAfter);
        g_vtPfLastRetryAfter.store(retryAfter, std::memory_order_relaxed);
        ufr_atomic_max_u32(g_vtPfWinDirtyPeak, dirty);
    }
}

__attribute__((noinline))
static void ufr_hook_v2_streamer_update(void* streamer)
{
    auto original = (void(*)(void*))__atomic_load_n(&g_origV2StreamerUpdate, __ATOMIC_ACQUIRE);
    if (!original) return;
    uint32_t pendSplatBefore = 0;
    uint32_t pendAtlasBefore = 0;
    if (streamer) {
        const auto* s = (const uint8_t*)streamer;
        uint64_t ps = *(const uint64_t*)(s + 0x70);
        uint64_t pa = *(const uint64_t*)(s + 0xd0);
        pendSplatBefore = ps > 0xffffffffu ? 0xffffffffu : (uint32_t)ps;
        pendAtlasBefore = pa > 0xffffffffu ? 0xffffffffu : (uint32_t)pa;
    }
    original(streamer);
    g_tStrWinCalls.fetch_add(1, std::memory_order_relaxed);
    g_tStrLifetimeCalls.fetch_add(1, std::memory_order_relaxed);
    ufr_atomic_max_u32(g_tStrWinPendSplatPeak, pendSplatBefore);
    ufr_atomic_max_u32(g_tStrWinPendAtlasPeak, pendAtlasBefore);
    if (streamer) {
        const auto* s = (const uint8_t*)streamer;
        uint64_t ps = *(const uint64_t*)(s + 0x70);
        uint64_t fs = *(const uint64_t*)(s + 0xa0);
        uint64_t pa = *(const uint64_t*)(s + 0xd0);
        uint64_t fa = *(const uint64_t*)(s + 0x100);
        uint64_t comp = *(const uint64_t*)(s + 0x168);
        ufr_atomic_max_u32(g_tStrWinPendSplatPeak, ps > 0xffffffffu ? 0xffffffffu : (uint32_t)ps);
        ufr_atomic_max_u32(g_tStrWinInFlightSplatPeak, fs > 0xffffffffu ? 0xffffffffu : (uint32_t)fs);
        ufr_atomic_max_u32(g_tStrWinPendAtlasPeak, pa > 0xffffffffu ? 0xffffffffu : (uint32_t)pa);
        ufr_atomic_max_u32(g_tStrWinInFlightAtlasPeak, fa > 0xffffffffu ? 0xffffffffu : (uint32_t)fa);
        ufr_atomic_max_u32(g_tStrWinCompletedPeak, comp > 0xffffffffu ? 0xffffffffu : (uint32_t)comp);
    }
}

static void ufr_streaming_probe_install_native_hooks(void)
{
    if (!g_streamingProbeEnabled) return;
    uintptr_t unityBase = 0;
    const struct mach_header* header = ufr_terrain_vt_find_unity_image(unityBase);
    uint8_t uuid[16] = {};
    if (!header || !ufr_terrain_vt_read_image_uuid(header, uuid)) return;
    const UFRTerrainVTProfile* profile = ufr_terrain_vt_find_profile(uuid);
    if (!profile || std::strcmp(profile->version, "1.7.2") != 0) return;

    // Verify exact 4-instruction prologue of V2 ProcessFeedback job (0x108a31e4)
    static constexpr uint32_t kPfPrologue[4] = {0xa9be4ff4u, 0xa9017bfdu, 0x910043fdu, 0xaa0003f3u};
    auto* pfAddr = (uint32_t*)(unityBase + 0x108a31e4u);
    if (std::memcmp(pfAddr, kPfPrologue, sizeof(kPfPrologue)) == 0) {
        g_v2PfHookInstalled = ufr_trace_entry(pfAddr, (void*)ufr_hook_v2_pf_job,
                                              &g_origV2PfJob, "HGTerrainV2.ProcessFeedbackJob (probe)");
    }

    // Verify exact 4-instruction prologue of V2 HGTerrainStreamer::Update (0x1087f10c)
    static constexpr uint32_t kStrPrologue[4] = {0xd10443ffu, 0xa90b6ffcu, 0xa90c67fau, 0xa90d5ff8u};
    auto* strAddr = (uint32_t*)(unityBase + 0x1087f10cu);
    if (std::memcmp(strAddr, kStrPrologue, sizeof(kStrPrologue)) == 0) {
        g_v2StreamerHookInstalled = ufr_trace_entry(strAddr, (void*)ufr_hook_v2_streamer_update,
                                                    &g_origV2StreamerUpdate, "HGTerrainStreamerV2.Update (probe)");
    }
}

static void ufr_streaming_probe_try_resolve_icalls(void)
{
    if (g_streamingIcallsResolvedTerrain && g_streamingIcallsResolvedTerrainV3 &&
        g_streamingIcallsResolvedLOD)
        return;
    auto resolveIcall = (void* (*)(const char*))dlsym(RTLD_DEFAULT, "il2cpp_resolve_icall");
    if (!resolveIcall) return;
    const char* assembly = "?";
    if (!g_streamingIcallsResolvedTerrain &&
        ufr_find_loaded_class("UnityEngine.HyperGryph", "HGTerrainManager", &assembly)) {
        g_icallQueryTerrainStreamingState = (UFRStreamingIcallI32)resolveIcall(
            "UnityEngine.HyperGryph.HGTerrainManager::QueryTerrainStreamingState()");
        g_streamingIcallsResolvedTerrain = true;
    }
    if (!g_streamingIcallsResolvedTerrainV3 &&
        ufr_find_loaded_class("UnityEngine.HyperGryph", "HGTerrainManagerV3", &assembly)) {
        g_icallGetEnableTerrainV3 = (UFRStreamingIcallU8)resolveIcall(
            "UnityEngine.HyperGryph.HGTerrainManagerV3::GetEnableTerrainV3()");
        g_icallGetTerrainMode = (UFRStreamingIcallI32)resolveIcall(
            "UnityEngine.HyperGryph.HGTerrainManagerV3::GetTerrainMode()");
        g_icallHasAnyTerrain = (UFRStreamingIcallU8)resolveIcall(
            "UnityEngine.HyperGryph.HGTerrainManagerV3::HasAnyTerrain()");
        g_streamingIcallsResolvedTerrainV3 = true;
    }
    if (!g_streamingIcallsResolvedLOD &&
        ufr_find_loaded_class("UnityEngine.HyperGryph", "HGLODStreamingSystem", &assembly)) {
        g_icallQueryLODStreamingStatus = (UFRStreamingIcallI32)resolveIcall(
            "UnityEngine.HyperGryph.HGLODStreamingSystem::QueryLODStreamingStatus()");
        g_streamingIcallsResolvedLOD = true;
    }
}

static UFRStreamingIOConfig ufr_streaming_io_load_config(void)
{
    UFRStreamingIOConfig cfg{};
    cfg.boostEnabled = !cfg_observe() && cfg_integer("UFR_STREAMING_IO_BOOST", 1, 0, 1) != 0;
    cfg.maxFileIORequests = cfg_integer("UFR_STREAMING_MAX_IO_REQUESTS", 48, 0, 1024);
    cfg.asyncUploadTimeSlice = cfg_integer("UFR_ASYNC_UPLOAD_TIME_SLICE", 8, 0, 33);
    cfg.asyncUploadBufferSize = cfg_integer("UFR_ASYNC_UPLOAD_BUFFER_MB", 64, 0, 512);
    cfg.renderersPerFrame = cfg_integer("UFR_STREAMING_RENDERERS_PER_FRAME", 1024, 0, 8192);
    return cfg;
}

static bool ufr_streaming_io_apply_one(UFRStreamingIOSettingRuntime& item, bool allowWrite)
{
    if (!item.getter) return false;
    int32_t current = 0;
    if (!ufr_texture_read(item.getter, current)) return false;
    item.state.available = true;
    if (!item.state.baselineCaptured) {
        item.state.baseline = current;
        item.state.baselineCaptured = true;
    }
    item.state.lastRead = current;
    if (!allowWrite || !item.setter) {
        item.state.accepted = item.state.desired <= 0 || current >= item.state.desired;
        return false;
    }
    if (!ufr_streaming_io_should_write(current, item.state.desired,
                                       item.state.rejected, item.state.rejectedValue)) {
        item.state.accepted = item.state.desired <= 0 || current >= item.state.desired;
        return false;
    }
    int32_t desired = item.state.desired;
    void* args[] = {&desired};
    if (!invoke(item.setter, nullptr, args)) {
        item.state.rejected = true;
        item.state.rejectedValue = current;
        item.state.accepted = false;
        ULog("[STREAM-IO] %s setter failed current=%d desired=%d", item.state.name, current, desired);
        return true;
    }
    ++item.state.writes;
    int32_t actual = current;
    bool readOk = ufr_texture_read(item.getter, actual);
    item.state.lastRead = readOk ? actual : current;
    bool accepted = readOk && actual >= desired;
    item.state.accepted = accepted;
    item.state.rejected = !accepted;
    item.state.rejectedValue = item.state.lastRead;
    ULog("[STREAM-IO] %s before=%d requested=%d actual=%d read=%d accepted=%d",
         item.state.name, current, desired, actual, readOk ? 1 : 0, accepted ? 1 : 0);
    return true;
}

static void ufr_streaming_probe_read_scene(UFRStreamingSample& s)
{
    Il2CppObject* streaming = ufr_scene_lod_streaming_scene();
    if (!streaming) return;
    Il2CppClass* cls = ufr_scene_lod_object_class(streaming);
    if (!cls) return;
    s.sceneValid = true;
    static const MethodInfo* progMethod = nullptr;
    static const MethodInfo* statusMethod = nullptr;
    static const MethodInfo* modeMethod = nullptr;
    if (!progMethod) progMethod = ufr_scene_lod_find_method(cls, "get_streamingProgress", 0, 12);
    if (!statusMethod) statusMethod = ufr_scene_lod_find_method(cls, "QueryStreamingStatus", 0, -1);
    if (!modeMethod) modeMethod = ufr_scene_lod_find_method(cls, "get_streamingMode", 0, -1);
    bool ok = false;
    if (progMethod) {
        Il2CppObject* boxed = ufr_scene_lod_invoke(progMethod, streaming, {}, ok);
        if (ok && boxed && f_object_unbox) {
            float v = *(const float*)f_object_unbox(boxed);
            if (std::isfinite(v)) s.sceneProgress = v;
        }
    }
    if (statusMethod) {
        Il2CppObject* boxed = ufr_scene_lod_invoke(statusMethod, streaming, {}, ok);
        if (ok && boxed && f_object_unbox) s.sceneStatus = *(const int32_t*)f_object_unbox(boxed);
    }
    if (modeMethod) {
        Il2CppObject* boxed = ufr_scene_lod_invoke(modeMethod, streaming, {}, ok);
        if (ok && boxed && f_object_unbox) s.sceneMode = *(const int32_t*)f_object_unbox(boxed);
    }
}

static UFRStreamingSample ufr_streaming_probe_capture_sample(void)
{
    UFRStreamingSample s{};
    s.uptimeSec = since_start();
    bool ok = true;
    ok &= ufr_texture_read(g_streamingTexCountGetter, s.streamingTextureCount);
    ok &= ufr_texture_read(g_streamingTexPendingGetter, s.pendingLoadCount);
    ok &= ufr_texture_read(g_streamingTexLoadingGetter, s.loadingCount);
    ok &= ufr_texture_read(g_streamingTexUploadGetter, s.uploadCount);
    ufr_texture_read(g_streamingTexCurrentMemGetter, s.currentTextureBytes);
    ufr_texture_read(g_streamingTexDesiredMemGetter, s.desiredTextureBytes);
    ufr_texture_read(g_streamingTexTargetMemGetter, s.targetTextureBytes);
    s.textureScalarsValid = ok;
    if (g_icallQueryTerrainStreamingState) s.terrainState = g_icallQueryTerrainStreamingState();
    if (g_icallQueryLODStreamingStatus) s.lodStatus = g_icallQueryLODStreamingStatus();
    if (g_icallGetEnableTerrainV3) s.terrainV3Enabled = g_icallGetEnableTerrainV3() ? 1 : 0;
    if (g_icallGetTerrainMode) s.terrainMode = g_icallGetTerrainMode();
    if (g_icallHasAnyTerrain) s.hasAnyTerrain = g_icallHasAnyTerrain() ? 1 : 0;

    ufr_streaming_probe_read_scene(s);

    // Drain per-window native hook counters atomically
    s.vtPfCalls = g_vtPfWinCalls.exchange(0, std::memory_order_relaxed);
    s.vtPfFeedbackHits = g_vtPfWinFeedbackHits.exchange(0, std::memory_order_relaxed);
    s.vtPfAllSplatsZero = g_vtPfWinAllSplatsZero.exchange(0, std::memory_order_relaxed);
    s.vtPfFbNzFrames = g_vtPfWinFbNzFrames.exchange(0, std::memory_order_relaxed);
    s.vtPfFbNzPxMax = g_vtPfWinFbNzPxMax.exchange(0, std::memory_order_relaxed);
    int32_t mMin = g_vtPfWinFbMipMin.exchange(999, std::memory_order_relaxed);
    int32_t mMax = g_vtPfWinFbMipMax.exchange(-1, std::memory_order_relaxed);
    s.vtPfFbMipMin = mMax >= 0 ? mMin : -1;
    s.vtPfFbMipMax = mMax;
    s.vtBaseMip = g_vtPfLastBaseMip.load(std::memory_order_relaxed);
    s.vtCenterSectorLvl = g_vtPfLastCenterLvl.load(std::memory_order_relaxed);
    s.vtPfClearHits = g_vtPfWinClearHits.exchange(0, std::memory_order_relaxed);
    s.vtPfPagesSum = g_vtPfWinPagesSum.exchange(0, std::memory_order_relaxed);
    s.vtPfPagesMax = g_vtPfWinPagesMax.exchange(0, std::memory_order_relaxed);
    s.vtPfNonZeroFrames = g_vtPfWinNonZeroFrames.exchange(0, std::memory_order_relaxed);
    s.vtPfRetryBeforePeak = g_vtPfWinRetryBeforePeak.exchange(0, std::memory_order_relaxed);
    s.vtPfRetryAfterPeak = g_vtPfWinRetryAfterPeak.exchange(0, std::memory_order_relaxed);
    s.vtPfRetryAfterLast = g_vtPfLastRetryAfter.load(std::memory_order_relaxed);
    s.vtPfDirtyPeak = g_vtPfWinDirtyPeak.exchange(0, std::memory_order_relaxed);
    s.vtCamX = g_vtPfLastCamX.load(std::memory_order_relaxed);
    s.vtCamZ = g_vtPfLastCamZ.load(std::memory_order_relaxed);

    s.tStrCalls = g_tStrWinCalls.exchange(0, std::memory_order_relaxed);
    s.tStrPendSplatPeak = g_tStrWinPendSplatPeak.exchange(0, std::memory_order_relaxed);
    s.tStrInFlightSplatPeak = g_tStrWinInFlightSplatPeak.exchange(0, std::memory_order_relaxed);
    s.tStrPendAtlasPeak = g_tStrWinPendAtlasPeak.exchange(0, std::memory_order_relaxed);
    s.tStrInFlightAtlasPeak = g_tStrWinInFlightAtlasPeak.exchange(0, std::memory_order_relaxed);
    s.tStrCompletedPeak = g_tStrWinCompletedPeak.exchange(0, std::memory_order_relaxed);
    return s;
}

static NSDictionary* ufr_streaming_sample_to_dict(const UFRStreamingSample& s)
{
    return @{
        @"t": @(std::round(s.uptimeSec * 100.0) / 100.0),
        @"active": @(ufr_streaming_sample_is_active(s)),
        @"terrainState": @(s.terrainState),
        @"lodStatus": @(s.lodStatus),
        @"v3": @(s.terrainV3Enabled),
        @"sceneValid": @(s.sceneValid),
        @"sceneProg": @(std::round((double)s.sceneProgress * 1000.0) / 1000.0),
        @"sceneStatus": @(s.sceneStatus),
        @"sceneMode": @(s.sceneMode),
        @"vtCalls": @(s.vtPfCalls),
        @"vtFb": @(s.vtPfFeedbackHits),
        @"vtSplat0": @(s.vtPfAllSplatsZero),
        @"vtFbNz": @(s.vtPfFbNzFrames),
        @"vtFbPx": @(s.vtPfFbNzPxMax),
        @"vtMipMin": @(s.vtPfFbMipMin),
        @"vtMipMax": @(s.vtPfFbMipMax),
        @"vtBaseMip": @(s.vtBaseMip),
        @"vtCtrLvl": @(s.vtCenterSectorLvl),
        @"vtClr": @(s.vtPfClearHits),
        @"vtCamX": @(s.vtCamX),
        @"vtCamZ": @(s.vtCamZ),
        @"vtPagesSum": @(s.vtPfPagesSum),
        @"vtPagesMax": @(s.vtPfPagesMax),
        @"vtNzFrames": @(s.vtPfNonZeroFrames),
        @"vtRetryBef": @(s.vtPfRetryBeforePeak),
        @"vtRetryAft": @(s.vtPfRetryAfterPeak),
        @"vtDirty": @(s.vtPfDirtyPeak),
        @"tStrCalls": @(s.tStrCalls),
        @"tStrPSplat": @(s.tStrPendSplatPeak),
        @"tStrFSplat": @(s.tStrInFlightSplatPeak),
        @"tStrPAtlas": @(s.tStrPendAtlasPeak),
        @"tStrFAtlas": @(s.tStrInFlightAtlasPeak),
        @"tStrComp": @(s.tStrCompletedPeak),
        @"texCount": @(s.streamingTextureCount),
        @"texDelta": @(s.streamingTextureCountDelta),
        @"pending": @(s.pendingLoadCount),
        @"loading": @(s.loadingCount),
        @"upDelta": @(s.uploadDelta),
        @"curMB": @(std::round((double)s.currentTextureBytes / (1024.0 * 1024.0) * 10.0) / 10.0),
        @"desMB": @(std::round((double)s.desiredTextureBytes / (1024.0 * 1024.0) * 10.0) / 10.0),
    };
}

static NSDictionary* ufr_streaming_burst_to_dict(const UFRStreamingBurstSummary& b)
{
    double duration = std::max(0.0, b.endSec - b.startSec);
    return @{
        @"startSec": @(std::round(b.startSec * 100.0) / 100.0),
        @"endSec": @(std::round(b.endSec * 100.0) / 100.0),
        @"durationSec": @(std::round(duration * 100.0) / 100.0),
        @"activeTicks": @(b.activeTicks),
        @"vtActiveTicks": @(b.vtActiveTicks),
        @"vtRetryTicks": @(b.vtRetryTicks),
        @"vtPagesTotal": @(b.vtPagesTotal),
        @"vtPagesPeakPerFrame": @(b.vtPagesPeakPerFrame),
        @"vtRetryPeak": @(b.vtRetryPeak),
        @"tStrActiveTicks": @(b.tStrActiveTicks),
        @"tStrPendAtlasPeak": @(b.tStrPendAtlasPeak),
        @"tStrPendSplatPeak": @(b.tStrPendSplatPeak),
        @"sceneActiveTicks": @(b.sceneActiveTicks),
        @"sceneMinProgress": @(std::round((double)b.sceneMinProgress * 1000.0) / 1000.0),
        @"lodLoadTicks": @(b.lodLoadTicks),
        @"textureActiveTicks": @(b.textureActiveTicks),
        @"peakPending": @(b.peakPending),
        @"totalUploads": @(b.totalUploads),
        @"startCurMB": @(std::round((double)b.startCurrentTextureBytes / (1024.0 * 1024.0) * 10.0) / 10.0),
        @"endCurMB": @(std::round((double)b.endCurrentTextureBytes / (1024.0 * 1024.0) * 10.0) / 10.0),
        @"startTexCount": @(b.startTextureCount),
        @"endTexCount": @(b.endTextureCount),
    };
}

static void ufr_streaming_probe_write_status(const UFRStreamingSample& latest)
{
    NSMutableDictionary* ioDict = [NSMutableDictionary dictionary];
    for (const auto& item : g_streamingIOSettings) {
        if (!item.state.name) continue;
        ioDict[@(item.state.name)] = @{
            @"available": @(item.state.available),
            @"baselineCaptured": @(item.state.baselineCaptured),
            @"baseline": @(item.state.baseline),
            @"desired": @(item.state.desired),
            @"current": @(item.state.lastRead),
            @"accepted": @(item.state.accepted),
            @"rejected": @(item.state.rejected),
            @"writes": @(item.state.writes),
        };
    }

    NSMutableDictionary* qualityDict = [NSMutableDictionary dictionary];
    bool persistent = false;
    if (ufr_texture_read(g_streamingPersistentBufferGetter, persistent))
        qualityDict[@"asyncUploadPersistentBuffer"] = @(persistent);
    bool mipActive = false;
    if (ufr_texture_read(g_streamingMipmapsActiveGetter, mipActive))
        qualityDict[@"streamingMipmapsActive"] = @(mipActive);
    float mipBudget = 0.0f;
    if (ufr_texture_read(g_streamingMipmapsBudgetGetter, mipBudget) && std::isfinite(mipBudget))
        qualityDict[@"streamingMipmapsMemoryBudget"] = @(mipBudget);
    int32_t mipRed = 0;
    if (ufr_texture_read(g_streamingMipmapsMaxReductionGetter, mipRed))
        qualityDict[@"streamingMipmapsMaxLevelReduction"] = @(mipRed);

    NSMutableArray* samplesArr = [NSMutableArray arrayWithCapacity:g_streamingBurstTracker.recentSamples.size()];
    for (const auto& s : g_streamingBurstTracker.recentSamples) {
        [samplesArr addObject:ufr_streaming_sample_to_dict(s)];
    }
    NSMutableArray* burstsArr = [NSMutableArray arrayWithCapacity:g_streamingBurstTracker.recentBursts.size()];
    for (const auto& b : g_streamingBurstTracker.recentBursts) {
        [burstsArr addObject:ufr_streaming_burst_to_dict(b)];
    }

    NSDictionary* payload = @{
        @"schema": @"ufr-streaming-probe-v2",
        @"pid": @(getpid()),
        @"sourceSHA256": @UFR_BUILD_SOURCE_SHA,
        @"timeUTC": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]],
        @"boostEnabled": @(g_streamingIOConfig.boostEnabled),
        @"sampleRateHz": @(5),
        @"nativeHooks": @{
            @"v2ProcessFeedbackJob": @(g_v2PfHookInstalled),
            @"v2StreamerUpdate": @(g_v2StreamerHookInstalled),
            @"vtPfLifetimeCalls": @(g_vtPfLifetimeCalls.load(std::memory_order_relaxed)),
            @"vtPfLifetimePages": @(g_vtPfLifetimePages.load(std::memory_order_relaxed)),
            @"vtSectorSortCalls": @(g_ufrTerrainVTSectorSortCalls.load(std::memory_order_relaxed)),
            @"tStrLifetimeCalls": @(g_tStrLifetimeCalls.load(std::memory_order_relaxed)),
        },
        @"icalls": @{
            @"queryTerrainStreamingState": @(g_icallQueryTerrainStreamingState != nullptr),
            @"queryLODStreamingStatus": @(g_icallQueryLODStreamingStatus != nullptr),
            @"getEnableTerrainV3": @(g_icallGetEnableTerrainV3 != nullptr),
            @"getTerrainMode": @(g_icallGetTerrainMode != nullptr),
            @"hasAnyTerrain": @(g_icallHasAnyTerrain != nullptr),
        },
        @"ioSettings": ioDict,
        @"qualitySnapshot": qualityDict,
        @"totalTicks": @(g_streamingBurstTracker.totalTicks),
        @"burstActive": @(g_streamingBurstTracker.burstActive),
        @"latest": ufr_streaming_sample_to_dict(latest),
        @"currentBurst": g_streamingBurstTracker.burstActive
            ? ufr_streaming_burst_to_dict(g_streamingBurstTracker.currentBurst)
            : (id)[NSNull null],
        @"recentBursts": burstsArr,
        @"recentSamples": samplesArr,
    };
    NSData* data = [NSJSONSerialization dataWithJSONObject:payload
                                                   options:NSJSONWritingPrettyPrinted
                                                     error:nullptr];
    if (!data) return;
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-streaming-probe.status.json"];
    [data writeToFile:path atomically:YES];
    g_streamingProbeLastWriteSec = latest.uptimeSec;
}

static void ufr_streaming_probe_sample_once(bool forceWrite = false)
{
    if (!g_streamingProbeReady || !g_streamingProbeEnabled || ufr_runtime_stopping()) return;
    ufr_streaming_probe_try_resolve_icalls();

    UFRStreamingSample sample = ufr_streaming_probe_capture_sample();
    bool burstStarted = false;
    bool burstEnded = false;
    UFRStreamingBurstSummary endedBurst{};
    bool interesting = g_streamingBurstTracker.record(sample, &burstStarted, &burstEnded, &endedBurst);

    const bool active = ufr_streaming_sample_is_active(sample);
    if (burstStarted || (active && (sample.uptimeSec - g_streamingProbeLastActiveLogSec) >= 0.45)) {
        g_streamingProbeLastActiveLogSec = sample.uptimeSec;
        ULog("[STREAM-PROBE] t=%.2fs scene=(%d,st=%d,p=%.3f) vt=(c=%u,fb=%u,s0=%u,fbNz=%u/%u,mip=%d..%d,ctr=%d,cam=%d,%d,clr=%u,pg=%u,max=%u,rB=%u,rA=%u) "
             "tStr=(pS=%u,fS=%u,pA=%u,fA=%u,st=%d) tex=(n=%llu,dn=%lld,mb=%.1f,p=%llu,u=%lld)",
             sample.uptimeSec, sample.sceneValid ? 1 : 0, sample.sceneStatus, sample.sceneProgress,
             sample.vtPfCalls, sample.vtPfFeedbackHits, sample.vtPfAllSplatsZero,
             sample.vtPfFbNzFrames, sample.vtPfFbNzPxMax,
             sample.vtPfFbMipMin, sample.vtPfFbMipMax, sample.vtCenterSectorLvl,
             sample.vtCamX, sample.vtCamZ, sample.vtPfClearHits,
             sample.vtPfPagesSum, sample.vtPfPagesMax,
             sample.vtPfRetryBeforePeak, sample.vtPfRetryAfterPeak,
             sample.tStrPendSplatPeak, sample.tStrInFlightSplatPeak,
             sample.tStrPendAtlasPeak, sample.tStrInFlightAtlasPeak, sample.terrainState,
             (unsigned long long)sample.streamingTextureCount,
             (long long)sample.streamingTextureCountDelta,
             (double)sample.currentTextureBytes / (1024.0 * 1024.0),
             (unsigned long long)sample.pendingLoadCount,
             (long long)sample.uploadDelta);
    } else if (burstEnded) {
        ULog("[STREAM-PROBE] burst_end dur=%.2fs ticks=%u vtTicks=%u(pg=%u,max=%u,rTicks=%u,rPeak=%u) "
             "tStrTicks=%u(pA=%u,pS=%u) sceneTicks=%u(minP=%.3f) texTicks=%u(n=%llu->%llu,mb=%.1f->%.1f)",
             std::max(0.0, endedBurst.endSec - endedBurst.startSec),
             endedBurst.activeTicks, endedBurst.vtActiveTicks,
             endedBurst.vtPagesTotal, endedBurst.vtPagesPeakPerFrame,
             endedBurst.vtRetryTicks, endedBurst.vtRetryPeak,
             endedBurst.tStrActiveTicks, endedBurst.tStrPendAtlasPeak, endedBurst.tStrPendSplatPeak,
             endedBurst.sceneActiveTicks, endedBurst.sceneMinProgress,
             endedBurst.textureActiveTicks,
             (unsigned long long)endedBurst.startTextureCount,
             (unsigned long long)endedBurst.endTextureCount,
             (double)endedBurst.startCurrentTextureBytes / (1024.0 * 1024.0),
             (double)endedBurst.endCurrentTextureBytes / (1024.0 * 1024.0));
    }

    if (forceWrite || burstEnded ||
        (interesting && (sample.uptimeSec - g_streamingProbeLastWriteSec) >= 1.0) ||
        (sample.uptimeSec - g_streamingProbeLastWriteSec) >= 5.0) {
        ufr_streaming_probe_write_status(sample);
    }
}

static void ufr_streaming_probe_initialize(void)
{
    if (g_streamingProbeReady) return;
    g_streamingProbeEnabled = cfg_integer("UFR_STREAMING_PROBE", 1, 0, 1) != 0;
    g_streamingIOConfig = ufr_streaming_io_load_config();
    if (!g_streamingProbeEnabled && !g_streamingIOConfig.boostEnabled) return;

    const char* assembly = "?";
    Il2CppClass* quality = ufr_find_loaded_class("UnityEngine", "QualitySettings", &assembly);
    Il2CppClass* texture = ufr_find_loaded_class("UnityEngine", "Texture", &assembly);

    struct SettingSpec { const char* name; int32_t desired; };
    const SettingSpec specs[4] = {
        {"streamingMipmapsMaxFileIORequests", g_streamingIOConfig.maxFileIORequests},
        {"asyncUploadTimeSlice", g_streamingIOConfig.asyncUploadTimeSlice},
        {"asyncUploadBufferSize", g_streamingIOConfig.asyncUploadBufferSize},
        {"streamingMipmapsRenderersPerFrame", g_streamingIOConfig.renderersPerFrame},
    };
    for (int i = 0; i < 4; ++i) {
        auto& item = g_streamingIOSettings[i];
        item = {};
        item.state.name = specs[i].name;
        item.state.desired = specs[i].desired;
        std::string get = std::string("get_") + specs[i].name;
        std::string set = std::string("set_") + specs[i].name;
        item.getter = ufr_texture_method(quality, get.c_str(), 8, false);
        item.setter = ufr_texture_method(quality, set.c_str(), 1, false, 8);
    }

    g_streamingPersistentBufferGetter = ufr_texture_method(quality, "get_asyncUploadPersistentBuffer", 2, false);
    g_streamingMipmapsActiveGetter = ufr_texture_method(quality, "get_streamingMipmapsActive", 2, false);
    g_streamingMipmapsBudgetGetter = ufr_texture_method(quality, "get_streamingMipmapsMemoryBudget", 12, false);
    g_streamingMipmapsMaxReductionGetter = ufr_texture_method(quality, "get_streamingMipmapsMaxLevelReduction", 8, false);

    g_streamingTexCountGetter = ufr_texture_method(texture, "get_streamingTextureCount", 11, false);
    g_streamingTexPendingGetter = ufr_texture_method(texture, "get_streamingTexturePendingLoadCount", 11, false);
    g_streamingTexLoadingGetter = ufr_texture_method(texture, "get_streamingTextureLoadingCount", 11, false);
    g_streamingTexUploadGetter = ufr_texture_method(texture, "get_streamingMipmapUploadCount", 11, false);
    g_streamingTexCurrentMemGetter = ufr_texture_method(texture, "get_currentTextureMemory", 11, false);
    g_streamingTexDesiredMemGetter = ufr_texture_method(texture, "get_desiredTextureMemory", 11, false);
    g_streamingTexTargetMemGetter = ufr_texture_method(texture, "get_targetTextureMemory", 11, false);

    ufr_streaming_probe_try_resolve_icalls();
    ufr_streaming_probe_install_native_hooks();

    g_streamingProbeReady = true;
    for (auto& item : g_streamingIOSettings) {
        ufr_streaming_io_apply_one(item, g_streamingIOConfig.boostEnabled);
    }
    ufr_streaming_probe_sample_once(true);

    if (g_streamingProbeEnabled && !g_streamingProbeTimer) {
        g_streamingProbeTimer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
        dispatch_source_set_timer(g_streamingProbeTimer,
                                  dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC),
                                  200 * NSEC_PER_MSEC, 40 * NSEC_PER_MSEC);
        dispatch_source_set_event_handler(g_streamingProbeTimer, ^{
            if (ufr_runtime_stopping()) return;
            @autoreleasepool { ufr_streaming_probe_sample_once(false); }
        });
        dispatch_resume(g_streamingProbeTimer);
    }

    ULog("[STREAM-PROBE] v2 ready boost=%d hooks=(v2Pf=%d v2Str=%d) "
         "icalls=(terrain=%d lod=%d v3=%d mode=%d hasAny=%d) io=(maxIO=%d slice=%d bufMB=%d renderers=%d)",
         g_streamingIOConfig.boostEnabled ? 1 : 0,
         g_v2PfHookInstalled ? 1 : 0, g_v2StreamerHookInstalled ? 1 : 0,
         g_icallQueryTerrainStreamingState != nullptr,
         g_icallQueryLODStreamingStatus != nullptr,
         g_icallGetEnableTerrainV3 != nullptr,
         g_icallGetTerrainMode != nullptr,
         g_icallHasAnyTerrain != nullptr,
         g_streamingIOSettings[0].state.lastRead,
         g_streamingIOSettings[1].state.lastRead,
         g_streamingIOSettings[2].state.lastRead,
         g_streamingIOSettings[3].state.lastRead);
}

static void ufr_streaming_probe_tick(void)
{
    if (!g_streamingProbeReady) return;
    bool ioChanged = false;
    for (auto& item : g_streamingIOSettings) {
        ioChanged |= ufr_streaming_io_apply_one(item, g_streamingIOConfig.boostEnabled);
    }
    if (ioChanged) ufr_streaming_probe_sample_once(true);
}

#endif
