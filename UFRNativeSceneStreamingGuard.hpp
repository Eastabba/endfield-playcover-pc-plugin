// Native scene-streaming guard with reversible policy application.
#pragma once
#include <pthread.h>
#include <cstddef>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstring>

// Current 1.6.3 StreamingSourceData layout, verified against metadata field
// offsets and native 68-byte getter/setter. This is the scene/chunk system;
// art-tag mesh LOD biases cannot make an absent fine scene render.
#define UFR_HG_SCENE_STREAM_API 1
// The fixed mountain-view 512 -> 1024 -> 512 trial verified additional
// geometry in completed GPU frames at 1024m with identical camera matrices.
// Keep the bound finite; this is a tested source radius, not a memory cap.
static constexpr int32_t kUFRHGSceneStreamMaxRadius=1024;
struct UFRHGSceneStreamSource {
    float position[2];
    float chunkRadius;
    float layerRadius[11];
    uint8_t defaultAreaEnable[11];
    uint8_t padding;
};
static_assert(sizeof(UFRHGSceneStreamSource)==68,"inspected streaming source ABI");
static_assert(offsetof(UFRHGSceneStreamSource,layerRadius)==12,"Default radius offset");
static_assert(offsetof(UFRHGSceneStreamSource,defaultAreaEnable)==56,"enable mask offset");
using UFRHGSceneStreamSet=void(*)(void*,const void*,const void*);
static void* g_hgSceneStreamOriginal=nullptr;
static std::atomic<bool> g_hgSceneStreamEnabled{false};
static std::atomic<bool> g_hgSceneStreamAllLayers{false};
static std::atomic<int32_t> g_hgSceneStreamRadius{384};
static std::atomic<uint64_t> g_hgSceneStreamCalls{0},g_hgSceneStreamRaised{0};
static std::atomic<uint64_t> g_hgSceneStreamChangedLayers{0};
static std::atomic<uint64_t> g_hgSceneStreamChangedChunks{0};
static std::atomic<uintptr_t> g_hgSceneStreamLastScene{0};
static std::atomic<float> g_hgSceneStreamRequestedDefault{0},g_hgSceneStreamRequestedChunk{0};
static std::atomic<float> g_hgSceneStreamSelectedDefault{0},g_hgSceneStreamSelectedChunk{0};
// A separate detail floor follows the PC-medium/high scene profiles (HLOD0
// 384/512m) without forcing every fine layer to the primary 1024m floor. Zero
// means preserve the legacy Default/Chunk-only behavior. allLayers remains an
// explicit diagnostic mode and deliberately wins over this bounded floor.
static std::atomic<int32_t> g_hgSceneStreamDetailRadius{0};
static std::atomic<float> g_hgSceneStreamLastBefore[11]{};
static std::atomic<float> g_hgSceneStreamLastAfter[11]{};
static std::atomic<int32_t> g_hgSceneStreamLastEnabled[11]{};
static bool g_hgSceneStreamInstalled=false;
static unsigned g_hgSceneStreamInstallAttempts=0;
static const char* g_hgSceneStreamGate="waiting for inspected scene submission";

static bool ufr_hg_scene_stream_raise_with_detail(UFRHGSceneStreamSource& source,float radius,
                                                   float detailRadius,bool allLayers=false)
{
    if(!std::isfinite(radius) || radius<128 || radius>kUFRHGSceneStreamMaxRadius ||
       !std::isfinite(source.position[0]) || !std::isfinite(source.position[1]) ||
       !std::isfinite(source.chunkRadius) || source.chunkRadius<=0 || source.chunkRadius>16384 ||
       source.layerRadius[0]<=0 || source.defaultAreaEnable[0]!=1) return false;
    for(unsigned i=0;i<11;++i)
        if(!std::isfinite(source.layerRadius[i]) || source.layerRadius[i]<-1 ||
           source.layerRadius[i]>16384 || source.defaultAreaEnable[i]>1) return false;
    const bool detailEnabled=!allLayers && std::isfinite(detailRadius) &&
        detailRadius>=128 && detailRadius<=kUFRHGSceneStreamMaxRadius;
    const float fineRadius=allLayers ? radius : detailRadius;
    bool needsRaise=source.layerRadius[0]<radius || source.chunkRadius<radius;
    if((allLayers || detailEnabled)) for(unsigned i=1;i<11;++i)
        if(source.defaultAreaEnable[i] && source.layerRadius[i]>=0 && source.layerRadius[i]<fineRadius)
            needsRaise=true;
    if(!needsRaise) return false;
    // Default is a chunk-loaded layer and the native selector clamps its
    // radius to chunkRadius. Both floors are required. The optional all-layer
    // policy only raises enabled non-Persistent layers; disabled areas and the
    // Persistent=-1 sentinel remain untouched.
    source.layerRadius[0]=std::max(source.layerRadius[0],radius);
    source.chunkRadius=std::max(source.chunkRadius,radius);
    if(allLayers || detailEnabled) for(unsigned i=1;i<11;++i)
        if(source.defaultAreaEnable[i] && source.layerRadius[i]>=0)
            source.layerRadius[i]=std::max(source.layerRadius[i],fineRadius);
    return true;
}
[[maybe_unused]] static bool ufr_hg_scene_stream_raise(UFRHGSceneStreamSource& source,float radius,bool allLayers=false)
{
    return ufr_hg_scene_stream_raise_with_detail(source,radius,0,allLayers);
}
static void ufr_hg_scene_stream_record_layers(const float* before,
                                              const UFRHGSceneStreamSource& after)
{
    for(unsigned i=0;i<11;++i){
        g_hgSceneStreamLastBefore[i].store(before[i],std::memory_order_relaxed);
        g_hgSceneStreamLastAfter[i].store(after.layerRadius[i],std::memory_order_relaxed);
        g_hgSceneStreamLastEnabled[i].store(after.defaultAreaEnable[i],std::memory_order_relaxed);
    }
}
static void ufr_hg_scene_stream_hook(void* sceneRef,const void* requested,const void* method)
{
    auto original=(UFRHGSceneStreamSet)__atomic_load_n(&g_hgSceneStreamOriginal,__ATOMIC_ACQUIRE);
    if(!original) return;
    g_hgSceneStreamCalls.fetch_add(1,std::memory_order_relaxed);
    if(!g_guardStopping.load(std::memory_order_acquire) &&
       g_hgSceneStreamEnabled.load(std::memory_order_acquire) && pthread_main_np() && sceneRef && requested){
        auto* scene=*(const uint8_t* const*)sceneRef;
        // Native get_mode uses ldrb: bytes +5..+7 are not part of mode.
        uint8_t mode=0xff;if(scene) memcpy(&mode,scene+4,sizeof(mode));
        if(mode==0){
            UFRHGSceneStreamSource selected;memcpy(&selected,requested,sizeof(selected));
            const float beforeDefault=selected.layerRadius[0],beforeChunk=selected.chunkRadius;
            const bool allLayers=g_hgSceneStreamAllLayers.load(std::memory_order_acquire);
            const float detailRadius=(float)g_hgSceneStreamDetailRadius.load(std::memory_order_relaxed);
            float beforeLayers[11];memcpy(beforeLayers,selected.layerRadius,sizeof(beforeLayers));
            if(ufr_hg_scene_stream_raise_with_detail(selected,
                    (float)g_hgSceneStreamRadius.load(std::memory_order_relaxed),detailRadius,allLayers)){
                ufr_hg_scene_stream_record_layers(beforeLayers,selected);
                uintptr_t previous=g_hgSceneStreamLastScene.exchange((uintptr_t)scene);
                float oldDefault=g_hgSceneStreamRequestedDefault.exchange(beforeDefault);
                float oldChunk=g_hgSceneStreamRequestedChunk.exchange(beforeChunk);
                float oldSelected=g_hgSceneStreamSelectedDefault.exchange(selected.layerRadius[0]);
                g_hgSceneStreamSelectedChunk.store(selected.chunkRadius);
                uint64_t changedLayers=0;
                for(unsigned i=0;i<11;++i) if(beforeLayers[i]!=selected.layerRadius[i])++changedLayers;
                g_hgSceneStreamChangedLayers.fetch_add(changedLayers,std::memory_order_relaxed);
                if(beforeChunk!=selected.chunkRadius)
                    g_hgSceneStreamChangedChunks.fetch_add(1,std::memory_order_relaxed);
                g_hgSceneStreamRaised.fetch_add(1,std::memory_order_relaxed);
                if(previous!=(uintptr_t)scene || oldDefault!=beforeDefault || oldChunk!=beforeChunk ||
                   oldSelected!=selected.layerRadius[0])
                    ULog("[HG-SCENE] complete scene %.7g -> %.7g m, chunk %.7g -> %.7g m; allLayers=%d changedLayers=%llu",
                        beforeDefault,selected.layerRadius[0],beforeChunk,selected.chunkRadius,allLayers,
                        (unsigned long long)changedLayers);
                // The inspected wrapper tail-calls a synchronous 68-byte
                // native copy. Never mutate or retain the caller's source.
                original(sceneRef,&selected,method);
                return;
            }
            // Keep the last real source visible in diagnostics even when the
            // bounded policy has nothing to change on this frame.
            ufr_hg_scene_stream_record_layers(beforeLayers,selected);
        }
    }
    original(sceneRef,requested,method);
}
static bool ufr_hg_scene_stream_install(void)
{
    const auto* unity=ufr_guard_image("UnityFramework");
    const auto* profile=ufr_guard_build_profile(unity);
    if(!profile || !profile->sceneSourceWrapper || !profile->sceneSourceNative){
        g_hgSceneStreamGate="scene source ABI unavailable for this engine UUID";return false;
    }
    auto resolve=(void*(*)(const char*))dlsym(RTLD_DEFAULT,"il2cpp_resolve_icall");
    if(!resolve){g_hgSceneStreamGate="waiting for il2cpp_resolve_icall";return false;}
    void* setter=resolve("UnityEngine.HyperGryph.Streaming.StreamingSceneV2::set_primaryStreamingSourceData_Injected(UnityEngine.HyperGryph.Streaming.StreamingSceneV2&,UnityEngine.HyperGryph.Streaming.StreamingSourceData&)");
    const uintptr_t base=(uintptr_t)unity;
    if((uintptr_t)setter!=base+profile->sceneSourceNative){
        g_hgSceneStreamGate="scene source native icall identity mismatch";return false;
    }
    auto* wrapper=(void*)(base+profile->sceneSourceWrapper);
    // Hook the actual wrapper used by BaseGameScene.Update (not the separate
    // Injected wrapper). This verified stack prologue works with the existing
    // near/far trampoline and needs no SIMD whitelist changes.
    static const uint32_t prologue[]={0xa9bd57f6,0xa9014ff4,0xa9027bfd,0x910083fd};
    std::vector<UFRRegion> regions;
    if(!ufr_regions(wrapper,sizeof(prologue),regions) || memcmp(wrapper,prologue,sizeof(prologue))){
        g_hgSceneStreamGate="scene source wrapper prologue mismatch";return false;
    }
    if(g_hgSceneStreamInstallAttempts++>=3){g_hgSceneStreamGate="scene source hook attempt limit";return false;}
    g_hgSceneStreamInstalled=ufr_trace_entry(wrapper,(void*)ufr_hg_scene_stream_hook,
        &g_hgSceneStreamOriginal,"HG complete-scene streaming radius");
    g_hgSceneStreamGate=g_hgSceneStreamInstalled?"validated inspected scene source submission":"scene source trampoline refused";
    return g_hgSceneStreamInstalled;
}
static void ufr_hg_scene_stream_tick(bool enabled,int32_t radius,bool allLayers=false)
{
    if(!pthread_main_np()) return;
    if(g_guardStopping.load(std::memory_order_acquire)){
        g_hgSceneStreamEnabled.store(false,std::memory_order_release);return;
    }
    if(enabled && !g_hgSceneStreamInstalled) ufr_hg_scene_stream_install();
    bool active=enabled && g_hgSceneStreamInstalled && radius>=128 && radius<=kUFRHGSceneStreamMaxRadius;
    g_hgSceneStreamRadius.store(radius,std::memory_order_relaxed);
    g_hgSceneStreamAllLayers.store(active && allLayers,std::memory_order_release);
    g_hgSceneStreamEnabled.store(active,std::memory_order_release);
    // No cached source replay. The next real per-frame Update supplies its
    // current position/radii, so OFF and scene transitions restore naturally.
}
static NSDictionary* ufr_hg_scene_stream_status(void)
{
    NSMutableArray* before=[NSMutableArray arrayWithCapacity:11];
    NSMutableArray* after=[NSMutableArray arrayWithCapacity:11];
    NSMutableArray* enabled=[NSMutableArray arrayWithCapacity:11];
    for(unsigned i=0;i<11;++i){
        [before addObject:@(g_hgSceneStreamLastBefore[i].load(std::memory_order_relaxed))];
        [after addObject:@(g_hgSceneStreamLastAfter[i].load(std::memory_order_relaxed))];
        [enabled addObject:@(g_hgSceneStreamLastEnabled[i].load(std::memory_order_relaxed)!=0)];
    }
    return @{@"enabled":@(g_hgSceneStreamEnabled.load()),@"allLayers":@(g_hgSceneStreamAllLayers.load()),@"installed":@(g_hgSceneStreamInstalled),
        @"gate":[NSString stringWithUTF8String:g_hgSceneStreamGate],
        @"radiusFloor":@(g_hgSceneStreamRadius.load()),@"calls":@(g_hgSceneStreamCalls.load()),
        @"raised":@(g_hgSceneStreamRaised.load()),@"lastScene":@(g_hgSceneStreamLastScene.load()),
        @"requestedDefault":@(g_hgSceneStreamRequestedDefault.load()),
        @"requestedChunk":@(g_hgSceneStreamRequestedChunk.load()),
        @"selectedDefault":@(g_hgSceneStreamSelectedDefault.load()),
        @"selectedChunk":@(g_hgSceneStreamSelectedChunk.load()),
        @"detailRadius":@(g_hgSceneStreamDetailRadius.load()),
        @"layersBefore":before,@"layersAfter":after,@"layerEnabled":enabled,
        @"changedLayers":@(g_hgSceneStreamChangedLayers.load()),
        @"changedLayerRadiusChangesTotal":@(g_hgSceneStreamChangedLayers.load()),
        @"changedChunkSubmissions":@(g_hgSceneStreamChangedChunks.load()),
        @"measurement":@"cumulative counters and last raised submission; OFF restores on next real scene update; GPU and visual results require separate evidence"};
}
