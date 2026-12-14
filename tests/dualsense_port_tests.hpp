#pragma once
#include <thread>
#include <condition_variable>
#include <chrono>

struct PortTestConfig {
    std::vector<std::pair<std::string,std::string>> saved;
    std::vector<std::string> missing;
    PortTestConfig() {
        for (const char* name:{"UFR_HID","UFR_HID_AUDIO","UFR_HID_HAPTICS_PCM","UFR_HID_SPEAKER"}) {
            const char* value=getenv(name);
            if (value) saved.emplace_back(name,value);else missing.emplace_back(name);
            setenv(name,"1",1);
        }
    }
    ~PortTestConfig() {
        for (const auto& item:saved) setenv(item.first.c_str(),item.second.c_str(),1);
        for (const auto& name:missing) unsetenv(name.c_str());
    }
};
static bool ufr_dualsense_fixture_available(NSString* path, const char* label) {
    if ([[NSFileManager defaultManager] fileExistsAtPath:path]) return true;
    fprintf(stderr, "SKIP: %s is not present at %s\n", label, path.fileSystemRepresentation);
    return false;
}
static const void* portMappedBank=nullptr;
static const void* portCallerBank=nullptr;
static void* portCookie=(void*)0x7766;
static void* portNativeCookie=nullptr;
static unsigned portBankCallbacks=0;
static void pcBankBridgeTests() {
    if (!ufr_dualsense_fixture_available(
            @"validation/20261018-dualsense-pcm/pc-content/banks/ios/main/011eedbb.bnk",
            "original authored bank fixture")) return;
    PortTestConfig config;
    NSData* fixture=[NSData dataWithContentsOfFile:@"validation/20261018-dualsense-pcm/pc-content/banks/ios/main/011eedbb.bnk"];
    check(fixture.length==335,"owned original authored bank fixture available");
    portCallerBank=fixture.bytes;
    g_audioPCContentReady=true;
    g_audioPCBankLoad[0]=(void*)+[](const void* data,uint32_t size,uint32_t* id)->int {
        check(data!=portCallerBank && size==337 && !(uintptr_t(data)&63),"view uses separate aligned PC metadata bank");
        check(ufrpcbank::transform(data,size).valid && !ufrpcbank::transform(data,size).changes,
              "native parser receives the exact PC source mapping");
        portMappedBank=data;*id=0x011eedbb;return 1;
    };
    uint32_t id=0;
    check(ufr_pc_bank_load<0,uint32_t*>(fixture.bytes,uint32_t(fixture.length),&id)==1 && id==0x011eedbb,
          "native bank result and output ID are preserved");
    check(ufr_pc_bank_runtime().views.size()==1 && ufr_pc_bank_runtime().views[0]->references==1,
          "borrowed view allocation lives beyond the load return");
    g_audioPCBankLoad[0]=(void*)+[](const void* data,uint32_t size,uint32_t* id)->int {
        check(data==portMappedBank && size==337,"duplicate load reuses the existing borrowed allocation");
        *id=0x011eedbb;return 69;
    };
    check(ufr_pc_bank_load<0,uint32_t*>(fixture.bytes,uint32_t(fixture.length),&id)==69 &&
          ufr_pc_bank_runtime().views[0]->references==1,
          "BankAlreadyLoaded does not create a second native memory-view reference");
    g_audioPCBankUnload[3]=(void*)+[](uint32_t bank,const void* data)->int {
        check(bank==0x011eedbb && data==portMappedBank,"unload translates caller pointer back to actual Wwise view");return 1;
    };
    check(ufr_pc_bank_unload<3,uint32_t>(id,fixture.bytes)==1 && ufr_pc_bank_runtime().views.empty(),
          "successful synchronous unload releases the view allocation");
    g_audioPCBankLoad[3]=(void*)+[](const void* data,uint32_t size,uint32_t* bank,uint32_t* type)->int {
        check(data!=portCallerBank && size==337,"copy receives the exact independent PC metadata bank");
        *bank=0x011eedbb;*type=30;return 2;
    };
    uint32_t type=0;
    check(ufr_pc_bank_load<3,uint32_t*,uint32_t*>(fixture.bytes,335,&id,&type)==2 && type==30 &&
          ufr_pc_bank_runtime().views.empty(),"synchronous copy preserves native failure/out parameters without retaining borrowed memory");
    g_audioPCBankCallback=+[](uint32_t bank,const void* data,int result,void* cookie) {
        check(bank==0x011eedbb && data==portCallerBank && result==1 && cookie==portCookie,
              "managed callback retains original memory pointer, cookie and native result");
        ++portBankCallbacks;
    };
    g_audioPCBankLoad[5]=(void*)+[](const void* data,uint32_t size,void* callback,void* cookie,uint32_t* bank,uint32_t* type)->int {
        check(callback==(void*)0x9988 && cookie && cookie!=portCookie && size==337,"async load uses a private completion token");
        portNativeCookie=cookie;
        portMappedBank=data;*bank=0x011eedbb;*type=30;return 1;
    };
    check(ufr_pc_bank_load_async<5,uint32_t*,uint32_t*>(fixture.bytes,335,(void*)0x9988,portCookie,&id,&type)==1 && type==30,
          "async view forwards both native out parameters");
    check(ufr_pc_bank_runtime().pending.size()==1 && ufr_pc_bank_runtime().views.size()==1,
          "async view memory remains owned while its callback is pending");
    ufr_pc_bank_callback(id,portMappedBank,1,portNativeCookie);
    check(portBankCallbacks==1 && ufr_pc_bank_runtime().pending.empty() &&
          ufr_pc_bank_runtime().views[0]->references==1,"async load completion establishes borrowed view ownership");
    g_audioPCBankUnload[6]=(void*)+[](uint32_t bank,const void* data,void* callback,void* cookie,uint32_t type)->int {
        check(bank==0x011eedbb && data==portMappedBank && callback==(void*)0x9988 && cookie && cookie!=portCookie && type==30,
              "async unload retains bank type, callback and translated memory identity");return 1;
    };
    check(ufr_pc_bank_unload_async<6,uint32_t,uint32_t>(id,fixture.bytes,(void*)0x9988,portCookie,type)==1 &&
          ufr_pc_bank_runtime().views.size()==1,"async unload keeps memory until its native completion");
    portNativeCookie=ufr_pc_bank_runtime().pending.front().get();
    ufr_pc_bank_callback(id,portMappedBank,1,portNativeCookie);
    check(portBankCallbacks==2 && ufr_pc_bank_runtime().pending.empty() && ufr_pc_bank_runtime().views.empty(),
          "completed async unload releases ownership after forwarding original caller identity");
    g_audioPCBankLoad[5]=(void*)+[](const void*,uint32_t,void*,void*,uint32_t*,uint32_t*)->int {return 2;};
    check(ufr_pc_bank_load_async<5,uint32_t*,uint32_t*>(fixture.bytes,335,nullptr,portCookie,&id,&type)==2 &&
          ufr_pc_bank_runtime().views.empty() && ufr_pc_bank_runtime().pending.empty(),
          "failed native async enqueue preserves failure and frees unused replacement");
    // The native wrapper can deliver a completion synchronously. Ownership must
    // already be registered before entering it, without locking across native code.
    g_audioPCBankLoad[5]=(void*)+[](const void* data,uint32_t,void*,void* cookie,uint32_t* bank,uint32_t*)->int {
        portMappedBank=data;*bank=0x011eedbb;ufr_pc_bank_callback(*bank,data,1,cookie);return 1;
    };
    ufr_pc_bank_load_async<5,uint32_t*,uint32_t*>(fixture.bytes,335,nullptr,portCookie,&id,&type);
    check(portBankCallbacks==3 && ufr_pc_bank_runtime().views.size()==1 && ufr_pc_bank_runtime().pending.empty(),
          "immediate native completion retains view without deadlock or duplicate pending operation");
    ufr_pc_bank_unload<3,uint32_t>(id,fixture.bytes);
    g_audioPCBankLoad[7]=(void*)+[](const void* data,uint32_t size,void*,void* cookie,uint32_t* bank,uint32_t* type)->int {
        check(data!=portCallerBank && size==337,"asynchronous copy passes owned PC bank without mutating caller memory");
        portMappedBank=data;portNativeCookie=cookie;*bank=0x011eedbb;*type=30;return 1;
    };
    g_audioPCBankCallback=+[](uint32_t bank,const void* data,int result,void* cookie) {
        check(bank==0x011eedbb && !data && result==1 && cookie==portCookie,"native copy callback's null memory identity stays null");
        ++portBankCallbacks;
    };
    check(ufr_pc_bank_load_async<7,uint32_t*,uint32_t*>(fixture.bytes,335,nullptr,portCookie,&id,&type)==1 &&
          ufr_pc_bank_runtime().pending.size()==1 && ufr_pc_bank_runtime().views.empty(),
          "asynchronous copy buffer stays alive until completion independently of memory views");
    check(!memcmp(portMappedBank,"BKHD",4),"pending asynchronous copy allocation remains readable");
    ufr_pc_bank_callback(id,nullptr,1,portNativeCookie);
    check(portBankCallbacks==4 && ufr_pc_bank_runtime().pending.empty(),"copy completion releases its pending allocation");
    ufr_pc_bank_load_async<7,uint32_t*,uint32_t*>(fixture.bytes,335,nullptr,portCookie,&id,&type);
    auto first=ufr_pc_bank_runtime().pending.front();
    ufr_pc_bank_load_async<7,uint32_t*,uint32_t*>(fixture.bytes,335,nullptr,portCookie,&id,&type);
    auto second=ufr_pc_bank_runtime().pending.back();
    check(first.get()!=second.get() && first->cookie==second->cookie,
          "two same-bank asynchronous copies retain distinct native tokens for a reused caller cookie");
    ufr_pc_bank_callback(id,nullptr,1,second.get());
    check(ufr_pc_bank_runtime().pending.size()==1 && ufr_pc_bank_runtime().pending.front()==first && first->bank->inflight==1,
          "out-of-order completion cannot release the other copy's live allocation");
    g_audioPCBankCancel=+[](void* cookie){check(cookie==portCookie,"native cancel still receives the original caller cookie");};
    unsigned beforeCancel=portBankCallbacks;
    ufr_pc_bank_cancel(portCookie);
    check(ufr_pc_bank_runtime().pending.size()==1 && first->bank->inflight==1 && !first->notify,
          "cancelled notification preserves the asynchronous native input until actual completion");
    ufr_pc_bank_callback(id,nullptr,1,first.get());
    check(ufr_pc_bank_runtime().pending.empty() && first->bank->inflight==0 && portBankCallbacks==beforeCancel,
          "cancelled completion releases only its own buffer and never reissues a managed notification");
    first.reset();second.reset();g_audioPCBankCancel=nullptr;
    g_audioPCBankLoad[0]=(void*)+[](const void* data,uint32_t,uint32_t* bank)->int {portMappedBank=data;*bank=0x011eedbb;return 1;};
    ufr_pc_bank_load<0,uint32_t*>(fixture.bytes,335,&id);
    g_audioPCBankClear=+[]()->int{return 2;};
    check(ufr_pc_bank_clear()==2 && ufr_pc_bank_runtime().views.size()==1,
          "failed ClearBanks preserves a still-borrowed native memory view");
    g_audioPCBankClear=+[]()->int{return 1;};
    check(ufr_pc_bank_clear()==1 && ufr_pc_bank_runtime().views.empty(),
          "successful native ClearBanks releases all explicit borrowed views");
    g_audioPCBankClear=nullptr;
    g_audioPCContentReady=false;g_audioPCBankCallback=nullptr;
    std::fill(std::begin(g_audioPCBankLoad),std::end(g_audioPCBankLoad),nullptr);
    std::fill(std::begin(g_audioPCBankUnload),std::end(g_audioPCBankUnload),nullptr);
}
static std::vector<std::pair<uint32_t,uint32_t>> portStates;
static void pcControllerStateTests() {
    PortTestConfig config;
    g_audioPCContentReady=true;g_audioMotionRouteEnabled=true;
    g_dsConnected=true;g_dsOutputReady=true;g_dsActiveJoystick=true;g_hid.transport=ufrds::Transport::USB;
    g_audioOriginalSetState=+[](uint32_t group,uint32_t state,const MethodInfo*)->int {
        portStates.emplace_back(group,state);return 1;
    };
    g_audioSetStateMethod=(const MethodInfo*)0x5555;g_audioControllerPS=false;
    ufr_audio_set_state(0xf6699cf4,0xe59cc828,g_audioSetStateMethod);
    check(portStates.back().second==0xe59cc828 && !g_audioControllerPS,"ordinary authored Touch state outside controller initializer is preserved");
    ++g_audioIosMotionDepth;
    ufr_audio_set_state(0xf6699cf4,0xe59cc828,g_audioSetStateMethod);
    --g_audioIosMotionDepth;
    check(portStates.back().second==0x1b9abdb1 && g_audioControllerPS,"qualified USB controller initializer selects original PS branch");
    g_dsActiveJoystick=false;
    size_t before=portStates.size();
    check(!ufr_audio_select_pc_state() && portStates.size()==before && g_audioControllerPS,
          "keyboard removal retains PC state without inventing a None reset");
    ++g_audioIosMotionDepth;
    ufr_audio_set_state(0xf6699cf4,0xe59cc828,g_audioSetStateMethod);
    --g_audioIosMotionDepth;
    check(!g_audioControllerPS && portStates.back().second==0xe59cc828,"another selected input retains original Touch initializer");
    g_dsActiveJoystick=true;
    check(ufr_audio_select_pc_state() && g_audioControllerPS,"selection repairs a previously initialized Touch output before AddOutput");
    before=portStates.size();ufr_audio_select_pc_state();
    check(portStates.size()==before,"already selected PS state is not reissued every settings tick");
    g_audioOriginalSetState=nullptr;g_audioSetStateMethod=nullptr;g_audioControllerPS=false;
    g_audioPCContentReady=false;g_audioMotionRouteEnabled=false;g_dsActiveJoystick=false;g_dsConnected=false;g_dsOutputReady=false;
}
static void silentMotionFrameTests() {
    auto& rt=ufr_haptics_runtime();rt.state=2;rt.ring.assign(kUFRHapticsFrames*2,9.f);
    rt.write=0;rt.read=0;rt.pushed=0;
    alignas(8) uint8_t self[128]{};
    g_audioMotionInstance=self;g_audioMotionPcmInstance=self;g_audioMotionQuantum=4;g_audioMotionConsumed=false;
    g_audioOriginalMotionFrame=+[](void*){++originalCalls;};
    int before=originalCalls;
    ufr_audio_motion_frame(self);
    check(originalCalls==before+1 && rt.write==4 && rt.pushed==4 &&
          std::all_of(rt.ring.begin(),rt.ring.begin()+8,[](float value){return value==0;}),
          "Motion frame with no Consume enqueues its exact silent quantum and runs native frame");
    g_audioMotionConsumed=true;
    ufr_audio_motion_frame(self);
    check(rt.write==4,"Motion frame already supplied by Consume is never duplicated");
    ufr_audio_motion_frame(self);
    check(rt.write==8 && rt.pushed==8,"the next silent Motion frame retains its position in the waveform timeline");
    g_audioMotionInstance=nullptr;g_audioMotionPcmInstance=nullptr;g_audioOriginalMotionFrame=nullptr;
    rt.state=0;rt.ring.clear();
}
struct PortHALRace {
    std::mutex mutex;std::condition_variable changed;
    bool entered=false,release=false,stopEntered=false;
    std::vector<int> calls;
};
static PortHALRace portHALRace;
static void pcmLifecycleRaceTests() {
    PortTestConfig config;
    auto& rt=ufr_haptics_runtime();auto& api=ufr_coreaudio_api();const auto saved=api;
    api.getSize=+[](AudioObjectID,const AudioObjectPropertyAddress* address,UInt32,const void*,UInt32* size,void*)->OSStatus {
        *size=address->mSelector==kAudioHardwarePropertyDevices?4:sizeof(AudioBufferList);return noErr;
    };
    api.getData=+[](AudioObjectID,const AudioObjectPropertyAddress* address,UInt32,const void*,UInt32* size,void* output)->OSStatus {
        if (address->mSelector==kAudioHardwarePropertyDevices) *(AudioDeviceID*)output=111;
        else if (address->mSelector==kAudioObjectPropertyName) *(CFStringRef*)output=(CFStringRef)CFRetain(CFSTR("DualSense fixture"));
        else if (address->mSelector==kAudioDevicePropertyStreamConfiguration) {
            auto* list=(AudioBufferList*)output;*list={};list->mNumberBuffers=1;list->mBuffers[0].mNumberChannels=4;
        } else if (address->mSelector==kAudioDevicePropertyStreamFormat) {
            auto* format=(AudioStreamBasicDescription*)output;*format={};
            format->mSampleRate=48000;format->mFormatID=kAudioFormatLinearPCM;format->mFormatFlags=kAudioFormatFlagIsFloat|kAudioFormatFlagIsPacked;
            format->mBytesPerPacket=format->mBytesPerFrame=16;format->mFramesPerPacket=1;format->mChannelsPerFrame=4;format->mBitsPerChannel=32;
            *size=sizeof(*format);
        } else if (address->mSelector==kAudioDevicePropertyVolumeScalar) *(Float32*)output=1.f;
        else if (address->mSelector==kAudioDevicePropertyMute) *(UInt32*)output=0;
        else return kAudioHardwareUnknownPropertyError;
        return noErr;
    };
    api.setData=+[](AudioObjectID,const AudioObjectPropertyAddress*,UInt32,const void*,UInt32,const void*)->OSStatus {return noErr;};
    api.createIOProc=+[](AudioDeviceID,AudioDeviceIOProc,void*,AudioDeviceIOProcID* proc)->OSStatus {
        std::unique_lock<std::mutex> lock(portHALRace.mutex);portHALRace.entered=true;
        portHALRace.changed.notify_all();portHALRace.changed.wait(lock,[]{return portHALRace.release;});
        portHALRace.calls.push_back(1);*proc=(AudioDeviceIOProcID)0x1234;return noErr;
    };
    api.startDevice=+[](AudioDeviceID,AudioDeviceIOProcID)->OSStatus {portHALRace.calls.push_back(2);return noErr;};
    api.stopDevice=+[](AudioDeviceID,AudioDeviceIOProcID)->OSStatus {portHALRace.calls.push_back(3);return noErr;};
    api.destroyIOProc=+[](AudioDeviceID,AudioDeviceIOProcID)->OSStatus {portHALRace.calls.push_back(4);return noErr;};
    rt.state=0;rt.lastAttempt=-10;rt.proc=nullptr;g_dsMotionPcmReady=true;g_dsConnected=true;g_hid.transport=ufrds::Transport::USB;
    std::thread start([]{@autoreleasepool {ufr_haptics_tick();}});
    {
        std::unique_lock<std::mutex> lock(portHALRace.mutex);
        check(portHALRace.changed.wait_for(lock,std::chrono::seconds(2),[]{return portHALRace.entered;}),"HAL create reached deterministic race barrier");
    }
    std::thread stop([] {
        {std::lock_guard<std::mutex> lock(portHALRace.mutex);portHALRace.stopEntered=true;portHALRace.changed.notify_all();}
        @autoreleasepool {ufr_haptics_stop();}
    });
    {
        std::unique_lock<std::mutex> lock(portHALRace.mutex);
        check(portHALRace.changed.wait_for(lock,std::chrono::seconds(2),[]{return portHALRace.stopEntered;}),"stop contender started while create is blocked");
        portHALRace.release=true;portHALRace.changed.notify_all();
    }
    start.join();stop.join();
    check(portHALRace.calls==std::vector<int>({1,2,3,4}) && rt.state==0 && !rt.proc,
          "concurrent disconnect waits for create/start then stops and destroys exactly that IOProc");
    rt.state=2;rt.write=123;rt.speakerWrite=456;
    auto* held=new UFRHapticsProducer(rt);
    check(bool(*held),"running Wwise producer enters the disconnect gate");
    std::atomic<bool> stopped{false};
    std::thread producerStop([&]{ufr_haptics_stop();stopped=true;});
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    while (rt.state.load()!=0 && std::chrono::steady_clock::now()<deadline) std::this_thread::yield();
    check(rt.state==0 && !stopped && rt.producers==1,
          "disconnect closes the producer gate and waits for an in-flight Wwise copy");
    {UFRHapticsProducer rejected(rt);check(!rejected,"a closed producer gate rejects new waveform copies");}
    delete held;producerStop.join();
    check(stopped && rt.producers==0 && rt.write==123 && rt.speakerWrite==456 &&
          rt.ring.size()==kUFRHapticsFrames*2 && rt.speakerRing.size()==kUFRHapticsSpeakerFrames*2,
          "disconnect drains producers and preserves ring storage and monotonic write positions");
    api=saved;g_dsMotionPcmReady=false;g_dsConnected=false;rt.ring.clear();rt.speakerRing.clear();
}
