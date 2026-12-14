#include <cassert>
#include <cstdio>

#define UFR_STREAMING_PROBE_TESTING
#include "../UFRStreamingProbe.hpp"

static void test_io_floor_policy(void)
{
    assert(!ufr_streaming_io_should_write(16, 0, false, 0));
    assert(!ufr_streaming_io_should_write(48, 48, false, 0));
    assert(!ufr_streaming_io_should_write(64, 48, false, 0));
    assert(ufr_streaming_io_should_write(16, 48, false, 0));
    assert(!ufr_streaming_io_should_write(16, 48, true, 16));
    assert(ufr_streaming_io_should_write(32, 48, true, 16));
}

static void test_burst_attribution_and_bounds(void)
{
    UFRStreamingBurstTracker tracker{};
    bool started = false, ended = false;
    UFRStreamingBurstSummary endedSummary{};

    // Idle initial sample (recorded as baseline, no burst)
    UFRStreamingSample s0{};
    s0.uptimeSec = 10.0;
    s0.textureScalarsValid = true;
    s0.uploadCount = 100;
    s0.currentTextureBytes = 500ULL * 1024 * 1024;
    s0.terrainState = 2; // idle
    s0.lodStatus = 0;    // idle
    s0.terrainMode = 2;
    assert(tracker.record(s0, &started, &ended, &endedSummary));
    assert(!started && !ended && !tracker.burstActive);
    assert(tracker.recentSamples.size() == 1);

    // Duplicate idle sample is NOT recorded
    UFRStreamingSample s1 = s0;
    s1.uptimeSec = 11.0;
    assert(!tracker.record(s1, &started, &ended, &endedSummary));
    assert(tracker.recentSamples.size() == 1);

    // Teleport burst starts: terrain streaming + LOD load + texture pending/uploads
    UFRStreamingSample s2 = s1;
    s2.uptimeSec = 12.0;
    s2.terrainState = 1;
    s2.lodStatus = 1;
    s2.pendingLoadCount = 42;
    s2.loadingCount = 8;
    s2.uploadCount = 125;
    s2.currentTextureBytes = 540ULL * 1024 * 1024;
    assert(tracker.record(s2, &started, &ended, &endedSummary));
    assert(started && !ended && tracker.burstActive);

    // Next second: terrain finished (2), LOD load+secondary (3), uploads continue
    UFRStreamingSample s3 = s2;
    s3.uptimeSec = 13.0;
    s3.terrainState = 2;
    s3.lodStatus = 3;
    s3.pendingLoadCount = 12;
    s3.loadingCount = 4;
    s3.uploadCount = 140;
    s3.currentTextureBytes = 610ULL * 1024 * 1024;
    assert(tracker.record(s3, &started, &ended, &endedSummary));
    assert(!started && !ended && tracker.burstActive);

    // Burst ends: all queues idle
    UFRStreamingSample s4 = s3;
    s4.uptimeSec = 14.0;
    s4.terrainState = 2;
    s4.lodStatus = 0;
    s4.pendingLoadCount = 0;
    s4.loadingCount = 0;
    s4.uploadCount = 140;
    s4.currentTextureBytes = 610ULL * 1024 * 1024;
    assert(tracker.record(s4, &started, &ended, &endedSummary));
    assert(!started && ended && !tracker.burstActive);
    assert(endedSummary.activeTicks == 2);
    assert(endedSummary.terrainActiveTicks == 1);
    assert(endedSummary.lodLoadTicks == 2);
    assert(endedSummary.lodSecondaryTicks == 1);
    assert(endedSummary.textureActiveTicks == 2);
    assert(endedSummary.peakPending == 42);
    assert(endedSummary.peakLoading == 8);
    assert(endedSummary.totalUploads == 40);
    assert(endedSummary.startCurrentTextureBytes == 540ULL * 1024 * 1024);
    assert(endedSummary.endCurrentTextureBytes == 610ULL * 1024 * 1024);
    assert(tracker.recentBursts.size() == 1);

    // Disabled LOD status (4) must NOT count as active
    UFRStreamingSample s5 = s4;
    s5.uptimeSec = 15.0;
    s5.lodStatus = 4;
    assert(tracker.record(s5, &started, &ended, &endedSummary));
    assert(!started && !tracker.burstActive);

    // v2 deep probe: VT pages/retry, TerrainStreamer queues, StreamingSceneV2, and texture count/memory delta
    UFRStreamingSample v1 = s5;
    v1.uptimeSec = 16.0;
    v1.sceneValid = true;
    v1.sceneProgress = 0.42f;
    v1.sceneStatus = 1;
    v1.vtPfPagesSum = 12;
    v1.vtPfPagesMax = 6;
    v1.vtPfRetryBeforePeak = 20;
    v1.vtPfRetryAfterPeak = 14;
    v1.tStrPendAtlasPeak = 9;
    v1.tStrPendSplatPeak = 3;
    v1.streamingTextureCount = 1200;
    v1.currentTextureBytes = 640ULL * 1024 * 1024;
    assert(tracker.record(v1, &started, &ended, &endedSummary));
    assert(started && !ended && tracker.burstActive);

    UFRStreamingSample v2 = v1;
    v2.uptimeSec = 16.2;
    v2.sceneProgress = 1.0f;
    v2.sceneStatus = 0;
    v2.vtPfPagesSum = 0;
    v2.vtPfPagesMax = 0;
    v2.vtPfRetryBeforePeak = 0;
    v2.vtPfRetryAfterPeak = 0;
    v2.tStrPendAtlasPeak = 0;
    v2.tStrPendSplatPeak = 0;
    v2.streamingTextureCount = 1200;
    v2.currentTextureBytes = 640ULL * 1024 * 1024;
    assert(tracker.record(v2, &started, &ended, &endedSummary));
    assert(!started && ended && !tracker.burstActive);
    assert(endedSummary.vtActiveTicks == 1);
    assert(endedSummary.vtRetryTicks == 1);
    assert(endedSummary.vtPagesTotal == 12);
    assert(endedSummary.vtPagesPeakPerFrame == 6);
    assert(endedSummary.vtRetryPeak == 20);
    assert(endedSummary.tStrActiveTicks == 1);
    assert(endedSummary.tStrPendAtlasPeak == 9);
    assert(endedSummary.tStrPendSplatPeak == 3);
    assert(endedSummary.sceneActiveTicks == 1);
    assert(endedSummary.sceneMinProgress < 0.43f && endedSummary.sceneMinProgress > 0.41f);
    assert(endedSummary.textureActiveTicks == 1);
    assert(endedSummary.endTextureCount == 1200);

    // Ring buffer bounds check
    for (int i = 0; i < 200; ++i) {
        UFRStreamingSample active{};
        active.uptimeSec = 20.0 + i * 2.0;
        active.terrainState = 1;
        tracker.record(active);
        UFRStreamingSample idle{};
        idle.uptimeSec = 21.0 + i * 2.0;
        idle.terrainState = 2;
        tracker.record(idle);
    }
    assert(tracker.recentSamples.size() == UFRStreamingBurstTracker::kMaxRecentSamples);
    assert(tracker.recentBursts.size() == UFRStreamingBurstTracker::kMaxRecentBursts);
}

int main(void)
{
    test_io_floor_policy();
    test_burst_attribution_and_bounds();
    std::puts("PASS: streaming_probe_tests");
    return 0;
}
