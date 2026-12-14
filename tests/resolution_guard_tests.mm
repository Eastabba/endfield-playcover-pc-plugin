#define UFR_GUARD_TESTING 1
#include "../UFRResolutionGuard.mm"
#include <condition_variable>
#include <thread>
static int32_t realWidth = 3024;

static void require(bool ok, const char* message)
{
    if (!ok) { fprintf(stderr,"FAIL: %s\n",message); exit(1); }
}
static void test_native_profile_identity(void)
{
    struct ImageFixture { mach_header_64 header; uuid_command uuid; } image={};
    image.header.magic=MH_MAGIC_64;image.header.ncmds=1;image.header.sizeofcmds=sizeof(uuid_command);
    image.uuid.cmd=LC_UUID;image.uuid.cmdsize=sizeof(uuid_command);
    const uint8_t inspected163[16]={0x40,0xb9,0xc9,0x54,0x02,0x07,0x3f,0xd5,0x9e,0x81,0xe3,0x87,0xd0,0x87,0xd4,0x80};
    memcpy(image.uuid.uuid,inspected163,16);
    const auto* selected=ufr_guard_build_profile((mach_header*)&image.header);
    require(selected && !strcmp(selected->version,"1.6.3"),"inspected 1.6.3 identity admits its native layout");
    image.uuid.uuid[15]^=1;
    require(!ufr_guard_build_profile((mach_header*)&image.header),"a different build never admits known field writes");
    const uint8_t inspected153[16]={0x48,0x6c,0x6d,0x78,0x0f,0x31,0x3e,0x7e,0xa3,0xae,0xfa,0xc2,0x6e,0xd5,0x2c,0xed};
    memcpy(image.uuid.uuid,inspected153,16);
    selected=ufr_guard_build_profile((mach_header*)&image.header);
    require(selected && !strcmp(selected->version,"1.5.3"),"inspected previous client retains its native layout");
    image.uuid.cmdsize=sizeof(load_command);
    require(!ufr_guard_build_profile((mach_header*)&image.header),"a truncated UUID command cannot admit a layout");
}
static void test_recovery_transitions(void)
{
    UFRGuardRecovery recovery;
    const uint64_t target = ufr_guard_pack(3024,1890);
    for (unsigned cycle = 0; cycle < 12; ++cycle) {
        require(recovery.request(true,true,1920,1200,target), "a later desktop transition can recover after previous success");
        require(!recovery.request(true,true,3024,1890,target), "confirmed target does not issue another request");
    }
    UFRGuardRecovery failed;
    for (unsigned attempt=0;attempt<3;++attempt)
        require(failed.request(true,true,1920,1200,target), "transient surface failure permits bounded retries");
    require(!failed.request(true,true,1920,1200,target), "continuous failure cannot create an endless resize loop");
    require(!failed.request(true,true,3024,1890,target), "success clears retry budget without making a request");
    require(failed.request(true,true,1920,1200,target), "success restores retry budget for future transitions");
    require(!failed.request(true,false,1920,1200,target), "background state never schedules a resize");
    require(!failed.request(false,true,1920,1200,target), "disabled guard never schedules a resize");
    require(!failed.request(true,true,1920,1200,0), "unmeasured target never schedules a resize");
}
struct RequestRecord { int32_t width, height, mode, refresh, calls; };
static void platform_record(void* self,int32_t w,int32_t h,int32_t mode,int32_t refresh)
{
    auto* record = (RequestRecord*)self;
    record->width=w;record->height=h;record->mode=mode;record->refresh=refresh;++record->calls;
}
static void test_platform_arguments(void)
{
    g_resolutionGuardOriginalPlatform = (void*)platform_record;
    g_resolutionGuardTarget.store(ufr_guard_pack(3024,1890));
    g_resolutionGuardEnabled.store(true);
    RequestRecord record = {};
    for (int i=0;i<200;++i) {
        int mode = (i%5)-1, refresh = (i%3) ? 120 : -1;
        ufr_guard_platform_hook(&record,1920,1200,mode,refresh);
        require(record.width==3024 && record.height==1890,"every lower same-aspect platform request is raised");
        require(record.mode==mode && record.refresh==refresh,"fullscreen mode, refresh and original self are preserved");
    }
    require(record.calls==200,"original platform setter called exactly once per request");
    const int pairs[][2] = {{3840,2400},{3024,1890},{1920,1080},{0,0},{-1,-1},{3840,1200},{1920,2400}};
    for (const auto& pair:pairs) {
        ufr_guard_platform_hook(&record,pair[0],pair[1],3,0);
        require(record.width==pair[0] && record.height==pair[1],"larger, other-aspect, mixed and sentinel requests pass through");
    }
    g_resolutionGuardEnabled.store(false);
    ufr_guard_platform_hook(&record,1920,1200,-1,120);
    require(record.width==1920 && record.height==1200,"guard off restores original request behavior");
}
static void test_real_native_trampoline(void)
{
#if defined(__arm64__)
    size_t page=(size_t)getpagesize();
    auto* code=(uint32_t*)mmap(nullptr,page,PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE,-1,0);
    require(code!=MAP_FAILED,"native trampoline fixture allocated");
    const uint32_t body[]={0xa9bf7bfd,0x910003fd,0xd503201f,0xd503201f,
        0x29000801,0x29011003,0xb9401005,0x110004a5,0xb9001005,0xa8c17bfd,0xd65f03c0};
    memcpy(code,body,sizeof(body));sys_icache_invalidate(code,sizeof(body));
    require(!mprotect(code,page,PROT_READ|PROT_EXEC),"native trampoline fixture executable");
    auto set=(UFRGuardPlatformSet)code;
    RequestRecord record={};set(&record,1920,1200,-1,120);
    require(record.width==1920 && record.height==1200 && record.mode==-1 && record.refresh==120 && record.calls==1,
        "unhooked actual machine-code setter preserves baseline arguments");
    g_resolutionGuardOriginalPlatform=nullptr;
    require(ufr_trace_entry(code,(void*)ufr_guard_platform_hook,&g_resolutionGuardOriginalPlatform,"guard platform ABI fixture",false),
        "native entry trampoline installed with verified prologue");
    g_resolutionGuardEnabled.store(true);g_resolutionGuardTarget.store(ufr_guard_pack(3024,1890));
    for(int i=0;i<100;++i) set(&record,1920,1200,-1,120);
    require(record.width==3024 && record.height==1890 && record.mode==-1 && record.refresh==120 && record.calls==101,
        "real native trampoline continuously guards sizes and preserves non-size ABI");
    g_resolutionGuardEnabled.store(false);set(&record,1920,1200,3,-1);
    require(record.width==1920 && record.height==1200 && record.mode==3 && record.refresh==-1 && record.calls==102,
        "disabled native trampoline forwards unchanged arguments");
    // The executable fixture and trampoline live until process exit.
#endif
}
struct PolicyRecord { int32_t taau,back,mode,calls;bool read;const void* method; };
static void policy_record(void* self,int32_t taau,int32_t back,int32_t mode,bool read,const void* method)
{
    auto* result=(PolicyRecord*)self;
    result->taau=taau;result->back=back;result->mode=mode;result->read=read;result->method=method;++result->calls;
}
static void test_policy_after_screen_regression(void)
{
    // A policy floor coupled to the now-lower Screen height loses this case.
    realWidth=1920;
    g_guardOriginalPolicy=(void*)policy_record;
    g_resolutionGuardEnabled.store(true);g_resolutionGuardTarget.store(ufr_guard_pack(3024,1890));
    PolicyRecord record={};int method=42;
    guard_policy_hook(&record,1200,1200,-1,true,&method);
    require(record.taau==1890 && record.back==1890,"policy uses real cached view target after screen regression");
    require(record.calls==1 && record.mode==-1 && record.read && record.method==&method,"original policy self, bool, method and mode preserved");
    guard_policy_hook(&record,-1,0,3,false,&method);
    require(record.taau==-1 && record.back==0 && record.mode==3 && !record.read,"policy native-size sentinels and bool pass through");
    guard_policy_hook(&record,2400,2160,0,true,&method);
    require(record.taau==2400 && record.back==2160,"larger valid policy limits stay untouched");
}
static uint32_t recordedTag;
static float recordedTagBias,recordedParentBias;
static unsigned recordedTagCalls,recordedParentCalls;
static uint8_t* recordedCulling;
static std::mutex setterFixtureMutex;
static std::condition_variable setterFixtureCV;
static std::atomic<unsigned> blockedSetterKind{0};
static bool setterEntered,releaseSetter,disableStarted,disableFinished;
static void pause_original_write(unsigned kind)
{
    unsigned expected=kind;
    if(!blockedSetterKind.compare_exchange_strong(expected,0)) return;
    std::unique_lock<std::mutex> lock(setterFixtureMutex);
    setterEntered=true;setterFixtureCV.notify_all();
    require(setterFixtureCV.wait_for(lock,std::chrono::seconds(3),[]{return releaseSetter;}),
        "paused original setter is released without a deadlock");
}
static void tag_record(uint32_t tag,float bias)
{
    pause_original_write(1);
    recordedTag=tag;recordedTagBias=bias;++recordedTagCalls;
    if(recordedCulling && tag<35){float squared=bias*bias,negative=-std::min(squared,1.0f);memcpy(recordedCulling+0x17c+4*tag,&squared,4);memcpy(recordedCulling+0x57c+4*tag,&negative,4);}
}
static void parent_record(float bias)
{
    pause_original_write(2);
    recordedParentBias=bias;++recordedParentCalls;
    if(recordedCulling){float squared=bias*bias;memcpy(recordedCulling+0x178,&squared,4);}
}
static void* float_fixture(const uint32_t* body,size_t bytes,void* callback)
{
    size_t page=(size_t)getpagesize();
    auto code=(uint8_t*)mmap(nullptr,page,PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE,-1,0);
    require(code!=MAP_FAILED,"float ABI machine fixture allocated");
    memcpy(code,body,bytes);memcpy(code+bytes,&callback,8);
    sys_icache_invalidate(code,bytes+8);
    require(!mprotect(code,page,PROT_READ|PROT_EXEC),"float ABI machine fixture executable");
    return code;
}
static void test_hg_native_float_abi(void)
{
#if defined(__arm64__)
    require(ufr_relocatable_window_instruction(0x1e204008),"inspected parent scalar fmov is safely relocatable");
    // Exact four-instruction prologues from the inspected setters, followed
    // by restoration and an absolute tail-call into the recording original.
    const uint32_t tagCode[]={0x6dbd23e9,0xa9014ff4,0xa9027bfd,0x910083fd,
        0xa9427bfd,0xa9414ff4,0x6cc323e9,0x58000050,0xd61f0200};
    const uint32_t parentCode[]={0x6dbe23e9,0xa9017bfd,0x910043fd,0x1e204008,
        0xa9417bfd,0x6cc223e9,0x58000050,0xd61f0200};
    auto tag=(UFRNativeTagBiasSet)float_fixture(tagCode,sizeof(tagCode),(void*)tag_record);
    auto parent=(UFRNativeParentBiasSet)float_fixture(parentCode,sizeof(parentCode),(void*)parent_record);
    tag(6,8);parent(8);
    require(recordedTag==6 && recordedTagBias==8 && recordedParentBias==8,"unhooked uint/float ABI matches real setter layout");
    require(ufr_trace_entry((void*)tag,(void*)ufr_hg_lod_tag_hook,&g_hgLODOriginalTag,"HG tag float ABI fixture",false),"HG tag native trampoline installs");
    require(ufr_trace_entry((void*)parent,(void*)ufr_hg_lod_parent_hook,&g_hgLODOriginalParent,"HG parent float ABI fixture",false),"HG parent native trampoline installs");
    g_hgLODEnabled.store(true);g_hgLODQuality.store(2);
    g_hgLODLegacyParentPulseVerified.store(true);
    for(unsigned i=0;i<100;i++){tag(6,8);parent(8);}
    require(recordedTag==6 && recordedTagBias==.125f && recordedParentBias==1,"native trampolines preserve integer tag and correct floating-point policy");
    require(recordedTagCalls==101 && recordedParentCalls==101,"original native setters run exactly once per request");
    tag(6,1e-7f);parent(1e-7f);
    require(recordedTagBias==1e-7f && recordedParentBias==1e-7f,"native game force-detail requests survive hooks");
    parent(8);require(recordedParentBias==1e-7f,"legacy periodic parent8 pulse cannot erase tiny game request");
    g_hgLODManagedRawBridge.store(true);g_hgLODLegacyParentPulseVerified.store(false);parent(8);
    require(recordedParentBias==1 && g_hgLODRequestedParent.load()==8,
        "source-built main preserves genuine raw8 provenance after a tiny request");
    g_hgLODManagedRawBridge.store(false);
    parent(1e-7f);parent(8);
    require(recordedParentBias==1 && g_hgLODRequestedParent.load()==8,
        "an unidentified main never adopts the legacy pulse heuristic");
    tag(35,8);require(recordedTagBias==8 && recordedTag==35,"unidentified art tags forwarded unchanged");
    g_hgLODEnabled.store(false);tag(6,8);parent(8);
    require(recordedTagBias==8 && recordedParentBias==8,"disabled native LOD hooks forward exact requests");
    float requested;
    require(ufr_hg_lod_api_equivalent(64,-1,requested) && requested==8,"native squared baseline has reversible API equivalent");
    require(!ufr_hg_lod_api_equivalent(64,-64,requested),"noncanonical negative-variant state is not guessed");
#endif
}
static void seed_culling(uint8_t* bytes)
{
    memset(bytes,0,0x1000);float squared=64,negative=-1;
    memcpy(bytes+0x178,&squared,4);
    for(unsigned tag=0;tag<35;tag++){memcpy(bytes+0x17c+4*tag,&squared,4);memcpy(bytes+0x57c+4*tag,&negative,4);}
}
static void test_hg_system_lifecycle(void)
{
    alignas(8) uint8_t cullingA[0x1000],cullingB[0x1000],manager[0xb0]={};
    seed_culling(cullingA);seed_culling(cullingB);void* slot=manager;
    memcpy(manager+0xa8,&(recordedCulling=cullingA),sizeof(void*));
    g_hgLODUnityBase=(uintptr_t)&slot-0x1371eea0;
    g_hgLODParentInstalled=true;g_hgLODTagInstalled=true;
    g_hgLODOriginalTag=(void*)tag_record;g_hgLODOriginalParent=(void*)parent_record;
    g_hgLODCulling=nullptr;for(auto& flag:g_hgLODHasTags)flag.store(false);g_hgLODHasParent.store(false);
    g_hgLODEnabled.store(false);ufr_hg_lod_tick(true,2);
    float squared;memcpy(&squared,cullingA+0x194,4);
    require(squared==.015625f,"already-initialized native art tags are actually adjusted");
    recordedCulling=cullingB;memcpy(manager+0xa8,&recordedCulling,8);
    // The new system receives a game setter before its next timer tick.
    ufr_hg_lod_tag_hook(6,2);ufr_hg_lod_parent_hook(1e-7f);
    ufr_hg_lod_tick(true,2);ufr_hg_lod_tick(false,2);
    memcpy(&squared,cullingB+0x194,4);
    require(squared==4,"new-system original tag request survives pre-timer hook and disabling");
    require(recordedParentBias==1e-7f,"new-system tiny parent request restores after disabling");
    ufr_hg_lod_tick(true,2);
    void* savedSlot=slot;slot=nullptr;ufr_hg_lod_tick(false,2);
    require(g_hgLODPendingRestore.load(),"temporarily unavailable culling retains pending restoration");
    slot=savedSlot;ufr_hg_lod_tick(false,2);memcpy(&squared,cullingB+0x194,4);
    require(squared==4 && !g_hgLODPendingRestore.load(),"pending restoration finishes when the real system returns");
    recordedCulling=nullptr;g_hgLODUnityBase=0;
    g_hgLODParentInstalled=false;g_hgLODTagInstalled=true;
    ufr_hg_lod_tick(true,2);
    require(!g_hgLODEnabled.load() && !ufr_hg_lod_policy_owner(),"refused partial installation never activates policy or claims ownership");
    ufr_hg_lod_tag_hook(6,2);
    require(recordedTagBias==2,"installed half of refused gate forwards original tag request");
    g_hgLODParentInstalled=true;
    require(ufr_hg_lod_policy_owner(),"complete native hooks own originals even when policy is disabled");
}
static void test_hg_disable_during_original_write(void)
{
    alignas(8) uint8_t culling[0x1000],manager[0xb0]={};void* slot=manager;
    seed_culling(culling);recordedCulling=culling;memcpy(manager+0xa8,&recordedCulling,8);
    g_hgLODUnityBase=(uintptr_t)&slot-0x1371eea0;
    g_hgLODParentInstalled=true;g_hgLODTagInstalled=true;
    g_hgLODOriginalParent=(void*)parent_record;g_hgLODOriginalTag=(void*)tag_record;
    g_hgLODCulling=nullptr;for(auto& flag:g_hgLODHasTags)flag.store(false);g_hgLODHasParent=false;
    for(unsigned kind:{2u,1u}){
        ufr_hg_lod_tick(true,2);
        setterEntered=releaseSetter=disableStarted=disableFinished=false;
        blockedSetterKind.store(kind);
        std::thread setter([kind]{@autoreleasepool {
            if(kind==1) ufr_hg_lod_tag_hook(6,2);else ufr_hg_lod_parent_hook(2);
        }});
        {
            std::unique_lock<std::mutex> lock(setterFixtureMutex);
            require(setterFixtureCV.wait_for(lock,std::chrono::seconds(3),[]{return setterEntered;}),
                "worker setter pauses inside the original before writing its cap");
        }
        // A serialized implementation owns the request mutex in the paused
        // original. Otherwise release only AFTER disable finishes, reproducing
        // the stale enabled write without relying on arbitrary sleep timing.
        std::thread unblocker([]{
            std::unique_lock<std::mutex> requestLock(g_hgLODRequestMutex,std::try_to_lock);
            bool serialized=!requestLock.owns_lock();
            if(requestLock.owns_lock()) requestLock.unlock();
            std::unique_lock<std::mutex> lock(setterFixtureMutex);
            require(setterFixtureCV.wait_for(lock,std::chrono::seconds(3),[serialized]{
                return serialized ? disableStarted : disableFinished;
            }),"disable and blocked original have a bounded completion path");
            releaseSetter=true;setterFixtureCV.notify_all();
        });
        {
            std::lock_guard<std::mutex> lock(setterFixtureMutex);
            disableStarted=true;setterFixtureCV.notify_all();
        }
        ufr_hg_lod_tick(false,2);
        {
            std::lock_guard<std::mutex> lock(setterFixtureMutex);
            disableFinished=true;setterFixtureCV.notify_all();
        }
        setter.join();unblocker.join();
        float squared;memcpy(&squared,culling+(kind==1?0x194:0x178),4);
        require(squared==4 && !g_hgLODEnabled.load() && !g_hgLODPendingRestore.load(),
            "disabled restoration follows every in-flight cap and preserves the raw request");
    }
    recordedCulling=nullptr;g_hgLODUnityBase=0;
}
// Independent layout fixture from 1.6.3 setter disassembly. A regression to
// the previous manager slot or +0x178/+0x17c fields must leave this uncapped.
static void client163_tag_record(uint32_t tag,float bias)
{
    recordedTag=tag;recordedTagBias=bias;++recordedTagCalls;
    if(recordedCulling && tag<35){float squared=bias*bias,negative=-std::min(squared,1.0f);
        memcpy(recordedCulling+0x1bc+4*tag,&squared,4);memcpy(recordedCulling+0x5bc+4*tag,&negative,4);}
}
static void client163_parent_record(float bias)
{
    recordedParentBias=bias;++recordedParentCalls;
    if(recordedCulling){float squared=bias*bias;memcpy(recordedCulling+0x1b8,&squared,4);}
}
static void test_hg_client163_layout(void)
{
    alignas(8) uint8_t culling[0x1000]={},manager[0x100]={};void* slot=manager;
    float squared=64,negative=-1;
    memcpy(culling+0x1b8,&squared,4);
    for(unsigned i=0;i<35;i++){memcpy(culling+0x1bc+i*4,&squared,4);memcpy(culling+0x5bc+i*4,&negative,4);}
    recordedCulling=culling;memcpy(manager+0xa0,&recordedCulling,8);
    g_hgLODProfile=&kUFRNativeBuildProfiles[1];
    g_hgLODUnityBase=(uintptr_t)&slot-0x177ba5e0;
    g_hgLODParentInstalled=true;g_hgLODTagInstalled=true;
    g_hgLODOriginalParent=(void*)client163_parent_record;g_hgLODOriginalTag=(void*)client163_tag_record;
    g_hgLODCulling=nullptr;for(auto& flag:g_hgLODHasTags)flag.store(false);g_hgLODHasParent=false;
    g_hgLODEnabled=false;ufr_hg_lod_tick(true,2);
    memcpy(&squared,culling+0x1d4,4);
    require(squared==.015625f,"client 1.6.3 actual tag6 field is capped through its manager layout");
    ufr_hg_lod_tag_hook(6,2);ufr_hg_lod_parent_hook(2);ufr_hg_lod_tick(false,2);
    memcpy(&squared,culling+0x1d4,4);
    require(squared==4 && recordedParentBias==2,"client 1.6.3 disables and restores exact original requests");
    recordedCulling=nullptr;g_hgLODUnityBase=0;g_hgLODOriginalTag=nullptr;g_hgLODOriginalParent=nullptr;
}
static int32_t read_width(void) { return realWidth; }
static unsigned inputOriginalCalls;
static void input_recompute(void* self)
{
    ++inputOriginalCalls;
    auto* bytes = (uint8_t*)self;
    int32_t key;
    memcpy(&key,bytes+0x14,4);
    if (!key) {
        key=1512;float scale=(float)realWidth/key;
        memcpy(bytes+0x14,&key,4);memcpy(bytes+0x10,&scale,4);
    }
}
static void test_input_cache(void)
{
    alignas(8) uint8_t self[32] = {};
    float scale = 1920.f/1512.f; int32_t key=1512;
    memcpy(self+0x10,&scale,4);memcpy(self+0x14,&key,4);
    g_resolutionGuardOriginalInput=(void*)input_recompute;
    g_resolutionGuardWidth=read_width;
    g_resolutionGuardEnabled.store(false);
    g_resolutionGuardInputEnabled.store(false);
    ufr_guard_input_hook(self);
    memcpy(&scale,self+0x10,4);memcpy(&key,self+0x14,4);
    require(scale==1920.f/1512.f && key==1512,"input-only guard disabled forwards a stale cache unchanged");
    g_resolutionGuardInputEnabled.store(true);
    ufr_guard_input_hook(self);
    memcpy(&scale,self+0x10,4);memcpy(&key,self+0x14,4);
    require(scale==2.f && key==1512,"stale input cache is recomputed by original method using actual screen width");
    uint64_t refreshes=g_resolutionGuardInputRefreshes.load();
    for (int i=0;i<200;++i) ufr_guard_input_hook(self);
    require(inputOriginalCalls==202 && g_resolutionGuardInputRefreshes.load()==refreshes,"valid scale cache stays untouched and original polling continues");
    realWidth=1920;ufr_guard_input_hook(self);memcpy(&scale,self+0x10,4);
    require(std::abs(scale*1512.f-1920.f)<1.f,"input cache follows a real resized screen without a fixed scale override");
    g_resolutionGuardInputEnabled.store(false);
    g_resolutionGuardOriginalInput=nullptr;g_resolutionGuardWidth=nullptr;
    realWidth=3024;
}
int main(void)
{
    @autoreleasepool {
        g_hgLODProfile=&kUFRNativeBuildProfiles[0];
        test_native_profile_identity();
        test_recovery_transitions();test_platform_arguments();test_input_cache();
        test_real_native_trampoline();test_policy_after_screen_regression();
        test_hg_native_float_abi();
        test_hg_system_lifecycle();
        test_hg_disable_during_original_write();
        test_hg_client163_layout();
        puts("PASS: resolution/input recovery, native uint/float trampolines, HG direction and culling lifecycle");
    }
}
