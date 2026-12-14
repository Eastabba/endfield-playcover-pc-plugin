// Wwise controller-audio routing and sink lifecycle integration.
#pragma once

#include <CoreAudio/CoreAudio.h>
#include <dlfcn.h>
#include "UFRWwiseBuildProfile.hpp"
static bool ufr_audio_readable(void* address, size_t size);
static uint16_t ufr_audio_sink_quantum(void* context);
#include "UFRWwiseSpeakerSink.hpp"

// Connect the game-authored Motion and Controller_Speaker buses to their
// physical DualSense endpoints. Preserve Wwise output handles and lifecycle.
static NSString* ufr_audio_name(Il2CppObject* value)
{
    if (!value || !f_string_length || !f_string_chars) return nil;
    int length = f_string_length(value);
    uint16_t* chars = f_string_chars(value);
    if (!chars || length < 1 || length > 256) return nil;
    return [[NSString alloc] initWithCharacters:(const unichar*)chars length:(NSUInteger)length];
}

using UFRAudioAddOutput = bool(*)(Il2CppObject*, uint32_t, uint64_t*, const MethodInfo*);
using UFRAudioGetOutput = uint64_t(*)(Il2CppObject*, uint32_t, const MethodInfo*);
static UFRAudioAddOutput g_audioOriginalAddOutput = nullptr;
static UFRAudioGetOutput g_audioOriginalGetOutput = nullptr;
static std::atomic<uint32_t> g_audioMotionMappedDevice{UINT32_MAX};
static bool g_audioMotionRouteEnabled = false;
static const MethodInfo* g_audioAddMethod = nullptr;
static const MethodInfo* g_audioGetMethod = nullptr;
static const MethodInfo* g_audioRemoveMethod = nullptr;
static bool (*g_audioRemoveOutput)(uint64_t,const MethodInfo*) = nullptr;
static std::atomic<bool> g_audioMotionNeedsStereoUpgrade{false};
static Il2CppObject* (*g_audioStringNew)(const char*) = nullptr;
static bool ufr_audio_select_pc_state();
static uint32_t ufr_audio_controller_device_id(NSInteger player, NSUInteger count)
{
    // GameController can leave playerIndex unset even after the game has
    // selected the sole controller through Rewired. Its Wwise controller sink
    // is still device 1 (Apple player zero + 1). Never guess among multiple
    // controllers; only resolve the verified single-device case.
    if (player < 0 && count == 1) player = 0;
    return player >= 0 && player <= 3 ? uint32_t(player + 1) : UINT32_MAX;
}
static uint32_t ufr_audio_controller_device()
{
    if (!g_dsConnected.load(std::memory_order_acquire)) return UINT32_MAX;
    Class cls = NSClassFromString(@"GCController");
    auto message = (id(*)(id, SEL))objc_msgSend;
    auto get = [message](id object, const char* name)->id {
        SEL selector = sel_registerName(name);
        return [object respondsToSelector:selector] ? message(object, selector) : nil;
    };
    NSArray* controllers = get((id)cls, "controllers");
    if (controllers.count != 1) return UINT32_MAX;
    id controller = controllers.firstObject;
    NSString* category = get(controller, "productCategory");
    if (![category isEqualToString:@"DualSense"]) return UINT32_MAX;
    NSSet* localities = get(get(controller, "haptics"), "supportedLocalities");
    SEL selector = sel_registerName("playerIndex");
    if (!localities.count || ![controller respondsToSelector:selector]) return UINT32_MAX;
    NSInteger player = ((NSInteger(*)(id, SEL))objc_msgSend)(controller, selector);
    if (player < 0 && controllers.count == 1) {
        SEL setter = sel_registerName("setPlayerIndex:");
        if ([controller respondsToSelector:setter]) {
            ((void(*)(id, SEL, NSInteger))objc_msgSend)(controller, setter, 0);
            uint64_t count = ++g_audioPlayerIndexFixes;
            if (count <= 4) ULog("[HID-audio] assigned sole DualSense GCController.playerIndex=0");
        }
    }
    return ufr_audio_controller_device_id(player, controllers.count);
}
static bool ufr_audio_speaker_backend_ready()
{
    return g_audioSpeakerBackendReady.load(std::memory_order_acquire);
}
static bool ufr_audio_speaker_route()
{
    return cfg_hid_speaker() && ufr_audio_speaker_backend_ready() &&
           g_dsConnected.load(std::memory_order_acquire) &&
           g_dsActiveJoystick.load(std::memory_order_acquire) &&
           g_hid.transport == ufrds::Transport::USB && g_audioStringNew;
}
static uint32_t ufr_audio_motion_device(NSString* name, uint32_t native, uint32_t controller)
{
    // Only repair the two observed default/PS4-index-zero requests on a physical
    // DualSense. Other ShareSets and explicit devices keep their original ID.
    return [name isEqualToString:@"Wwise_Motion"] && (native == 0 || native == 0x80000000u) &&
           controller >= 1 && controller <= 4 ? controller : native;
}
static bool ufr_audio_add_output(Il2CppObject* name, uint32_t device, uint64_t* output, const MethodInfo* method)
{
    NSString* shareSet = ufr_audio_name(name);
    if ([shareSet isEqualToString:@"Wwise_Motion"] || [shareSet isEqualToString:@"Controller_Speaker"])
        ufr_audio_select_pc_state();
    bool speaker = [shareSet isEqualToString:@"Controller_Speaker"] && ufr_audio_speaker_route();
    uint32_t controller = g_audioMotionRouteEnabled && g_audioOriginalGetOutput ?
                          ufr_audio_controller_device() : UINT32_MAX;
    uint32_t mapped = ufr_audio_motion_device(shareSet, device, controller);
    Il2CppObject* nativeName = name;
    if (speaker) {
        // iOS Init uniquely binds the authored Speaker bus to No_Output.
        // Request a real instance of that ShareSet, qualified by a private
        // device token. Never copy the unrelated AVAudioEngine aux stream.
        nativeName = g_audioStringNew("No_Output");
        if (!nativeName) return false;
        mapped = kUFRSpeakerSinkDevice;
        ++g_audioSpeakerAddAttempts;
    }
    bool result = g_audioOriginalAddOutput(nativeName, mapped, output, method);
    if (result && mapped != device && [shareSet isEqualToString:@"Wwise_Motion"])
        g_audioMotionMappedDevice = mapped;
    if (speaker) {
        bool created = result && output && *output;
        g_audioSpeakerOutputState.store(created ? 2 : 1, std::memory_order_release);
        if (created) {
            g_audioSpeakerMappedDevice = mapped;
            g_audioSpeakerOutputDevice = mapped;
            g_audioSpeakerOutput.store(*output, std::memory_order_release);
            ++g_audioSpeakerAddSuccesses;
        }
    }
    uint64_t count = ++g_dsAudioOutputAdds;
    if (count <= 64 || cfg_debug())
        ULog("[HID-audio] AddOutput shareSet=%s device=%u mapped=%u success=%d output=0x%llx call=%llu",
             shareSet.UTF8String ?: "?", device, mapped, result,
             (unsigned long long)(result && output ? *output : 0), (unsigned long long)count);
    return result;
}
static uint64_t ufr_audio_get_output(Il2CppObject* name, uint32_t device, const MethodInfo* method)
{
    NSString* shareSet = ufr_audio_name(name);
    uint32_t mapped = ufr_audio_motion_device(shareSet, device, g_audioMotionMappedDevice.load());
    Il2CppObject* nativeName = name;
    if ([shareSet isEqualToString:@"Controller_Speaker"] &&
        g_audioSpeakerMappedDevice.load(std::memory_order_acquire) == kUFRSpeakerSinkDevice && g_audioStringNew) {
        nativeName = g_audioStringNew("No_Output");
        if (!nativeName) return 0;
        mapped = kUFRSpeakerSinkDevice;
    }
    return g_audioOriginalGetOutput(nativeName, mapped, method);
}
static void ufr_audio_try_speaker_output()
{
    ufr_audio_select_pc_state();
    // Init can run before GameController has enumerated a late USB connection.
    // Use the same real AddOutput API and save its handle in the native manager
    // so its keyboard/remove/re-add lifecycle owns the added endpoint too.
    auto remember=[](bool speaker,uint32_t device,uint64_t output) {
        void* self=ufr_gamepad_audio_manager();unsigned i=speaker?1:0;
        if (!self || !g_dsAudioFeedbackOffsets[i] || !g_dsAudioFeedbackOffsets[i+2]) return;
        memcpy((char*)self+g_dsAudioFeedbackOffsets[i],&output,8);
        memcpy((char*)self+g_dsAudioFeedbackOffsets[i+2],&device,4);
    };
    if (g_audioOriginalAddOutput && g_audioOriginalGetOutput && g_audioAddMethod && g_audioStringNew &&
        cfg_hid_haptics_pcm() && g_audioMotionRouteEnabled && g_dsConnected.load(std::memory_order_acquire) &&
        g_dsActiveJoystick.load(std::memory_order_acquire) && g_hid.transport==ufrds::Transport::USB &&
        !g_dsMotionPcmReady.load(std::memory_order_acquire)) {
        static double lastMotionAttempt=-10;double now=since_start();
        if (now-lastMotionAttempt>=3) {
            lastMotionAttempt=now;
            uint32_t device=ufr_audio_controller_device();
            Il2CppObject* name=device>=1 && device<=4?g_audioStringNew("Wwise_Motion"):nullptr;
            if (name) {
                bool replace=g_dsMotionEngine.load(std::memory_order_acquire) &&
                    g_dsMotionLiveDevice.load(std::memory_order_acquire)==device && g_audioMotionNeedsStereoUpgrade.load();
                bool removed=!replace;
                if (replace && g_audioRemoveOutput && g_audioRemoveMethod) {
                    uint64_t previous=g_audioOriginalGetOutput(name,device,g_audioGetMethod);
                    removed=previous && g_audioRemoveOutput(previous,g_audioRemoveMethod);
                }
                if (removed) {
                    uint64_t output=0;
                    if (ufr_audio_add_output(name,device,&output,g_audioAddMethod) && output) remember(false,device,output);
                }
            }
        }
    }
    if (!ufr_audio_speaker_route() || g_audioSpeakerOutputState.load(std::memory_order_acquire) == 2 ||
        !g_audioAddMethod || !g_audioOriginalAddOutput) return;
    // This also repairs a game instance initialized before the USB connection.
    // The original AddOutput returns an existing output if it already exists.
    static double lastAttempt = -10;
    double now = since_start();
    if (now - lastAttempt < 3) return;
    lastAttempt = now;
    Il2CppObject* name = g_audioStringNew("Controller_Speaker");
    if (!name) return;
    uint64_t output = 0;
    if (ufr_audio_add_output(name, 0, &output, g_audioAddMethod) && output) remember(true,0,output);
}

// This nested class has no namespace. Restrict enumeration to Audio.Beyond.dll
// rather than selecting another assembly's unrelated class named Device.
static Il2CppClass* ufr_audio_device_class()
{
    auto count = (size_t(*)(const Il2CppImage*))dlsym(RTLD_DEFAULT, "il2cpp_image_get_class_count");
    auto cls = (Il2CppClass*(*)(const Il2CppImage*, size_t))dlsym(RTLD_DEFAULT, "il2cpp_image_get_class");
    auto name = (const char*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_name");
    auto ns = (const char*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_namespace");
    if (!count || !cls || !name || !ns || !f_domain_get_assemblies || !f_image_get_name) return nullptr;
    size_t num = 0;
    const Il2CppAssembly** assemblies = f_domain_get_assemblies(f_domain_get(), &num);
    for (size_t a = 0; assemblies && a < num; ++a) {
        const Il2CppImage* image = f_assembly_get_image(assemblies[a]);
        if (!image || strcmp(f_image_get_name(image), "Audio.Beyond.dll")) continue;
        size_t classes = count(image);
        if (classes > 100000) return nullptr;
        for (size_t i = 0; i < classes; ++i) {
            Il2CppClass* candidate = cls(image, i);
            if (candidate && !strcmp(name(candidate), "Device") && !*ns(candidate) &&
                ufr_gamepad_method(candidate, "GetOutputDeviceId", 11, {14,9}, true)) return candidate;
        }
    }
    return nullptr;
}
static const MethodInfo* ufr_audio_add_method(Il2CppClass* cls)
{
    auto byref = (bool(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_is_byref");
    if (!cls || !byref) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        if (strcmp(f_method_get_name(method), "AddOutput") || f_method_get_param_count(method) != 3) continue;
        uint32_t implementation = 0;
        const Il2CppType* result = f_method_get_return_type(method);
        if (!(f_method_get_flags(method, &implementation) & 0x10) || !result ||
            f_type_get_type(result) != 2 || byref(result)) continue;
        bool match = true;
        const int expected[] = {14,9,11};
        for (unsigned i = 0; i < 3; ++i) {
            const Il2CppType* param = f_method_get_param(method, i);
            if (!param || f_type_get_type(param) != expected[i] || byref(param) != (i == 2)) match = false;
        }
        if (match) return method;
    }
    return nullptr;
}

using UFRMotionInit = int(*)(void*, void*, void*, void*, void*);
using UFRMotionTerm = int(*)(void*, void*);
using UFRMotionFrame = void(*)(void*);
using UFRMotionConsume = void(*)(void*, void*, float, float);
static UFRMotionInit g_audioOriginalMotionInit = nullptr;
static UFRMotionTerm g_audioOriginalMotionTerm = nullptr;
static UFRMotionFrame g_audioOriginalMotionFrame = nullptr;
static UFRMotionFrame g_audioOriginalMotionDispatch = nullptr;
static UFRMotionConsume g_audioOriginalMotionConsume = nullptr;
static std::atomic<void*> g_audioMotionInstance{nullptr};
static std::atomic<void*> g_audioMotionPcmInstance{nullptr};
static std::atomic<uint16_t> g_audioMotionQuantum{0};
static std::atomic<bool> g_audioMotionConsumed{false};

static bool ufr_audio_readable(void* address, size_t size)
{
    std::vector<UFRRegion> regions;
    return address && ufr_regions(address, size, regions);
}
static bool ufr_pc_media_require_bank(uint32_t bank);
static void ufr_pc_media_clear();
#include "UFRWwisePCBankBridge.hpp"

using UFRAudioSetState=int(*)(uint32_t,uint32_t,const MethodInfo*);
using UFRAudioIosMotion=void(*)(void*,const MethodInfo*);
static UFRAudioSetState g_audioOriginalSetState=nullptr;
static UFRAudioIosMotion g_audioOriginalIosMotion=nullptr;
static const MethodInfo* g_audioSetStateMethod=nullptr;
static thread_local unsigned g_audioIosMotionDepth=0;
static bool ufr_audio_pc_controller_available() {
    return cfg_hid_haptics_pcm() && g_audioPCContentReady.load(std::memory_order_acquire) &&
        g_audioMotionRouteEnabled && g_hid.transport==ufrds::Transport::USB &&
        g_dsConnected.load(std::memory_order_acquire) && g_dsOutputReady.load(std::memory_order_acquire) &&
        g_dsActiveJoystick.load(std::memory_order_acquire);
}
static int ufr_audio_set_state(uint32_t group,uint32_t state,const MethodInfo* method) {
    // Only the iOS controller-output initializer's Touch state is substituted.
    // Other game states, controller types and input lifecycle remain authored.
    if (group==0xf6699cf4 && state==0xe59cc828 && g_audioIosMotionDepth && ufr_audio_pc_controller_available())
        state=0x1b9abdb1;
    int result=g_audioOriginalSetState(group,state,method);
    if (group==0xf6699cf4 && result==1) g_audioControllerPS.store(state==0x1b9abdb1,std::memory_order_release);
    return result;
}
static bool ufr_audio_select_pc_state() {
    if (!g_audioOriginalSetState || !g_audioSetStateMethod || !ufr_audio_pc_controller_available()) return false;
    if (g_audioControllerPS.load(std::memory_order_acquire)) return true;
    int result=ufr_audio_set_state(0xf6699cf4,0x1b9abdb1,g_audioSetStateMethod);
    uint64_t calls=++g_audioPSStateCalls;g_audioPSStateResult=result;
    if (calls<=8 || (calls&255)==0)
        ULog("[HID-audio] PC controller_type=PS before controller outputs result=%d call=%llu",result,(unsigned long long)calls);
    return result==1;
}
static void ufr_audio_ios_motion(void* self,const MethodInfo* method) {
    ++g_audioIosMotionDepth;
    g_audioOriginalIosMotion(self,method);
    --g_audioIosMotionDepth;
}
static void ufr_audio_install_controller_state() {
    if (!g_audioPCContentReady.load(std::memory_order_acquire)) return;
    const char* assembly="?";
    Il2CppClass* sound=ufr_find_loaded_class("","AkSoundEngine",&assembly);
    Il2CppClass* manager=ufr_find_loaded_class("Beyond.Gameplay.Audio","AudioGamePadManager",&assembly);
    g_audioSetStateMethod=ufr_gamepad_method(sound,"SetState",17,{9,9},true);
    ufr_gamepad_hook(g_audioSetStateMethod,(void*)ufr_audio_set_state,(void**)&g_audioOriginalSetState,"Wwise controller State (PC PS branch)");
    if (g_audioOriginalSetState) ufr_gamepad_hook(ufr_gamepad_method(manager,"_AddIosMotion",1,{}),
        (void*)ufr_audio_ios_motion,(void**)&g_audioOriginalIosMotion,"AudioGamePadManager._AddIosMotion (PC State scope)");
}
static uint16_t ufr_audio_sink_quantum(void* context)
{
    // Verified in this Unity/Wwise build: context[2] is GlobalContext();
    // global[3] is GetMaxBufferLength(), global[5] is GetSampleRate().
    if (!ufr_audio_readable(context,8) || !ufr_audio_readable(*(void***)context,24)) return 0;
    auto get=(void*(*)(void*))(*(void***)context)[2];
    Dl_info image{};
    if (!get || !dladdr((void*)get,&image) || !image.dli_fbase || !image.dli_fname ||
        !strstr(image.dli_fname,"/UnityFramework.framework/UnityFramework")) return 0;
    void* global=get(context);
    if (!ufr_audio_readable(global,8) || !ufr_audio_readable(*(void***)global,48)) return 0;
    void** table=*(void***)global;
    const auto* build = ufr_wwise_build(image.dli_fbase);
    if (!build || table[3]!=(char*)image.dli_fbase+build->sinkFrames ||
        table[5]!=(char*)image.dli_fbase+build->sinkRate) return 0;
    uint16_t frames=((uint16_t(*)(void*))table[3])(global);
    uint32_t rate=((uint32_t(*)(void*))table[5])(global);
    return rate==48000 && frames>0 && frames<=4096?frames:0;
}
// The native iOS backend asks Wwise to collapse the authored stereo waveform
// to mono before reducing it to CoreHaptics envelopes. USB PCM must request
// both planes at Init, before Wwise builds the mix; duplicating mono later
// cannot recover the original left/right details. Keep the native sample rate.
static bool ufr_audio_motion_pcm_format(void* format, int result, uint32_t device, bool pcm)
{
    if (!pcm || result != 1 || device < 1 || device > 4 || !ufr_audio_readable(format, 8)) return false;
    auto* words = (uint32_t*)format;
    if (words[0] != 48000 || words[1] != 1) return false;
    words[1] = 2; // AkChannelConfig::SetAnonymous(2), matching the native mono encoding.
    return true;
}
static int ufr_audio_motion_init(void* self, void* allocator, void* context, void* parameters, void* format)
{
    int result = g_audioOriginalMotionInit(self, allocator, context, parameters, format);
    uint32_t device = UINT32_MAX, plugin = 0, rate = 0, channels = 0;
    // GetOutputID is a read-only getter on the verified sink context. The native
    // Init also reads this vtable slot; its ABI is checked with the code below.
    if (ufr_audio_readable(context, 8)) {
        void** table = *(void***)context;
        if (ufr_audio_readable(table, 40)) {
            auto getter = (int(*)(void*, uint32_t*, uint32_t*))table[4];
            Dl_info image{};
            if (getter && dladdr((void*)getter, &image) && image.dli_fname &&
                strstr(image.dli_fname, "/UnityFramework.framework/UnityFramework"))
                getter(context, &device, &plugin);
        }
    }
    if (ufr_audio_readable(format, 8)) { memcpy(&rate, format, 4); memcpy(&channels, (char*)format + 4, 4); }
    void* engine = nullptr;
    if (result == 1 && ufr_audio_readable(self, 104)) {
        void* holder = *(void**)((char*)self + 0x58);
        if (ufr_audio_readable(holder, 16)) engine = *(void**)((char*)holder + 8);
    }
    uint16_t quantum=ufr_audio_sink_quantum(context);
    bool pcm = engine && quantum && g_audioOriginalMotionConsume && g_audioOriginalMotionDispatch &&
               cfg_hid_haptics_pcm() && g_hid.transport == ufrds::Transport::USB &&
               g_dsConnected.load(std::memory_order_acquire);
    if (result==1 && engine && device>=1 && device<=4)
        g_audioMotionNeedsStereoUpgrade.store(channels==1 && quantum && g_audioOriginalMotionConsume &&
            g_audioOriginalMotionDispatch && cfg_hid_haptics_pcm(),std::memory_order_release);
    if (ufr_audio_motion_pcm_format(format, result, device, pcm)) {
        channels = 2;
        g_audioMotionNeedsStereoUpgrade=false;
        g_audioMotionPcmInstance.store(self, std::memory_order_release);
        g_audioMotionQuantum=quantum;g_audioMotionConsumed=false;
        g_dsMotionPcmReady.store(true,std::memory_order_release);
        g_dsPcmHardwareEpoch.fetch_add(1,std::memory_order_release);
    }
    uint64_t calls = ++g_dsMotionInitCalls;
    g_dsMotionInitResult = result; g_dsMotionDevice = device;
    if (result == 1 && engine && device >= 1 && device <= 4) {
        if (channels!=2) {
            g_audioMotionPcmInstance=nullptr;g_dsMotionPcmReady=false;
        }
        g_audioMotionInstance.store(self, std::memory_order_release);
        g_dsMotionLiveDevice = device;
        g_dsMotionEngine.store(true, std::memory_order_release);
    }
    // Failed authored phone/PS4 default sinks retry frequently. Bound diagnostics
    // so an unsupported default cannot generate audio-thread log traffic forever.
    static std::atomic<int> previousResult{-1};
    static std::atomic<uint32_t> previousDevice{UINT32_MAX};
    bool changed = previousResult.exchange(result) != result;
    changed |= previousDevice.exchange(device) != device;
    if (calls <= 8 || changed || (cfg_debug() && calls % 500 == 0))
        ULog("[HID-audio] Motion.Init result=%d device=%u plugin=0x%x rate=%u channels=0x%x engine=%p call=%llu",
             result, device, plugin, rate, channels, engine, (unsigned long long)calls);
    return result;
}
static int ufr_audio_motion_term(void* self, void* allocator)
{
    void* expected = self;
    if (g_audioMotionInstance.compare_exchange_strong(expected, nullptr)) {
        g_dsMotionEngine.store(false, std::memory_order_release); g_dsMotionLiveDevice = UINT32_MAX;
        g_audioMotionPcmInstance.store(nullptr, std::memory_order_release);
        g_dsMotionPcmReady.store(false,std::memory_order_release);
        g_audioMotionNeedsStereoUpgrade=false;
    }
    return g_audioOriginalMotionTerm(self, allocator);
}
static void ufr_audio_motion_frame(void* self)
{
    // No allocation, device API or logging on the audio callback. This peak is
    // written by native Consume and reset by OnFrameEnd. Layout is version guarded.
    if (g_audioMotionInstance.load(std::memory_order_acquire) == self) {
        ++g_dsMotionFrames;
        float peak = *(float*)((char*)self + 0x30);
        float left = peak, right = peak;
        if (!std::isfinite(left)) left = peak;
        if (!std::isfinite(right)) right = peak;
        // +0x20 is the native envelope subdivision count, not audio channels.
        // Actual channel/frame telemetry is captured from AkAudioBuffer in Consume.
        g_dsMotionRumble[0].store(std::clamp(left, 0.f, 1.f), std::memory_order_relaxed);
        g_dsMotionRumble[1].store(std::clamp(right, 0.f, 1.f), std::memory_order_relaxed);
        if (std::isfinite(peak) && peak > 0) {
            ++g_dsMotionActiveFrames;
            float previous = g_dsMotionPeak.load(std::memory_order_relaxed);
            while (peak > previous && !g_dsMotionPeak.compare_exchange_weak(previous, peak, std::memory_order_relaxed)) {}
            if (g_dsFeedbackTraceActive.load(std::memory_order_acquire)) {
                previous = g_dsFeedbackTracePeak.load(std::memory_order_relaxed);
                while (peak > previous && !g_dsFeedbackTracePeak.compare_exchange_weak(previous, peak, std::memory_order_relaxed)) {}
            }
        }
    }
    if (g_audioMotionPcmInstance.load(std::memory_order_acquire)==self &&
        !g_audioMotionConsumed.exchange(false,std::memory_order_acq_rel))
        ufr_haptics_push_silence(false,g_audioMotionQuantum.load(std::memory_order_relaxed));
    g_audioOriginalMotionFrame(self);
}
static void ufr_audio_motion_consume(void* self, void* buffer, float gainStart, float gainEnd)
{
    ++g_dsHapticsConsumeCalls;
    if (!self || !buffer) return;
    // Run the game's original envelope writer unchanged, then copy the same
    // planar PCM. This preserves every native side effect on the audio thread.
    g_audioOriginalMotionConsume(self, buffer, gainStart, gainEnd);
    if (g_audioMotionInstance.load(std::memory_order_acquire) == self) {
        ++g_dsHapticsConsumeMatches;
        g_dsMotionChannels.store(*(uint8_t*)((char*)buffer + 8), std::memory_order_relaxed);
        g_dsMotionBlockFrames.store(*(uint16_t*)((char*)buffer + 16), std::memory_order_relaxed);
        if (g_audioMotionPcmInstance.load(std::memory_order_acquire) == self) {
            g_audioMotionConsumed.store(true,std::memory_order_release);
            ufr_haptics_push_pcm(self, buffer, gainStart, gainEnd);
        }
    }
}
static void ufr_audio_motion_dispatch(void* self)
{
    if (g_audioMotionInstance.load(std::memory_order_acquire) == self) ++g_dsMotionDispatches;
    // USB PCM already carries the signed authored waveform. Do not concurrently
    // send its peak approximation through CoreHaptics to the same controller.
    // OnFrameEnd still executes its native peak reset and lifecycle handling.
    if (g_audioMotionPcmInstance.load(std::memory_order_acquire) == self &&
        ufr_haptics_runtime().state.load(std::memory_order_acquire) == 2) return;
    g_audioOriginalMotionDispatch(self);
}
static void ufr_audio_install_motion_observer()
{
    struct Registration { void* next; uint32_t type, company, plugin, padding; void* factory; void* params; };
    static_assert(sizeof(Registration) == 40);
    void** head = (void**)dlsym(RTLD_DEFAULT, "g_pAKPluginList");
    if (!ufr_audio_readable(head, 8)) return;
    std::vector<void*> seen;
    for (void* node = *head; node && seen.size() < 256;) {
        if (!ufr_audio_readable(node, sizeof(Registration)) ||
            std::find(seen.begin(), seen.end(), node) != seen.end()) break;
        Registration entry{}; memcpy(&entry, node, sizeof(entry)); seen.push_back(node); node = entry.next;
        if (entry.type != 7 || entry.company != 0 || entry.plugin != 507 || !entry.factory) continue;
        Dl_info image{};
        if (!dladdr(entry.factory, &image) || !image.dli_fname ||
            !strstr(image.dli_fname, "/UnityFramework.framework/UnityFramework")) return;
        // Offsets are relative to the registered factory, not an ASLR address.
        // Verify the exact native ABI, context slot and object layout before use.
        const uint32_t initCode[] = {0xd10103ff,0xa90157f6,0xa9024ff4,0xa9037bfd,0x9100c3fd,
                                    0xaa0403f5,0xaa0203f6,0xaa0103f4,0xaa0003f3};
        const uint32_t contextCode[] = {0xf94002c8,0xf9401108,0x910033e1,0x910023e2,0xaa1603e0,0xd63f0100};
        const uint32_t frameCode[] = {0xa9be4ff4,0xa9017bfd,0x910043fd,0xaa0003f3,0xbd403000};
        const uint32_t termCode[] = {0xd10103ff,0xa90157f6,0xa9024ff4,0xa9037bfd,0x9100c3fd,0xaa0103f3,0xaa0003f4};
        const uint32_t dispatchCode[] = {0xd10343ff,0x6d0723e9,0xa90867fa,0xa9095ff8,0xa90a57f6};
        const uint32_t consumeCode[] = {0x39402028,0x34000728,0x7940202b,0xb400038b};
        void* init = (char*)entry.factory - 0xfb0;
        void* frame = (char*)entry.factory - 0x624;
        void* term = (char*)entry.factory - 0x770;
        void* dispatch = (char*)entry.factory - 0x5cc;
        void* consume = (char*)entry.factory - 0x15c;
        if (!ufr_audio_readable(init, 104) || !ufr_audio_readable(frame, sizeof(frameCode)) ||
            !ufr_audio_readable(term, sizeof(termCode)) || memcmp(init, initCode, sizeof(initCode)) ||
            memcmp((char*)init + 0x30, contextCode, sizeof(contextCode)) ||
            memcmp(frame, frameCode, sizeof(frameCode)) || memcmp(term, termCode, sizeof(termCode))) {
            ULog("[HID-audio] Motion observer skipped: native version/layout differs"); return;
        }
        ufr_trace_entry(init, (void*)ufr_audio_motion_init, (void**)&g_audioOriginalMotionInit, "Wwise Motion.Init (observe)");
        ufr_trace_entry(frame, (void*)ufr_audio_motion_frame, (void**)&g_audioOriginalMotionFrame, "Wwise Motion.OnFrameEnd (observe)");
        ufr_trace_entry(term, (void*)ufr_audio_motion_term, (void**)&g_audioOriginalMotionTerm, "Wwise Motion.Term (observe)");
        if (cfg_hid_haptics_pcm() && ufr_audio_readable(consume, sizeof(consumeCode)) &&
            !memcmp(consume, consumeCode, sizeof(consumeCode))) {
            if (!ufr_trace_entry_motion_consume(consume, (void*)ufr_audio_motion_consume,
                                                (void**)&g_audioOriginalMotionConsume))
                ULog("[HID-audio] Motion Consume PCM relay installation failed; PCM haptics disabled");
        } else if (cfg_hid_haptics_pcm()) {
            ULog("[HID-audio] Motion Consume PCM signature differs; PCM haptics disabled");
        }
        if (ufr_audio_readable(dispatch, sizeof(dispatchCode)) && !memcmp(dispatch, dispatchCode, sizeof(dispatchCode)))
            ufr_trace_entry(dispatch, (void*)ufr_audio_motion_dispatch, (void**)&g_audioOriginalMotionDispatch, "Wwise Motion dispatch (observe)");
        return;
    }
}
static void ufr_gamepad_audio_install()
{
    // Split the experimental work so the sound regression can be bisected
    // without another rebuild: route = AddOutput/GetOutputDeviceId interposition,
    // motion = native Wwise Motion observer hooks.
    ufr_audio_install_pc_content();
    ufr_audio_install_speaker_sink();
    if (cfg_hid_audio_motion()) {
        ufr_audio_install_motion_observer();
        g_audioMotionRouteEnabled = g_audioOriginalMotionInit && g_audioOriginalMotionFrame && g_audioOriginalMotionTerm;
    }
    ufr_audio_install_controller_state();
    if (!cfg_hid_audio_route()) return;
    Il2CppClass* cls = ufr_audio_device_class();
    const MethodInfo* add = ufr_audio_add_method(cls);
    g_audioAddMethod = add;
    g_audioStringNew = (decltype(g_audioStringNew))dlsym(RTLD_DEFAULT, "il2cpp_string_new");
    const MethodInfo* get = ufr_gamepad_method(cls, "GetOutputDeviceId", 11, {14,9}, true);
    g_audioGetMethod=get;
    g_audioRemoveMethod=ufr_gamepad_method(cls,"RemoveOutputDevice",2,{11},true);
    g_audioRemoveOutput=g_audioRemoveMethod?(decltype(g_audioRemoveOutput))ufr_method_address(g_audioRemoveMethod,"Audio.Device.RemoveOutput (native lifecycle)"):nullptr;
    ufr_gamepad_hook(get, (void*)ufr_audio_get_output, (void**)&g_audioOriginalGetOutput, "Audio.Device.GetOutputDeviceId (Motion route)");
    ufr_gamepad_hook(add, (void*)ufr_audio_add_output, (void**)&g_audioOriginalAddOutput, "Audio.Device.AddOutput (Motion route)");
}
