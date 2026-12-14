// Four-channel Wwise speaker sink state and audio handoff.
#pragma once
#include <new>

// iOS Init binds exactly Controller_Speaker (0x4f89faa7) to No_Output
// (0x8a218ef8). Use a real secondary output with a private device token, so
// other empty sinks keep their native behavior. This is not a hardware ID.
static constexpr uint32_t kUFRSpeakerSinkDevice = 0x55465201u;
static std::atomic<void*> g_audioSpeakerSinkInstance{nullptr};
static void** g_audioSpeakerNativeVtable = nullptr;
using UFRSpeakerFactory = void*(*)(void*);
static UFRSpeakerFactory g_audioOriginalSpeakerFactory = nullptr;
struct UFRSpeakerSinkState {
    void* table[17]{}; // retain the two Itanium prefix entries and all 15 slots
    void** original = nullptr;
    bool qualified = false;
    bool consumed = false;
    uint16_t quantum = 0;
};
static UFRSpeakerSinkState* ufr_audio_speaker_sink_state(void* self)
{
    return (UFRSpeakerSinkState*)((char*)*(void***)self - 2 * sizeof(void*));
}
static bool ufr_audio_speaker_sink_identity(uint32_t device, uint32_t plugin)
{
    return device == kUFRSpeakerSinkDevice && plugin == 0x00b50007u;
}
static int ufr_audio_speaker_sink_init(void* self, void* allocator, void* context, void* parameters, void* format)
{
    auto* state = ufr_audio_speaker_sink_state(self);
    uint32_t device = UINT32_MAX, plugin = 0;
    if (ufr_audio_readable(context, 8) && ufr_audio_readable(*(void***)context, 40)) {
        auto get = (int(*)(void*,uint32_t*,uint32_t*))(*(void***)context)[4];
        Dl_info image{};
        if (get && dladdr((void*)get,&image) && image.dli_fname &&
            strstr(image.dli_fname,"/UnityFramework.framework/UnityFramework")) get(context,&device,&plugin);
    }
    bool identified = ufr_audio_speaker_sink_identity(device, plugin) && ufr_audio_readable(format, 8);
    if (identified) state->quantum=ufr_audio_sink_quantum(context);
    if (identified) ((uint32_t*)format)[1] = 0x3102; // standard FL/FR, before native caches it
    auto init = (int(*)(void*,void*,void*,void*,void*))state->original[7];
    int result = init(self,allocator,context,parameters,format);
    state->qualified = identified && state->quantum && result == 1 && ((uint32_t*)format)[0] == 48000 &&
                       ((uint32_t*)format)[1] == 0x3102;
    if (identified) {
        ++g_audioSpeakerSinkInits; g_audioSpeakerSinkResult = result;
        g_audioSpeakerSinkRate = ((uint32_t*)format)[0];
        g_audioSpeakerSinkChannels = ((uint32_t*)format)[1] & 0xff;
        ULog("[HID-audio] identified Speaker/No_Output Init result=%d device=0x%x rate=%u config=0x%x qualified=%d",
             result,device,((uint32_t*)format)[0],((uint32_t*)format)[1],state->qualified);
    }
    if (state->qualified) {
        g_audioSpeakerSinkInstance.store(self,std::memory_order_release);
        g_audioSpeakerSourceActive.store(true,std::memory_order_release);
    }
    return result;
}
static void ufr_audio_speaker_sink_consume(void* self, void* buffer, float gainStart, float gainEnd)
{
    auto* state = ufr_audio_speaker_sink_state(self);
    ((void(*)(void*,void*,float,float))state->original[14])(self,buffer,gainStart,gainEnd);
    if (!state->qualified) return;
    state->consumed=true;
    const float gains[]{gainStart, gainEnd};
    uint64_t gainBits;
    memcpy(&gainBits, gains, sizeof(gainBits));
    g_audioSpeakerSinkGain.store(gainBits, std::memory_order_relaxed);
    ++g_audioSpeakerSinkConsumes;
    ufr_haptics_push_speaker_pcm(buffer,gainStart,gainEnd);
}
static void ufr_audio_speaker_sink_frame(void* self)
{
    auto* state = ufr_audio_speaker_sink_state(self);
    if (state->qualified) {
        ++g_audioSpeakerSinkFrames;
        if (!state->consumed) ufr_haptics_push_silence(true,state->quantum);
        state->consumed=false;
    }
    ((void(*)(void*))state->original[9])(self);
}
static int ufr_audio_speaker_sink_term(void* self, void* allocator)
{
    auto* state = ufr_audio_speaker_sink_state(self);
    auto term = (int(*)(void*,void*))state->original[2];
    void* expected = self;
    if (g_audioSpeakerSinkInstance.compare_exchange_strong(expected,nullptr)) {
        g_audioSpeakerSourceActive.store(false,std::memory_order_release);
        g_audioSpeakerOutput.store(0,std::memory_order_release);
        g_audioSpeakerOutputState.store(0,std::memory_order_release);
    }
    *(void***)self = state->original;
    int result = term(self,allocator); // original releases self; do not access it after this
    delete state;
    return result;
}
static void* ufr_audio_speaker_sink_factory(void* allocator)
{
    void* self = g_audioOriginalSpeakerFactory(allocator);
    if (!self || *(void***)self != g_audioSpeakerNativeVtable) return self;
    auto* state = new(std::nothrow) UFRSpeakerSinkState;
    if (!state) return self;
    state->original = *(void***)self;
    memcpy(state->table,state->original-2,sizeof(state->table));
    state->table[2+2] = (void*)ufr_audio_speaker_sink_term;
    state->table[2+7] = (void*)ufr_audio_speaker_sink_init;
    state->table[2+9] = (void*)ufr_audio_speaker_sink_frame;
    state->table[2+14] = (void*)ufr_audio_speaker_sink_consume;
    *(void***)self = state->table+2;
    return self;
}
static void ufr_audio_install_speaker_sink()
{
    if (!cfg_hid_speaker()) return;
    struct Registration { void* next; uint32_t type,company,plugin,padding; void* factory; void* params; };
    void** head = (void**)dlsym(RTLD_DEFAULT,"g_pAKPluginList");
    if (!ufr_audio_readable(head,8)) return;
    std::vector<void*> seen;
    for (void* node=*head;node && seen.size()<256;) {
        if (!ufr_audio_readable(node,sizeof(Registration)) || std::find(seen.begin(),seen.end(),node)!=seen.end()) return;
        Registration entry{};memcpy(&entry,node,sizeof(entry));seen.push_back(node);node=entry.next;
        if (entry.type!=7 || entry.company || entry.plugin!=181) continue;
        Dl_info image{};
        if (!dladdr(entry.factory,&image) || !image.dli_fbase || !image.dli_fname ||
            !strstr(image.dli_fname,"/UnityFramework.framework/UnityFramework")) return;
        const auto* build = ufr_wwise_build(image.dli_fbase);
        if (!build) return;
        auto** table = (void**)((char*)image.dli_fbase+build->speakerVtable);
        const uint32_t factoryCode[]={0xa9bf7bfd,0x910003fd,0xf9400008,0xf9400908};
        if (!ufr_audio_readable(table-2,17*sizeof(void*)) ||
            !ufr_audio_readable(entry.factory,sizeof(factoryCode)) || memcmp(entry.factory,factoryCode,sizeof(factoryCode)) ||
            table[7]!=(char*)image.dli_fbase+build->speakerInit || table[14]!=(char*)image.dli_fbase+build->speakerConsume ||
            !ufr_audio_readable(table[14],4) || *(uint32_t*)table[14]!=0xd65f03c0) return;
        g_audioSpeakerNativeVtable=table;
        bool ready=ufr_trace_entry(entry.factory,(void*)ufr_audio_speaker_sink_factory,
                                  (void**)&g_audioOriginalSpeakerFactory,"No_Output identified speaker factory");
        g_audioSpeakerBackendReady.store(ready,std::memory_order_release);
        ULog("[HID-audio] No_Output/Controller_Speaker PCM backend=%s",ready?"ready":"unavailable");
        return;
    }
}
