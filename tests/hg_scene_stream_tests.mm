#define UFR_GUARD_TESTING 1
#include "../UFRResolutionGuard.mm"
#include <array>
#include <thread>
#include <limits>

static unsigned sceneCalls;
static const void* sceneMethod;
static void* sceneSelf;
static std::array<uint8_t,68> sceneReceived;
static void scene_record(void* self,const void* source,const void* method)
{
    ++sceneCalls;sceneSelf=self;sceneMethod=method;
    memcpy(sceneReceived.data(),source,sceneReceived.size());
}
static void check(bool ok,const char* text)
{if(!ok){fprintf(stderr,"FAIL: %s\n",text);exit(1);}}
static void put(std::array<uint8_t,68>& s,size_t at,float value)
{memcpy(s.data()+at,&value,4);}
static float get(const std::array<uint8_t,68>& s,size_t at)
{float v;memcpy(&v,s.data()+at,4);return v;}
static std::array<uint8_t,68> source_fixture()
{
    std::array<uint8_t,68> s={};
    const float floats[]={-1269.19446f,83.51791f,128,96,-1,256,1024,2048,128,96,128,96,16,128};
    memcpy(s.data(),floats,sizeof(floats));memset(s.data()+56,1,11);s[67]=0xa5;
    return s;
}
static void submit(void* self,const std::array<uint8_t,68>& source,const void* method)
{
#ifdef UFR_HG_SCENE_STREAM_API
    ufr_hg_scene_stream_hook(self,source.data(),method);
#else
    // Existing implementation has no scene-source policy; exercise its real
    // pass-through behavior before adding the new adapter.
    scene_record(self,source.data(),method);
#endif
}
static void test_scene_trampoline()
{
#if defined(__arm64__) && defined(UFR_HG_SCENE_STREAM_API)
    const size_t page=(size_t)getpagesize();
    auto* code=(uint8_t*)mmap(nullptr,page,PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE,-1,0);
    check(code!=MAP_FAILED,"scene wrapper fixture allocation");
    // Exact inspected wrapper prologue, matching restores and a tail-call to
    // the recorder. Force the far trampoline used by the large Unity image.
    const uint32_t body[]={0xa9bd57f6,0xa9014ff4,0xa9027bfd,0x910083fd,
        0xa9427bfd,0xa9414ff4,0xa8c357f6,0x58000050,0xd61f0200};
    void* callback=(void*)scene_record;
    memcpy(code,body,sizeof(body));memcpy(code+sizeof(body),&callback,sizeof(callback));
    sys_icache_invalidate(code,sizeof(body)+sizeof(callback));
    check(!mprotect(code,page,PROT_READ|PROT_EXEC),"scene wrapper fixture executable");
    auto setter=(UFRHGSceneStreamSet)code;
    alignas(8) uint8_t native[32]={};void* scene=native;int method=73;
    auto request=source_fixture();const unsigned before=sceneCalls;
    setter(&scene,request.data(),&method);
    check(sceneReceived==request && sceneSelf==&scene && sceneMethod==&method,
        "unhooked inspected machine-code wrapper forwards exact ABI");
    g_hgSceneStreamOriginal=nullptr;
    check(ufr_trace_entry(code,(void*)ufr_hg_scene_stream_hook,&g_hgSceneStreamOriginal,
        "scene wrapper far ABI fixture",false),"real far scene trampoline installed");
    g_hgSceneStreamEnabled.store(true);g_hgSceneStreamRadius.store(384);
    for(unsigned i=0;i<100;++i){
        put(request,0,-1200.0f+(float)i);
        setter(&scene,request.data(),&method);
        check(get(sceneReceived,0)==get(request,0) && get(sceneReceived,12)==384 &&
            get(sceneReceived,8)==384 && sceneSelf==&scene && sceneMethod==&method,
            "far trampoline keeps current position/self/method while applying both floors");
    }
    g_hgSceneStreamEnabled.store(false);setter(&scene,request.data(),&method);
    check(sceneReceived==request && sceneCalls==before+102,
        "real trampoline OFF forwards current request exactly once");
    // Entry patch and trampoline intentionally remain mapped until exit.
#endif
}
int main()
{
    @autoreleasepool {
        alignas(8) uint8_t nativeScene[0x80]={};void* scene=nativeScene;int method=42;
        const auto input=source_fixture();
#ifdef UFR_HG_SCENE_STREAM_API
        g_hgSceneStreamOriginal=(void*)scene_record;
        g_hgSceneStreamEnabled.store(true);g_hgSceneStreamRadius.store(384);
#endif
        submit(&scene,input,&method);
        check(get(sceneReceived,12)==384 && get(sceneReceived,8)==384,
            "96/128m request reaches original setter with complete-scene/chunk radii 384/384m");
        check(sceneCalls==1 && sceneSelf==&scene && sceneMethod==&method,"original setter and ABI run exactly once");
        check(input==source_fixture(),"caller source remains byte-for-byte unchanged");
        for(size_t i=0;i<68;++i)if(i<8 || i>=16)
            check(sceneReceived[i]==input[i],"position, other layers, enables and padding are preserved");
        nativeScene[5]=0xf1;nativeScene[6]=0x9b;nativeScene[7]=0x7e;
        submit(&scene,input,&method);
        check(get(sceneReceived,12)==384,"mode is a single byte; adjacent state bytes do not disable Stream mode");
        memset(nativeScene+5,0,3);
        alignas(8) uint8_t secondNative[0x80]={};void* secondScene=secondNative;
        auto moved=input;put(moved,0,1932);put(moved,4,-73);
        submit(&secondScene,moved,&method);
        check(sceneSelf==&secondScene && get(sceneReceived,0)==1932 && get(sceneReceived,4)==-73,
            "a new scene uses its current position without replaying the previous source");
        void* nullScene=nullptr;submit(&nullScene,input,&method);
        check(sceneReceived==input,"a null native scene is passed to the original without policy dereference");
        auto larger=input;put(larger,8,512);put(larger,12,1024);submit(&scene,larger,&method);
        check(sceneReceived==larger,"existing larger radii are never reduced");
        auto mixed=input;put(mixed,12,512);submit(&scene,mixed,&method);
        check(get(sceneReceived,12)==512 && get(sceneReceived,8)==384,"native chunk clamp cannot defeat requested floor");
#ifdef UFR_HG_SCENE_STREAM_API
        g_hgSceneStreamRadius.store(1024); submit(&scene,input,&method);
        check(get(sceneReceived,12)==1024 && get(sceneReceived,8)==1024,
            "verified distant mountain coverage reaches the real setter at 1024/1024m");
        for(size_t i=0;i<68;++i) if(i<8 || i>=16)
            check(sceneReceived[i]==input[i],"1024m coverage preserves every other source byte");
        g_hgSceneStreamRadius.store(1025); submit(&scene,input,&method);
        check(sceneReceived==input,"coverage above the verified 1024m bound is refused");
        g_hgSceneStreamRadius.store(384);
        g_hgSceneStreamAllLayers.store(true);
        auto layered=input;
        put(layered,12,96); put(layered,16,-1); put(layered,20,256); put(layered,24,1024);
        put(layered,28,2048); put(layered,32,128); put(layered,36,96); put(layered,40,128);
        put(layered,44,96); put(layered,48,16); put(layered,52,128);
        submit(&scene,layered,&method);
        check(get(sceneReceived,8)==384 && get(sceneReceived,12)==384,
            "all-layer policy couples chunk and Default floors");
        check(get(sceneReceived,16)==-1 && get(sceneReceived,24)==1024 && get(sceneReceived,28)==2048,
            "all-layer policy preserves Persistent and larger HLOD radii");
        check(get(sceneReceived,20)==384 && get(sceneReceived,32)==384 && get(sceneReceived,48)==384,
            "all-layer policy raises enabled fine layers that were below the floor");
        g_hgSceneStreamAllLayers.store(false);
#endif
        for(float sentinel:{-1.0f,0.0f,std::numeric_limits<float>::quiet_NaN()}){
            auto s=input;put(s,12,sentinel);submit(&scene,s,&method);
            check(sceneReceived==s,"disabled or nonfinite default layer is passed through exactly");
            s=input;put(s,8,sentinel);submit(&scene,s,&method);
            check(sceneReceived==s,"disabled or nonfinite chunk source is passed through exactly");
        }
        auto disabled=input;disabled[56]=0;submit(&scene,disabled,&method);
        check(sceneReceived==disabled,"disabled Default layer stays disabled");
        auto malformed=input;malformed[60]=2;submit(&scene,malformed,&method);
        check(sceneReceived==malformed,"unrecognized bool layout fails closed");
        auto otherMode=input;nativeScene[4]=1;submit(&scene,otherMode,&method);
        check(sceneReceived==otherMode,"nondefault streaming mode is preserved");nativeScene[4]=0;
#ifdef UFR_HG_SCENE_STREAM_API
        g_hgSceneStreamEnabled.store(false);submit(&scene,input,&method);
        check(sceneReceived==input,"OFF immediately forwards original radius request");
        g_hgSceneStreamEnabled.store(true);
        std::thread background([&]{submit(&scene,input,&method);});background.join();
        check(sceneReceived==input,"nonmain-thread source is preserved");
        g_guardStopping.store(true);submit(&scene,input,&method);
        check(sceneReceived==input,"termination forwards without policy or Foundation work");
        g_guardStopping.store(false);
#endif
        test_scene_trampoline();
        puts("PASS: scene loading radius, immutable source, scene/mode/thread/OFF/lifecycle boundaries and real far wrapper ABI");
    }
}
