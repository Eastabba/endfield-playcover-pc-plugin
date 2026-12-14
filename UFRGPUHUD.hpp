// Main-thread GPU status HUD and bounded presentation state.
#pragma once
#include "UFRCPPControl.hpp"
#include "tools/UFRFrameGenController.hpp"

#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <time.h>

// Optional CPU-only overlay. Include after UFRCPPSpatial.hpp and the runtime
// stop gate. UIKit is already in the game; resolve it without a link dependency.
struct UFRGPUHUDObservation {
    uint64_t generation = 0, completed = 0;
    double lastProgress = -INFINITY;
    bool observedSuccess = false;
};
static NSString* ufr_gpu_hud_text(NSDictionary* status, double now, UFRGPUHUDObservation& seen)
{
    if (!status) { seen = {}; return @"MetalFX: OFF\nFrame generation: OFF"; }
    uint64_t generation = [status[@"generation"] unsignedLongLongValue];
    NSNumber* successful = status[@"successfulFXCompleted"];
    uint64_t completed = [successful isKindOfClass:[NSNumber class]]
        ? successful.unsignedLongLongValue : [status[@"completed"] unsignedLongLongValue];
    uint64_t errors = [status[@"errors"] unsignedLongLongValue];
    bool failed = errors != 0 || [status[@"failed"] boolValue];
    bool requested = [status[@"active"] boolValue] && ![status[@"stopping"] boolValue];
    bool nativePath = [status[@"lastObservedPath"] isEqual:@"native-pass-through"];
    bool transitionPath = [status[@"lastObservedPath"] isEqual:@"transition-pass-through"];
    bool unsupportedPath = [status[@"lastObservedPath"] isEqual:@"unsupported-pass-through"];
    uint64_t nativeSequence = [status[@"lastNativeCandidateFrameSequence"] unsignedLongLongValue];
    uint64_t passThroughSequence = std::max(nativeSequence, [status[@"lastTransitionCandidateFrameSequence"] unsignedLongLongValue]);
    passThroughSequence = std::max(passThroughSequence, [status[@"lastUnsupportedCandidateFrameSequence"] unsignedLongLongValue]);
    bool afterNative = !passThroughSequence || [status[@"lastSuccessfulFXCompletedFrameSequence"] unsignedLongLongValue] > passThroughSequence;
    if (generation != seen.generation || completed < seen.completed) {
        seen = {}; seen.generation = generation; seen.completed = completed;
    } else if (completed > seen.completed) {
        seen.completed = completed;
        if (!failed && requested && !nativePath && !transitionPath && !unsupportedPath && afterNative && std::isfinite(now)) {
            seen.lastProgress = now; seen.observedSuccess = true;
        }
    }
    if (nativePath || transitionPath || unsupportedPath) { seen.lastProgress = -INFINITY; seen.observedSuccess = false; }
    bool active = requested && !failed && !nativePath && !transitionPath && !unsupportedPath && afterNative && seen.observedSuccess && std::isfinite(now) &&
        now >= seen.lastProgress && now - seen.lastProgress <= 2.0;
    NSString* state = failed ? @"OFF (error)" : (requested && unsupportedPath ? @"PAUSED (unsupported path; requested ON)" :
        (requested && transitionPath ? @"PAUSED (transition; requested ON)" :
        (requested && nativePath ? @"PAUSED (native path; requested ON)" :
        (active ? @"ACTIVE (requested ON)" : (requested ? @"PENDING (requested ON)" : @"OFF")))));
    NSString* dimensions = active ? @"\n2016x1260 -> 3024x1890" : @"";
    return [NSString stringWithFormat:@"MetalFX: %@%@\nFX completed: %llu  reuse: %llu\nFrame generation: OFF",
        state, dimensions, (unsigned long long)completed, [status[@"reuse"] unsignedLongLongValue]];
}

static double ufr_gpu_hud_monotonic()
{
    struct timespec t{};
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) return NAN;
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}
static bool ufr_gpu_hud_has(id object, const char* name)
{ return object && [object respondsToSelector:sel_registerName(name)]; }
static id ufr_gpu_hud_object(id object, const char* name)
{ return ((id (*)(id, SEL))objc_msgSend)(object, sel_registerName(name)); }
static void ufr_gpu_hud_set_object(id object, const char* name, id value)
{ ((void (*)(id, SEL, id))objc_msgSend)(object, sel_registerName(name), value); }
static void ufr_gpu_hud_set_bool(id object, const char* name, BOOL value)
{ ((void (*)(id, SEL, BOOL))objc_msgSend)(object, sel_registerName(name), value); }

struct UFRGPUHUDState {
    __strong id label = nil;
    __weak id window = nil;
    dispatch_source_t timer = nil;
    UFRGPUHUDObservation observation;
};
static id ufr_gpu_hud_existing_window()
{
    Class application = objc_lookUpClass("UIApplication"), screenClass = objc_lookUpClass("UIScreen");
    if (!ufr_gpu_hud_has(application, "sharedApplication") || !ufr_gpu_hud_has(screenClass, "mainScreen")) return nil;
    id app = ufr_gpu_hud_object(application, "sharedApplication");
    id mainScreen = ufr_gpu_hud_object(screenClass, "mainScreen");
    if (!ufr_gpu_hud_has(app, "connectedScenes")) return nil;
    id scenes = ufr_gpu_hud_object(app, "connectedScenes");
    id fallback = nil;
    for (id scene in scenes) {
        if (!ufr_gpu_hud_has(scene, "activationState") || !ufr_gpu_hud_has(scene, "windows") ||
            ((NSInteger (*)(id, SEL))objc_msgSend)(scene, sel_registerName("activationState")) != 0) continue;
        for (id window in ufr_gpu_hud_object(scene, "windows")) {
            if (!ufr_gpu_hud_has(window, "isHidden") || !ufr_gpu_hud_has(window, "alpha") ||
                !ufr_gpu_hud_has(window, "windowLevel") || !ufr_gpu_hud_has(window, "screen") ||
                !ufr_gpu_hud_has(window, "rootViewController") || !ufr_gpu_hud_has(window, "bounds") ||
                !ufr_gpu_hud_has(window, "addSubview:") || !ufr_gpu_hud_has(window, "isKeyWindow")) continue;
            if (((BOOL (*)(id, SEL))objc_msgSend)(window, sel_registerName("isHidden")) ||
                ((CGFloat (*)(id, SEL))objc_msgSend)(window, sel_registerName("alpha")) <= 0 ||
                ((CGFloat (*)(id, SEL))objc_msgSend)(window, sel_registerName("windowLevel")) != 0 ||
                ufr_gpu_hud_object(window, "screen") != mainScreen ||
                !ufr_gpu_hud_object(window, "rootViewController")) continue;
            if (((BOOL (*)(id, SEL))objc_msgSend)(window, sel_registerName("isKeyWindow"))) return window;
            if (!fallback) fallback = window;
        }
    }
    return fallback;
}
static void ufr_gpu_hud_tick(UFRGPUHUDState* state)
{
    // Late callbacks must not touch UIKit, Foundation status, or framework
    // objects after the host begins teardown. Cancel the one source only.
    if (ufr_runtime_stopping()) { if (state->timer) dispatch_source_cancel(state->timer); return; }
    if (![NSThread isMainThread]) return;
    @autoreleasepool {
        @try {
            id window = ufr_gpu_hud_existing_window();
            if (!window) {
                if (state->label) ufr_gpu_hud_set_bool(state->label, "setHidden:", YES);
                return;
            }
            if (!state->label) {
                Class labelClass = objc_lookUpClass("UILabel");
                const char* required[] = {"setText:", "setFrame:", "setHidden:", "setUserInteractionEnabled:", "setNumberOfLines:",
                    "setAutoresizingMask:", "removeFromSuperview"};
                if (!labelClass) return;
                for (const char* selector : required)
                    if (!class_getInstanceMethod(labelClass, sel_registerName(selector))) return;
                id label = [[labelClass alloc] init];
                if (!label) return;
                ufr_gpu_hud_set_bool(label, "setUserInteractionEnabled:", NO);
                ((void (*)(id, SEL, NSInteger))objc_msgSend)(label, sel_registerName("setNumberOfLines:"), 0);
                ((void (*)(id, SEL, NSUInteger))objc_msgSend)(label, sel_registerName("setAutoresizingMask:"), (1u << 1) | (1u << 5));
                if (ufr_gpu_hud_has(label, "setAccessibilityElementsHidden:"))
                    ufr_gpu_hud_set_bool(label, "setAccessibilityElementsHidden:", YES);
                Class fontClass = objc_lookUpClass("UIFont"), colorClass = objc_lookUpClass("UIColor");
                if (ufr_gpu_hud_has(label, "setFont:") && ufr_gpu_hud_has(fontClass, "systemFontOfSize:"))
                    ufr_gpu_hud_set_object(label, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(fontClass, sel_registerName("systemFontOfSize:"), 12));
                if (ufr_gpu_hud_has(label, "setTextColor:") && ufr_gpu_hud_has(colorClass, "whiteColor"))
                    ufr_gpu_hud_set_object(label, "setTextColor:", ufr_gpu_hud_object(colorClass, "whiteColor"));
                if (ufr_gpu_hud_has(label, "setBackgroundColor:") && ufr_gpu_hud_has(colorClass, "colorWithWhite:alpha:"))
                    ufr_gpu_hud_set_object(label, "setBackgroundColor:", ((id (*)(id, SEL, CGFloat, CGFloat))objc_msgSend)(colorClass, sel_registerName("colorWithWhite:alpha:"), 0, 0.65));
                state->label = label;
            }
            if (state->window != window) {
                ((void (*)(id, SEL))objc_msgSend)(state->label, sel_registerName("removeFromSuperview"));
                ufr_gpu_hud_set_object(window, "addSubview:", state->label); state->window = window;
            }
            CGRect bounds = ((CGRect (*)(id, SEL))objc_msgSend)(window, sel_registerName("bounds"));
            CGFloat width = std::max((CGFloat)0, std::min((CGFloat)380, bounds.size.width - 24));
            CGFloat height = std::max((CGFloat)0, std::min((CGFloat)118, bounds.size.height - 68));
            CGRect frame = CGRectMake(bounds.origin.x + 12, bounds.origin.y + 56, width, height);
            ((void (*)(id, SEL, CGRect))objc_msgSend)(state->label, sel_registerName("setFrame:"), frame);
            NSString* text=ufr_gpu_hud_text(ufr_cpp_spatial_continuous_status(), ufr_gpu_hud_monotonic(), state->observation);
#if defined(UFR_GAME_FG_BRIDGE_API)
            NSString* fg=UFRGameFrameBridgeV1::HUDText();
            if(fg)text=[text stringByReplacingOccurrencesOfString:@"Frame generation: OFF" withString:fg];
#endif
            ufr_gpu_hud_set_object(state->label, "setText:",text);
            ufr_gpu_hud_set_bool(state->label, "setHidden:", width < 160 || height < 60);
        } @catch (NSException*) {
            // An unavailable UI surface is optional; never make the game fail.
            state->observation = {};
            if (!ufr_runtime_stopping() && state->label) {
                @try {
                    ufr_gpu_hud_set_object(state->label, "setText:", @"MetalFX: status unavailable\nFrame generation: OFF");
                    ufr_gpu_hud_set_bool(state->label, "setHidden:", YES);
                } @catch (__unused NSException* exception) { }
            }
            if (state->timer) dispatch_source_cancel(state->timer);
        }
    }
}
static void ufr_gpu_hud_start()
{
    if (ufr_runtime_stopping() || (!ufr_cpp_control_requested("hud") &&
        !UFRFrameGenControllerV1::RuntimeConfig::HUDEnabled())) return;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        dispatch_async(dispatch_get_main_queue(), ^{
            if (ufr_runtime_stopping()) return;
            // Intentionally process-lived: atexit must not destruct UIKit state.
            auto* state = new UFRGPUHUDState;
            state->timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
            if (!state->timer) { delete state; return; }
            dispatch_source_set_timer(state->timer, dispatch_time(DISPATCH_TIME_NOW, 0), 500 * NSEC_PER_MSEC, 50 * NSEC_PER_MSEC);
            dispatch_source_set_event_handler(state->timer, ^{ ufr_gpu_hud_tick(state); });
            dispatch_resume(state->timer);
        });
    });
}
