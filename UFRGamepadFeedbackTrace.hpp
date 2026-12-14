// Opt-in observation of existing game feedback events.
#pragma once
#include <type_traits>

// Opt-in, bounded observation of existing game events. No event is posted by
// this module and no callback, playing ID or feedback setting is changed.
static void* g_dsFeedbackOriginal[10]{};
static const char* const kUFRFeedbackLabels[] = {
    "AudioAdapter.PostEvent(string)", "AudioAdapter.PostEvent(string,object)",
    "AudioAdapter.PostEvent(string,callback)", "AudioAdapter.PostEvent(string,object,callback)",
    "AudioAdapter._PostEvent", "AudioUIUtil.PostUIEvent(object)", "AudioUIUtil.PostUIEvent(string)",
    "AkSoundEngine.PostEvent(id,object)", "AkSoundEngine.PostEvent(id,callback)",
    "AkSoundEngine.PostEvent(id,external)"
};
struct UFRFeedbackTraceState {
    std::mutex mutex;
    NSMutableArray* events = nil;
    NSMutableArray* samples = nil;
    NSString* path = nil;
    NSString* startedAtUTC = nil;
    dispatch_source_t timer = nil;
    double started = 0, until = 0, lastSample = -1, lastWrite = -1;
    unsigned capture = 0;
    uint64_t dropped = 0;
};
static std::atomic<UFRFeedbackTraceState*> g_feedbackState{nullptr};
static UFRFeedbackTraceState& ufr_feedback_state()
{
    // Event hooks remain installed until process exit. Keep this one bounded
    // state alive through C++/ARC finalization; later traces replace its arrays.
    static UFRFeedbackTraceState* const state = [] {
        auto* value = new UFRFeedbackTraceState;
        g_feedbackState.store(value, std::memory_order_release);
        return value;
    }();
    return *state;
}
static void ufr_feedback_tick(double now);
static void ufr_feedback_shutdown(void)
{
    g_dsFeedbackTraceActive.store(false, std::memory_order_release);
    auto* state = g_feedbackState.load(std::memory_order_acquire);
    if (!state) return;
    std::lock_guard<std::mutex> lock(state->mutex);
    g_dsFeedbackTraceActive.store(false, std::memory_order_release);
    if (state->timer) dispatch_source_cancel(state->timer);
}
static void ufr_feedback_begin(double now)
{
    if (ufr_runtime_stopping()) return;
    auto& state = ufr_feedback_state();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (ufr_runtime_stopping()) return;
    // A second request cannot erase an active capture.
    if (g_dsFeedbackTraceActive.load(std::memory_order_acquire)) return;
    state.events = [NSMutableArray array]; state.samples = [NSMutableArray array];
    state.started = now; state.until = now + 120; state.lastSample = state.lastWrite = -1;
    state.dropped = 0; ++state.capture;
    NSISO8601DateFormatter* formatter = [[NSISO8601DateFormatter alloc] init];
    state.startedAtUTC = [formatter stringFromDate:[NSDate date]];
    state.path = [NSTemporaryDirectory() stringByAppendingPathComponent:
                  [NSString stringWithFormat:@"ufr-feedback-trace-%d-%u.json", getpid(), state.capture]];
    g_dsFeedbackTracePeak = 0;
    g_dsFeedbackTraceActive.store(true, std::memory_order_release);
    state.timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
    dispatch_source_set_timer(state.timer, dispatch_time(DISPATCH_TIME_NOW, 0), 100 * NSEC_PER_MSEC, 5 * NSEC_PER_MSEC);
    dispatch_source_set_event_handler(state.timer, ^{
        if (ufr_runtime_stopping()) return;
        @autoreleasepool { ufr_feedback_tick(since_start()); }
    });
    dispatch_resume(state.timer);
    ULog("[HID-feedback] 120s read-only capture started; observers=0x%x path=%s",
         g_dsFeedbackObservers.load(), state.path.UTF8String);
}
static void ufr_feedback_event(unsigned slot, double posted, NSString* name, uint32_t event,
                               uint32_t playing)
{
    if (ufr_runtime_stopping()) return;
    auto& state = ufr_feedback_state();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (!g_dsFeedbackTraceActive.load(std::memory_order_acquire) || posted < state.started || posted >= state.until) return;
    if (state.events.count >= 2048) { ++state.dropped; return; }
    [state.events addObject:@{@"t": @(posted - state.started), @"source": @(kUFRFeedbackLabels[slot]),
                             @"name": name ?: @"", @"eventId": @(event), @"playingId": @(playing)}];
}
template<unsigned Slot, typename Event, typename... Args>
static uint32_t ufr_feedback_post(Event event, Args... args)
{
    using Original = uint32_t(*)(Event, Args...);
    auto original = (Original)g_dsFeedbackOriginal[Slot];
    // Read strings while the incoming managed argument is rooted by the caller.
    bool capture = !ufr_runtime_stopping() && g_dsFeedbackTraceActive.load(std::memory_order_acquire);
    double posted = capture ? since_start() : 0;
    NSString* name = nil; uint32_t identifier = 0;
    if (capture) {
        if constexpr (std::is_same_v<Event, Il2CppObject*>) name = ufr_audio_name(event);
        else identifier = event;
    }
    uint32_t playing = original(event, args...);
    if (capture) ufr_feedback_event(Slot, posted, name, identifier, playing);
    return playing;
}
static void ufr_feedback_tick(double now)
{
    if (ufr_runtime_stopping()) return;
    auto& state = ufr_feedback_state();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (!g_dsFeedbackTraceActive.load(std::memory_order_acquire)) return;
    bool finished = now >= state.until;
    if (state.lastSample < 0 || now - state.lastSample >= .095 || finished) {
        state.lastSample = now;
        if (state.samples.count < 1265) {
            uint64_t input = g_dsInputSnapshot.load(std::memory_order_acquire);
            uint64_t cross = g_dsCrossSnapshot.load(std::memory_order_acquire);
            bool motion, adaptive, focused;
            { std::lock_guard<std::mutex> guard(g_dsMutex);
              motion = g_dsRequests.motion; adaptive = g_dsRequests.adaptive; focused = g_dsRequests.focused; }
            [state.samples addObject:@{@"t": @(now - state.started), @"buttons": @(g_dsPhysicalButtons.load()),
                @"L2": @(uint8_t(input >> 8)), @"R2": @(uint8_t(input)), @"crossPresses": @(uint32_t(cross)),
                @"lastCrossPressT": @(cross ? double(cross >> 32) / 1000 - 1 - state.started : -1),
                @"connected": @(g_dsConnected.load()), @"outputReady": @(g_dsOutputReady.load()),
                @"motionSetting": @(motion), @"triggerSetting": @(adaptive), @"focused": @(focused),
                @"motionInitCalls": @(g_dsMotionInitCalls.load()), @"motionInitResult": @(g_dsMotionInitResult.load()),
                @"motionDeviceId": @(g_dsMotionLiveDevice.load()), @"motionHapticEngine": @(g_dsMotionEngine.load()),
                @"motionActiveFrames": @(g_dsMotionActiveFrames.load()), @"motionDispatches": @(g_dsMotionDispatches.load()),
                @"motionPeakSinceSample": @(g_dsFeedbackTracePeak.exchange(0)),
                @"gameRumbleRequests": @(g_dsGameRumble.load()), @"gameTriggerRequests": @(g_dsGameTriggers.load()),
                @"vibrationCapabilityChecks": @(g_dsVibrationCapabilityChecks.load())}];
        }
    }
    if (finished) {
        g_dsFeedbackTraceActive.store(false, std::memory_order_release);
        if (state.timer) { dispatch_source_cancel(state.timer); state.timer = nil; }
    }
    if (state.lastWrite < 0 || now - state.lastWrite >= 1 || finished) {
        state.lastWrite = now;
        NSDictionary* record = @{@"pid": @(getpid()), @"sourceSHA256": @UFR_BUILD_SOURCE_SHA,
            @"startedAtUTC": state.startedAtUTC, @"startedAtSeconds": @(state.started), @"durationSeconds": @120,
            @"active": @(!finished), @"observers": @(g_dsFeedbackObservers.load()), @"droppedEvents": @(state.dropped),
            @"events": state.events, @"samples": state.samples};
        NSData* data = [NSJSONSerialization dataWithJSONObject:record options:NSJSONWritingPrettyPrinted error:nullptr];
        if (![data writeToFile:state.path atomically:YES]) ULog("[HID-feedback] capture write failed");
    }
    if (finished) ULog("[HID-feedback] capture finished: events=%zu samples=%zu dropped=%llu path=%s",
        (size_t)state.events.count, (size_t)state.samples.count, (unsigned long long)state.dropped, state.path.UTF8String);
}
static const MethodInfo* ufr_feedback_method(Il2CppClass* cls, const char* name,
                                            std::initializer_list<const char*> parameters)
{
    auto typeName = (char*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_get_name");
    auto freeMem = (void(*)(void*))dlsym(RTLD_DEFAULT, "il2cpp_free");
    if (!cls || !typeName || !freeMem) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        uint32_t implementation = 0;
        if (strcmp(f_method_get_name(method), name) || f_method_get_param_count(method) != parameters.size() ||
            !(f_method_get_flags(method, &implementation) & 0x10)) continue;
        char* result = typeName(f_method_get_return_type(method));
        bool match = result && !strcmp(result, "System.UInt32");
        if (result) freeMem(result);
        unsigned index = 0;
        for (const char* expected : parameters) {
            char* actual = typeName(f_method_get_param(method, index++));
            if (!actual || strcmp(actual, expected)) match = false;
            if (actual) freeMem(actual);
        }
        if (match) return method;
    }
    return nullptr;
}
static void ufr_feedback_install()
{
    if (!cfg_integer("UFR_HID_TRACE", 0, 0, 1)) return;
    const char* assembly = "?";
    Il2CppClass* adapter = ufr_find_loaded_class("Beyond.Audio", "AudioAdapter", &assembly);
    Il2CppClass* ui = ufr_find_loaded_class("Beyond.Audio", "AudioUIUtil", &assembly);
    Il2CppClass* engine = ufr_find_loaded_class("", "AkSoundEngine", &assembly);
    using Obj = Il2CppObject*; using MI = const MethodInfo*;
    struct Hook { Il2CppClass* cls; const char* name; std::initializer_list<const char*> params; void* replacement; };
    const Hook hooks[] = {
        {adapter,"PostEvent",{"System.String"},(void*)ufr_feedback_post<0,Obj,MI>},
        {adapter,"PostEvent",{"System.String","System.UInt64"},(void*)ufr_feedback_post<1,Obj,uint64_t,MI>},
        {adapter,"PostEvent",{"System.String","Beyond.Audio.AudioCallbackType","Beyond.Audio.AudioEventCallback","System.Object"},
            (void*)ufr_feedback_post<2,Obj,uint32_t,Obj,Obj,MI>},
        {adapter,"PostEvent",{"System.String","System.UInt64","Beyond.Audio.AudioCallbackType","Beyond.Audio.AudioEventCallback","System.Object"},
            (void*)ufr_feedback_post<3,Obj,uint64_t,uint32_t,Obj,Obj,MI>},
        {adapter,"_PostEvent",{"System.UInt32","System.UInt64","Beyond.Audio.AudioCallbackType","Beyond.Audio.AudioEventCallback","System.Object"},
            (void*)ufr_feedback_post<4,uint32_t,uint64_t,uint32_t,Obj,Obj,MI>},
        {ui,"PostUIEvent",{"System.String","UnityEngine.GameObject"},(void*)ufr_feedback_post<5,Obj,Obj,MI>},
        {ui,"PostUIEvent",{"System.String","System.String"},(void*)ufr_feedback_post<6,Obj,Obj,MI>},
        {engine,"PostEvent",{"System.UInt32","System.UInt64"},(void*)ufr_feedback_post<7,uint32_t,uint64_t,MI>},
        {engine,"PostEvent",{"System.UInt32","System.UInt64","System.UInt32","AkCallbackManager.EventCallback","System.Object"},
            (void*)ufr_feedback_post<8,uint32_t,uint64_t,uint32_t,Obj,Obj,MI>},
        {engine,"PostEvent",{"System.UInt32","System.UInt64","System.UInt32","AkCallbackManager.EventCallback","System.Object","System.UInt32","AkExternalSourceInfoArray","System.UInt32"},
            (void*)ufr_feedback_post<9,uint32_t,uint64_t,uint32_t,Obj,Obj,uint32_t,Obj,uint32_t,MI>}
    };
    for (unsigned i = 0; i < sizeof(hooks)/sizeof(hooks[0]); ++i) {
        const auto& hook = hooks[i];
        const MethodInfo* method = ufr_feedback_method(hook.cls, hook.name, hook.params);
        ufr_gamepad_hook(method, hook.replacement, &g_dsFeedbackOriginal[i], kUFRFeedbackLabels[i]);
        if (g_dsFeedbackOriginal[i]) g_dsFeedbackObservers.fetch_or(1u << i);
    }
    if (g_dsFeedbackObservers.load()) ufr_feedback_begin(since_start());
}
static void ufr_gamepad_feedback_trace()
{
    if (g_dsFeedbackTraceRequested.exchange(false)) {
        if (g_dsFeedbackObservers.load()) ufr_feedback_begin(since_start());
        else ULog("[HID-feedback] observation requires UFR_HID_TRACE=1 at startup");
    }
    if (g_dsFeedbackTraceActive.load(std::memory_order_acquire)) ufr_feedback_tick(since_start());
}
