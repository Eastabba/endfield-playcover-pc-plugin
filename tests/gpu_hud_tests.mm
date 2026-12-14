#import <Foundation/Foundation.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
static std::atomic<bool> stopping{false};
static unsigned statusReads = 0;
static bool ufr_runtime_stopping() { return stopping.load(); }
static NSDictionary* ufr_cpp_spatial_continuous_status() { ++statusReads; return nil; }
#if defined(UFR_GPU_HUD_RED_BASELINE) || !__has_include("../UFRGPUHUD.hpp")
struct UFRGPUHUDObservation {};
static NSString* ufr_gpu_hud_text(NSDictionary*, double, UFRGPUHUDObservation&) { return @"MetalFX: OFF\nFrame generation: OFF"; }
static void ufr_gpu_hud_start() { if (ufr_runtime_stopping()) return; (void)ufr_cpp_spatial_continuous_status(); }
#else
#include "../UFRGPUHUD.hpp"
#endif
static void require(bool ok, const char* message) { if (!ok) { fprintf(stderr, "FAIL: %s\n", message); exit(1); } }
static NSDictionary* snapshot(unsigned long long generation, unsigned long long completed, bool active = true, unsigned errors = 0)
{ return @{ @"generation": @(generation), @"completed": @(completed), @"reuse": @7, @"active": @(active), @"errors": @(errors), @"failed": @(errors != 0), @"stopping": @NO }; }
int main()
{
    @autoreleasepool {
        UFRGPUHUDObservation observation;
        NSString* pending = ufr_gpu_hud_text(snapshot(1, 0), 1.0, observation);
        require([pending containsString:@"PENDING"] && ![pending containsString:@"3024"], "request without completion stays pending without dimensions");
        NSString* active = ufr_gpu_hud_text(snapshot(1, 1), 1.5, observation);
        require([active containsString:@"ACTIVE"] && [active containsString:@"2016x1260"] && [active containsString:@"3024x1890"] && [active containsString:@"reuse: 7"], "fresh successful completion proves actual scaling and counters");
        require([active containsString:@"Frame generation: OFF"] && ![active containsString:@"120"], "frame generation must stay honestly off");
        require([ufr_gpu_hud_text(snapshot(1, 1), 3.6, observation) containsString:@"PENDING"], "frozen completion count cannot remain active");
        require([ufr_gpu_hud_text(snapshot(2, 20), 4, observation) containsString:@"PENDING"], "new generation needs observed progress rather than old counter baseline");
        require([ufr_gpu_hud_text(snapshot(2, 21), 4.5, observation) containsString:@"ACTIVE"], "progress in current generation enables actual state");
        require([ufr_gpu_hud_text(snapshot(2, 22, true, 1), 5, observation) containsString:@"OFF (error)"], "completion errors must suppress active state");
        require(![ufr_gpu_hud_text(snapshot(2, 23, false), 5.5, observation) containsString:@"3024"], "inactive snapshots cannot claim current GPU dimensions");
        require([ufr_gpu_hud_text(nil, 6, observation) isEqualToString:@"MetalFX: OFF\nFrame generation: OFF"], "absent snapshot reports off");
        (void)ufr_gpu_hud_text(snapshot(3, 1), 7, observation);
        require([ufr_gpu_hud_text(snapshot(3, 2), 7.1, observation) containsString:@"ACTIVE"], "menu fixture begins after actual FX progress");
        NSMutableDictionary* menu = [snapshot(3, 2) mutableCopy];
        menu[@"lastObservedPath"] = @"native-pass-through"; menu[@"nativePassThroughCandidates"] = @1;
        NSString* paused = ufr_gpu_hud_text(menu, 7.2, observation);
        require([paused containsString:@"PAUSED (native path"] && ![paused containsString:@"2016x1260"] &&
                [paused containsString:@"Frame generation: OFF"],
                "native menu observations pause FX display even while older FX completions are recent");
        require([ufr_gpu_hud_text(snapshot(3, 2), 7.3, observation) containsString:@"PENDING"],
                "return from native path requires fresh FX completion instead of reviving old active history");
        require([ufr_gpu_hud_text(snapshot(3, 3), 7.4, observation) containsString:@"ACTIVE"],
                "fresh FX GPU progress after returning restores active dimensions");
        NSMutableDictionary* ordered = [snapshot(4, 1) mutableCopy];
        ordered[@"successfulFXCompleted"] = @1; ordered[@"lastSuccessfulFXCompletedFrameSequence"] = @10;
        ordered[@"lastNativeCandidateFrameSequence"] = @0; ordered[@"lastObservedPath"] = @"spatial";
        (void)ufr_gpu_hud_text(ordered, 8, observation);
        ordered[@"completed"] = @2; ordered[@"successfulFXCompleted"] = @2;
        ordered[@"lastSuccessfulFXCompletedFrameSequence"] = @20;
        require([ufr_gpu_hud_text(ordered, 8.1, observation) containsString:@"ACTIVE"], "ordered fixture starts with genuine FX completion progress");
        ordered[@"lastObservedPath"] = @"native-pass-through"; ordered[@"lastNativeCandidateFrameSequence"] = @30;
        (void)ufr_gpu_hud_text(ordered, 8.2, observation);
        ordered[@"lastObservedPath"] = @"spatial"; ordered[@"completed"] = @3;
        ordered[@"successfulFXCompleted"] = @3; ordered[@"lastSuccessfulFXCompletedFrameSequence"] = @21;
        require([ufr_gpu_hud_text(ordered, 8.3, observation) containsString:@"PENDING"],
                "a late pre-menu FX completion cannot reactivate a newer world frame that has not completed");
        ordered[@"completed"] = @4; ordered[@"successfulFXCompleted"] = @4;
        ordered[@"lastSuccessfulFXCompletedFrameSequence"] = @40;
        require([ufr_gpu_hud_text(ordered, 8.4, observation) containsString:@"ACTIVE"],
                "only successful FX completed after the native boundary restores active HUD");
        ordered[@"lastObservedPath"] = @"transition-pass-through";
        ordered[@"lastTransitionCandidateFrameSequence"] = @50;
        NSString* transition = ufr_gpu_hud_text(ordered, 8.5, observation);
        require([transition containsString:@"PAUSED (transition"] && ![transition containsString:@"2016x1260"],
                "a CPU-only unscaled transition must not be labelled native rendering or active MetalFX");
        ordered[@"lastObservedPath"] = @"spatial"; ordered[@"successfulFXCompleted"] = @5;
        ordered[@"lastSuccessfulFXCompletedFrameSequence"] = @41;
        require([ufr_gpu_hud_text(ordered, 8.6, observation) containsString:@"PENDING"],
                "a late FX completion before the transition cannot reactivate the HUD");
        ordered[@"successfulFXCompleted"] = @6; ordered[@"lastSuccessfulFXCompletedFrameSequence"] = @60;
        require([ufr_gpu_hud_text(ordered, 8.7, observation) containsString:@"ACTIVE"],
                "a fresh actual FX completion after the transition restores active dimensions");
        ordered[@"lastObservedPath"] = @"unsupported-pass-through";
        ordered[@"lastUnsupportedCandidateFrameSequence"] = @70;
        NSString* unsupported = ufr_gpu_hud_text(ordered, 8.8, observation);
        require([unsupported containsString:@"PAUSED (unsupported path"] && ![unsupported containsString:@"2016x1260"],
                "an unmodified unknown original path pauses the HUD and claims no native rendering or FX dimensions");
        ordered[@"lastObservedPath"] = @"spatial"; ordered[@"successfulFXCompleted"] = @7;
        ordered[@"lastSuccessfulFXCompletedFrameSequence"] = @61;
        require([ufr_gpu_hud_text(ordered, 8.9, observation) containsString:@"PENDING"],
                "a delayed pre-skip completion cannot falsely reactivate the HUD");
        ordered[@"successfulFXCompleted"] = @8; ordered[@"lastSuccessfulFXCompletedFrameSequence"] = @80;
        require([ufr_gpu_hud_text(ordered, 9.0, observation) containsString:@"ACTIVE"],
                "only genuine FX completion after the unsupported boundary restores active dimensions");
        unsetenv("UFR_GPU_HUD"); ufr_gpu_hud_start();
        require(statusReads == 0, "default off makes no status or UI work");
        setenv("UFR_GPU_HUD", "1", 1); stopping.store(true); ufr_gpu_hud_start();
        require(statusReads == 0, "stop gate blocks initialization");
        puts("PASS: GPU HUD honest CPU state, stale progress, generation reset, errors, default-off and stop gates");
    }
}
