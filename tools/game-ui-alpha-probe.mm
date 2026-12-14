#pragma once
// Explicit, single-frame diagnostic. Never commits, waits, presents, or replays
// the game's UI buffers. Included after game-ui-replay-probe.mm, before hooks.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include "UFRUIAlphaPolicy.hpp"
#include "UFRFrameGenController.hpp"
#include <atomic>
#include <mutex>
#include <vector>
#include <memory>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#define UFR_CPP_UI_ALPHA_API 1

#ifndef UFR_UI_ALPHA_DEFAULT_WIDTH
#define UFR_UI_ALPHA_DEFAULT_WIDTH 3024
#endif
#ifndef UFR_UI_ALPHA_DEFAULT_HEIGHT
#define UFR_UI_ALPHA_DEFAULT_HEIGHT 1890
#endif

typedef void (^UFRUIAlphaFinalEndCallback)(id<MTLCommandBuffer>, BOOL);

@interface UFRUIAlphaPipelineV1 : NSObject {
@public MTLRenderPipelineDescriptor* descriptor;
}
@end
@implementation UFRUIAlphaPipelineV1
@end

@interface UFRUIAlphaFinalEndObservationV1 : NSObject {
@public
    __strong MTLRenderPassDescriptor* descriptor;
    __strong UFRUIAlphaFinalEndCallback callback;
    std::atomic<bool> claimed, invoked;
}
@end
@implementation UFRUIAlphaFinalEndObservationV1
@end

@interface UFRUIAlphaFrameV1 : NSObject {
@public
    __weak id<MTLCommandBuffer> commandBuffer;
    __weak id<MTLRenderCommandEncoder> encoder;
    id spatial;
    id<MTLDevice> device;
    id<MTLTexture> drawable, scene, snapshot, ui;
    id<MTLBuffer> stats, samples;
    id<MTLRenderPipelineState> restorePipeline;
    id<MTLComputePipelineState> extractPipeline, extractLivePipeline, samplePipeline, comparePipeline;
    MTLRenderPassDescriptor* effectiveDescriptor;
    NSMutableDictionary* report;
    NSMutableDictionary* pipelines;
    NSMutableDictionary* paired;
    NSMutableArray* pipelineSequence;
    NSArray* expectedSequence;
    NSMutableDictionary* selectorCounts;
    NSString* tag;
    NSString* failure;
    uint64_t generation, ownedBytes, ownedLimit, currentPipeline;
    uint64_t drawableWidth, drawableHeight, expectedWidth, expectedHeight;
    uintptr_t originalDescriptor;
    unsigned flipY, commands, sceneDraws, uiDraws, queryDiagnostics;
    unsigned sceneCopies, snapshotCopies, extractEncodes, restoreEncodes, compareEncodes;
    uint64_t selectionCalls, selectionNoSpatial, selectionNotSelected, selectionNotEncoded, selectionDescriptorMismatch;
    bool capture, began, plannedMutation, mutated, completionRegistered, restoreAttempted;
    bool sampled, spatialEndProven;
    // The bounded game bridge lends preallocated resources; completion owns
    // the per-frame context, while the bridge owns/reuses a slot only after it.
    bool liveFrame, checkGPU;
    std::shared_ptr<void> liveContext;
    void (*uiReady)(id);
    void (*gpuDone)(id,id);
    double deadline;
    UFRUIAlphaPolicy::FailureClass failureClass;
    std::atomic<bool> cancelled, ended, completed, terminalClaimed;
}
- (BOOL)claimTerminalCallback;
@end
@implementation UFRUIAlphaFrameV1
- (BOOL)claimTerminalCallback {
    bool expected=false;
    return terminalClaimed.compare_exchange_strong(expected,true,std::memory_order_acq_rel);
}
@end

namespace UFRUIAlphaV1 {
namespace P=UFRUIAlphaPolicy;
constexpr NSUInteger Width=UFR_UI_ALPHA_DEFAULT_WIDTH,Height=UFR_UI_ALPHA_DEFAULT_HEIGHT;
constexpr NSUInteger GridWidth=P::SampleGridWidth,GridHeight=P::SampleGridHeight;
constexpr NSUInteger StatsWords=P::StatsWords,SampleStride=P::SampleStride;
enum Counter : unsigned {
    Pixels,Zero,Partial,Full,IdentityBad,FlipBad,IdentityMax,FlipMax,
    IdentitySumR,IdentitySumG,IdentitySumB,FlipSumR,FlipSumG,FlipSumB,
    RecomposeBad,OutOfRange,RestorePixels,RestoreRGBBad,RestoreAlphaBad,RestoreMax
};
struct State {
    std::mutex mutex;
    __strong UFRUIAlphaFrameV1* active=nil;
    __strong UFRUIAlphaFrameV1* scan=nil;
    const void* spatialKey=nullptr;
    uint64_t generation=0;
    bool stopped=false;
};
static State& Shared() {static auto* state=new State;return *state;}
static std::atomic<unsigned> armed{0};
static std::atomic<bool> wrapPending{false};
static std::atomic<uint32_t> pendingFinalEndCount{0};
static char pipelineKey;
static char finalEndKey;
static std::atomic<unsigned> snapshotCount{0};
static bool ObserveFinalEnd(id<MTLCommandBuffer> cb,MTLRenderPassDescriptor* descriptor,UFRUIAlphaFinalEndCallback callback) {
    if(!cb||!descriptor||!callback||cb.status!=MTLCommandBufferStatusNotEnqueued)return false;
    if(objc_getAssociatedObject(cb,&finalEndKey))return false;
    auto* observation=[UFRUIAlphaFinalEndObservationV1 new];
    observation->descriptor=descriptor;
    observation->callback=[callback copy];
    observation->claimed.store(false,std::memory_order_relaxed);
    observation->invoked.store(false,std::memory_order_relaxed);
    objc_setAssociatedObject(cb,&finalEndKey,observation,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    if(objc_getAssociatedObject(cb,&finalEndKey)==observation) {
        pendingFinalEndCount.fetch_add(1,std::memory_order_release);
        return true;
    }
    return false;
}
static void FinishFinalEnd(id<MTLCommandBuffer> cb,UFRUIAlphaFinalEndObservationV1* observation,BOOL ended) {
    if(!observation||observation->invoked.exchange(true,std::memory_order_acq_rel))return;
    bool expectedUnclaimed=false;
    if(observation->claimed.compare_exchange_strong(expectedUnclaimed,true,std::memory_order_acq_rel)) {
        uint32_t cur=pendingFinalEndCount.load(std::memory_order_relaxed);
        while(cur>0&&!pendingFinalEndCount.compare_exchange_weak(cur,cur-1,std::memory_order_release,std::memory_order_relaxed)){}
    }
    UFRUIAlphaFinalEndCallback callback=[observation->callback copy];
    if(cb)objc_setAssociatedObject(cb,&finalEndKey,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    if(callback)callback(cb,ended);
}
static bool Enabled() {
    // The profile is a startup switch. No render-thread file reads thereafter.
    // Product mode can be changed by the in-game settings page after startup;
    // do not cache that decision for the lifetime of the process.
    return (ufr_cpp_control_requested("research")&&ufr_cpp_control_requested("uiAlpha")) ||
        UFRFrameGenControllerV1::RuntimeConfig::ProductEnabled();
}
static double Now() {return UFRUIRecordV1::UINow();}
static NSString* Pointer(id object) {return UFRUIRecordV1::UIPointer(object);}
static NSNumber* Key(id object) {return @((uintptr_t)(__bridge void*)object);}
static void Fail(UFRUIAlphaFrameV1* f,NSString* reason,P::FailureClass kind=P::FailureClass::Validation) {
    if(!f||!reason)return;
    if(kind==P::FailureClass::GpuExecution||!f->failure) {
        f->failure=[reason copy];
        f->failureClass=kind;
    }
}
static NSString* FailureStage(UFRUIAlphaFrameV1* f) {
    if(!f->capture)return @"scan";
    if(f->liveFrame&&f->checkGPU)return @"warmup";
    if(f->liveFrame)return @"live";
    return @"capture";
}
static bool ClaimLiveTerminalCallback(UFRUIAlphaFrameV1* f) {
    return f&&[f claimTerminalCallback];
}
static void NotifyLiveTerminal(UFRUIAlphaFrameV1* f,id<MTLCommandBuffer> cb) {
    if(!f||!f->liveFrame||!f->gpuDone||!ClaimLiveTerminalCallback(f))return;
    auto callback=f->gpuDone;
    f->gpuDone=nullptr;
    callback(f,cb);
}
static bool Field(id object,const char* name,void* out,size_t bytes) {return UFRUIRecordV1::UIField(object,name,out,bytes);}
static P::Pipeline Shape(MTLRenderPipelineDescriptor* d) {
    P::Pipeline p{};auto* c=d.colorAttachments[0];
    p.format=c.pixelFormat;p.samples=d.rasterSampleCount;p.writeMask=c.writeMask;
    p.rgbOperation=c.rgbBlendOperation;p.sourceRGB=c.sourceRGBBlendFactor;p.destinationRGB=c.destinationRGBBlendFactor;
    p.blend=c.blendingEnabled;p.alphaToCoverage=d.alphaToCoverageEnabled;p.alphaToOne=d.alphaToOneEnabled;
    p.rasterization=d.rasterizationEnabled;p.indirect=d.supportIndirectCommandBuffers;
    for(unsigned i=1;i<8;i++)if(d.colorAttachments[i].pixelFormat!=MTLPixelFormatInvalid)p.extraColors=true;
    return p;
}
static NSDictionary* PipelineDescription(UFRUIAlphaPipelineV1* snapshot) {
    if(!snapshot)return @{@"status":@"UNKNOWN",@"reason":@"pipeline-descriptor-not-cached"};
    auto* d=snapshot->descriptor;auto* c=d.colorAttachments[0];
    return @{@"status":@"CPU_DESCRIPTOR_COPY",@"format":@(c.pixelFormat),@"samples":@(d.rasterSampleCount),
        @"writeMask":@(c.writeMask),@"blend":@(c.blendingEnabled),@"rgbOperation":@(c.rgbBlendOperation),
        @"sourceRGB":@(c.sourceRGBBlendFactor),@"destinationRGB":@(c.destinationRGBBlendFactor),
        @"alphaOperation":@(c.alphaBlendOperation),@"sourceAlpha":@(c.sourceAlphaBlendFactor),
        @"destinationAlpha":@(c.destinationAlphaBlendFactor),@"depthFormat":@(d.depthAttachmentPixelFormat),
        @"stencilFormat":@(d.stencilAttachmentPixelFormat),@"shaderSemantics":@"UNKNOWN"};
}
static id SnapshotPipeline(MTLRenderPipelineDescriptor* d) {
    if(g_probeInternal||ufr_runtime_stopping()||!Enabled()||!d||![d isKindOfClass:[MTLRenderPipelineDescriptor class]])return nil;
    unsigned count=snapshotCount.load(std::memory_order_relaxed);
    do {if(count>=4096)return nil;} while(!snapshotCount.compare_exchange_weak(count,count+1,std::memory_order_relaxed));
    @try {auto* value=[UFRUIAlphaPipelineV1 new];value->descriptor=[d copy];return value;}
    @catch(NSException*) {return nil;}
}
static void PipelineCreated(id actual,id snapshot) {
    if(!actual||![snapshot isKindOfClass:[UFRUIAlphaPipelineV1 class]]||ufr_runtime_stopping())return;
    @try {objc_setAssociatedObject(actual,&pipelineKey,snapshot,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}
    @catch(NSException* exception){ULog("[UI-ALPHA] descriptor association failed: %s",exception.name.UTF8String);}
}
static NSString* BasePath(UFRUIAlphaFrameV1* f) {
    return [NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:
        @"ufr-ui-alpha-%@-%d-g%llu",f->tag,getpid(),(unsigned long long)f->generation]];
}
static void Write(UFRUIAlphaFrameV1* f) {
    @try {
        NSMutableDictionary* r=[f->report mutableCopy];
        r[@"failure"]=f->failure?: (id)[NSNull null];r[@"cancelled"]=@(f->cancelled.load());
        r[@"failureClass"]=@(P::failureClassLabel(f->failureClass));r[@"failureStage"]=FailureStage(f);
        r[@"descriptorRejected"]=@(f->failureClass==P::FailureClass::Descriptor);
        r[@"validationRejected"]=@(f->failureClass==P::FailureClass::Validation);
        r[@"memoryRejected"]=@(f->failureClass==P::FailureClass::Memory);
        r[@"gpuExecutionError"]=@(f->failureClass==P::FailureClass::GpuExecution);
        r[@"gpuResultRejected"]=@(f->failureClass==P::FailureClass::GpuResult);
        r[@"terminalClaimed"]=@(f->terminalClaimed.load(std::memory_order_acquire));
        r[@"drawableWidth"]=@(f->drawableWidth);r[@"drawableHeight"]=@(f->drawableHeight);
        r[@"ownedLimitBytes"]=@(f->ownedLimit);
        r[@"commands"]=@(f->commands);r[@"sceneDraws"]=@(f->sceneDraws);r[@"uiDraws"]=@(f->uiDraws);
        r[@"pipelineSequence"]=f->pipelineSequence;r[@"selectorCounts"]=f->selectorCounts;
        NSMutableDictionary* descriptions=[NSMutableDictionary dictionary];
        for(NSNumber* key in f->pipelines) {
            id actual=f->pipelines[key];UFRUIAlphaPipelineV1* p=objc_getAssociatedObject(actual,&pipelineKey);
            NSMutableDictionary* m=[PipelineDescription(p) mutableCopy];
            if(UFRUIRecordV1::uiPipelineMetadata)m[@"cachedShaderMetadata"]=UFRUIRecordV1::uiPipelineMetadata(actual)?:@{@"status":@"UNKNOWN"};
            descriptions[[key stringValue]]=m;
        }
        r[@"pipelines"]=descriptions;r[@"ownedAllocatedBytes"]=@(f->ownedBytes);
        r[@"mutated"]=@(f->mutated);r[@"restoreAttempted"]=@(f->restoreAttempted);
        r[@"stages"]=@{@"sceneCopies":@(f->sceneCopies),@"snapshotCopies":@(f->snapshotCopies),
            @"extractEncodes":@(f->extractEncodes),@"restoreEncodes":@(f->restoreEncodes),@"compareEncodes":@(f->compareEncodes)};
        r[@"globalTraceObjectIDGetterDiagnostics"]=@(f->queryDiagnostics);
        r[@"selectionBoundary"]=@{@"factoryCalls":@(f->selectionCalls),@"noSpatialAssociation":@(f->selectionNoSpatial),
            @"notSelected":@(f->selectionNotSelected),@"notEncoded":@(f->selectionNotEncoded),
            @"pendingDescriptorMismatch":@(f->selectionDescriptorMismatch)};
        r[@"gpuWorkAdded"]=@(f->sceneCopies||f->snapshotCopies||f->restoreEncodes);
        r[@"productionAdmitted"]=@NO;r[@"displayedFG"]=@NO;r[@"shaderSemantics"]=@"UNKNOWN";
        r[@"limitation"]=@"Explicit one-frame diagnostic only. Unknown shader destination-alpha/framebuffer-fetch/hidden writes are not admitted. RGB comparison covers restoration versus the same mutated pass snapshot, not an unmodified same-frame oracle.";
        NSData* json=[NSJSONSerialization dataWithJSONObject:r options:NSJSONWritingPrettyPrinted error:nullptr];
        if(json&&json.length<1024*1024)[json writeToFile:[BasePath(f) stringByAppendingString:@".json"] options:NSDataWritingAtomic error:nullptr];
    }@catch(NSException* exception){ULog("[UI-ALPHA] report write exception: %s",exception.name.UTF8String);}
}
static void QueueWrite(UFRUIAlphaFrameV1* f) {
    if(f->liveFrame) {
        if(!f->completionRegistered&&f->gpuDone)NotifyLiveTerminal(f,nil);
        return;
    }
    if(!f->completionRegistered||f->completed) {
        UFRUIRecordV1::UIReleaseMutation(f->generation);
        // Rejected/prepared-but-unused captures have no completion callback to
        // release their allocations. Real GPU leases reach here only after it.
        f->scene=nil;f->snapshot=nil;f->ui=nil;f->stats=nil;f->samples=nil;f->paired=nil;
    }
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{@autoreleasepool {Write(f);}});
}
static UFRUIAlphaFrameV1* NewFrame(NSString* tag,bool capture,unsigned flipY,
                                   uint64_t expectedWidth=Width,uint64_t expectedHeight=Height) {
    auto* f=[UFRUIAlphaFrameV1 new];f->tag=[tag copy];f->capture=capture;f->flipY=flipY;
    f->checkGPU=true;
    f->expectedWidth=expectedWidth;f->expectedHeight=expectedHeight;
    f->drawableWidth=expectedWidth;f->drawableHeight=expectedHeight;
    f->ownedLimit=P::ownedLimitFor(expectedWidth,expectedHeight);
    f->failureClass=P::FailureClass::None;
    f->terminalClaimed.store(false,std::memory_order_relaxed);
    f->report=[@{@"schema":@"ufr.ui-alpha.v1",@"pid":@(getpid()),@"tag":f->tag,
        @"mode":capture?@"capture":@"scan",@"flipY":@(flipY),@"ownedLimit":@(f->ownedLimit),
        @"drawableWidth":@(f->drawableWidth),@"drawableHeight":@(f->drawableHeight),
        @"expectedDrawableWidth":@(f->expectedWidth),@"expectedDrawableHeight":@(f->expectedHeight),
        @"noOriginalUIBufferReadsOrReplay":@YES,@"completionRegisteredBeforeFirstAddedCommand":@NO} mutableCopy];
    f->pipelines=[NSMutableDictionary dictionary];f->paired=[NSMutableDictionary dictionary];
    f->pipelineSequence=[NSMutableArray array];f->selectorCounts=[NSMutableDictionary dictionary];
    f->cancelled.store(false);f->ended.store(false);f->completed.store(false);return f;
}
static NSString* Shader() {return @R"MSL(
#include <metal_stdlib>
using namespace metal;
struct V {float4 p [[position]];};
vertex V av(uint i [[vertex_id]]) {const float2 p[3]={float2(-1,-1),float2(3,-1),float2(-1,3)};return {float4(p[i],0,1)};}
fragment float4 af() {return float4(0,0,0,1);}
uint3 delta(float3 a,float3 b) {return uint3(round(abs(a-b)*255.f));}
kernel void extract(texture2d<float,access::read> q [[texture(0)]],texture2d<float,access::read> c [[texture(1)]],
    texture2d<float,access::write> u [[texture(2)]],device atomic_uint* s [[buffer(0)]],constant uint& flip [[buffer(1)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=q.get_width()||p.y>=q.get_height())return;uint2 fp=uint2(p.x,q.get_height()-1-p.y);
    float4 Q=q.read(p),I=c.read(p),F=c.read(fp),C=flip?F:I;uint a=uint(round(Q.a*255.f));
    atomic_fetch_add_explicit(s+0,1,memory_order_relaxed);atomic_fetch_add_explicit(s+(a==0?1:(a==255?3:2)),1,memory_order_relaxed);
    if(a==0) {uint3 d=delta(Q.rgb,I.rgb),e=delta(Q.rgb,F.rgb);uint m=max(d.x,max(d.y,d.z)),n=max(e.x,max(e.y,e.z));
        if(m>2)atomic_fetch_add_explicit(s+4,1,memory_order_relaxed);if(n>2)atomic_fetch_add_explicit(s+5,1,memory_order_relaxed);
        atomic_fetch_max_explicit(s+6,m,memory_order_relaxed);atomic_fetch_max_explicit(s+7,n,memory_order_relaxed);
        for(uint k=0;k<3;k++){atomic_fetch_add_explicit(s+8+k,d[k],memory_order_relaxed);atomic_fetch_add_explicit(s+11+k,e[k],memory_order_relaxed);}}
    // A zero-alpha pixel is guaranteed to contain no UI. Do not turn a small
    // scene/tone-map mismatch between the Spatial output and final pass into
    // fake UI; only non-zero alpha needs scene subtraction.
    float3 raw=a==0?float3(0):Q.rgb-C.rgb*(1-Q.a);
    if(any(raw<float3(-3.f/255.f))||any(raw>float3(1.f+3.f/255.f)))atomic_fetch_add_explicit(s+15,1,memory_order_relaxed);
    float3 U=round(clamp(raw,0.f,1.f)*255.f)/255.f;u.write(float4(U,Q.a),p);
    if(a!=0){uint3 d=delta(U+C.rgb*(1-Q.a),Q.rgb);if(max(d.x,max(d.y,d.z))>2)atomic_fetch_add_explicit(s+14,1,memory_order_relaxed);}
}
kernel void extractLive(texture2d<float,access::read> q [[texture(0)]],texture2d<float,access::read> c [[texture(1)]],
    texture2d<float,access::write> u [[texture(2)]],constant uint& flip [[buffer(1)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=q.get_width()||p.y>=q.get_height())return;
    uint2 cp=flip?uint2(p.x,q.get_height()-1-p.y):p;float4 Q=q.read(p),C=c.read(cp);
    u.write(float4(clamp(Q.rgb-C.rgb*(1-Q.a),0.f,1.f),Q.a),p);
}
struct Sample {float4 q,c,u;};
kernel void sampleGrid(texture2d<float,access::read> q [[texture(0)]],texture2d<float,access::read> c [[texture(1)]],
    texture2d<float,access::read> u [[texture(2)]],device Sample* samples [[buffer(0)]],constant uint& flip [[buffer(1)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=126||p.y>=79)return;uint2 at=uint2((p.x*2+1)*q.get_width()/252,(p.y*2+1)*q.get_height()/158);
    uint2 cp=flip?uint2(at.x,q.get_height()-1-at.y):at;samples[p.y*126+p.x]={q.read(at),c.read(cp),u.read(at)};
}
kernel void compareRestored(texture2d<float,access::read> q [[texture(0)]],texture2d<float,access::read> restored [[texture(1)]],
    device atomic_uint* s [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=q.get_width()||p.y>=q.get_height())return;float4 a=q.read(p),b=restored.read(p);uint3 d=delta(a.rgb,b.rgb);uint m=max(d.x,max(d.y,d.z));
    atomic_fetch_add_explicit(s+16,1,memory_order_relaxed);if(m)atomic_fetch_add_explicit(s+17,1,memory_order_relaxed);
    if(uint(round(b.a*255.f))!=255)atomic_fetch_add_explicit(s+18,1,memory_order_relaxed);atomic_fetch_max_explicit(s+19,m,memory_order_relaxed);
}
)MSL";}
static id<MTLTexture> OwnedTexture(id<MTLDevice> device,MTLPixelFormat format,MTLTextureUsage usage,
                                   NSUInteger width=Width,NSUInteger height=Height) {
    auto* d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:width height:height mipmapped:NO];
    d.storageMode=MTLStorageModePrivate;d.hazardTrackingMode=MTLHazardTrackingModeTracked;d.usage=usage;
    return [device newTextureWithDescriptor:d];
}
static bool Prepare(UFRUIAlphaFrameV1* f,UFRUIAlphaFrameV1* scan) {
    if(!scan||!scan->ended||scan->failure||!scan->sceneDraws||!scan->uiDraws||!scan->device){Fail(f,@"capture-requires-successful-recent-scan");return false;}
    if(Now()-scan->deadline>30){Fail(f,@"scan-too-old");return false;}
    if(!P::validExtent(scan->drawableWidth,scan->drawableHeight)){Fail(f,@"scan-drawable-size-invalid");return false;}
    if(scan->drawableWidth!=f->expectedWidth||scan->drawableHeight!=f->expectedHeight){
        Fail(f,@"scan-drawable-size-changed",P::FailureClass::Validation);return false;
    }
    f->device=scan->device;f->drawableWidth=scan->drawableWidth;f->drawableHeight=scan->drawableHeight;
    const uint64_t recommended=f->device.recommendedMaxWorkingSetSize;
    f->ownedLimit=P::ownedLimitFor(f->drawableWidth,f->drawableHeight,recommended);
    const uint64_t required=P::requiredOwnedBytes(f->drawableWidth,f->drawableHeight);
    f->report[@"drawableWidth"]=@(f->drawableWidth);f->report[@"drawableHeight"]=@(f->drawableHeight);
    f->report[@"deviceRecommendedWorkingSetBytes"]=@(recommended);
    f->report[@"requiredOwnedBytes"]=@(required);f->report[@"ownedLimitBytes"]=@(f->ownedLimit);
    f->report[@"hasUnifiedMemory"]=@(f->device.hasUnifiedMemory);
    if(!required||!f->ownedLimit){Fail(f,@"owned-working-set-budget",P::FailureClass::Memory);return false;}
    f->expectedSequence=[scan->pipelineSequence copy];f->pipelines=[scan->pipelines mutableCopy];
    f->report[@"scanGeneration"]=@(scan->generation);
    UFRProbeScope internal;
    NSError* error=nil;
    for(NSNumber* key in f->pipelines) {
        id actual=f->pipelines[key];auto* saved=(UFRUIAlphaPipelineV1*)objc_getAssociatedObject(actual,&pipelineKey);
        if(!saved){Fail(f,@"pipeline-descriptor-not-cached",P::FailureClass::Descriptor);return false;}
        bool first=[key isEqual:f->expectedSequence.firstObject];
        const char* reason=P::pipelineFailure(Shape(saved->descriptor),first);
        if(reason){Fail(f,[NSString stringWithUTF8String:reason],P::FailureClass::Descriptor);return false;}
        MTLRenderPipelineDescriptor* d=[saved->descriptor copy];auto* c=d.colorAttachments[0];
        if(first)c.writeMask=(MTLColorWriteMask)(MTLColorWriteMaskRed|MTLColorWriteMaskGreen|MTLColorWriteMaskBlue);
        else {c.writeMask=MTLColorWriteMaskAll;c.alphaBlendOperation=MTLBlendOperationAdd;
            c.sourceAlphaBlendFactor=MTLBlendFactorOne;c.destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;}
        id paired=[f->device newRenderPipelineStateWithDescriptor:d error:&error];
        if(!paired){Fail(f,[@"paired-pipeline-compile:" stringByAppendingString:error.localizedDescription?:@"nil"],P::FailureClass::GpuExecution);return false;}
        f->paired[key]=paired;
    }
    id<MTLLibrary> library=[f->device newLibraryWithSource:Shader() options:nil error:&error];
    if(!library){Fail(f,[@"diagnostic-shader-compile:" stringByAppendingString:error.localizedDescription?:@"nil"],P::FailureClass::GpuExecution);return false;}
    auto* restore=[MTLRenderPipelineDescriptor new];restore.vertexFunction=[library newFunctionWithName:@"av"];
    restore.fragmentFunction=[library newFunctionWithName:@"af"];restore.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm;
    restore.colorAttachments[0].writeMask=MTLColorWriteMaskAlpha;
    f->restorePipeline=[f->device newRenderPipelineStateWithDescriptor:restore error:&error];
    f->extractPipeline=[f->device newComputePipelineStateWithFunction:[library newFunctionWithName:@"extract"] error:&error];
    f->extractLivePipeline=[f->device newComputePipelineStateWithFunction:[library newFunctionWithName:@"extractLive"] error:&error];
    f->samplePipeline=[f->device newComputePipelineStateWithFunction:[library newFunctionWithName:@"sampleGrid"] error:&error];
    f->comparePipeline=[f->device newComputePipelineStateWithFunction:[library newFunctionWithName:@"compareRestored"] error:&error];
    if(!f->restorePipeline||!f->extractPipeline||!f->extractLivePipeline||!f->samplePipeline||!f->comparePipeline){Fail(f,[@"diagnostic-pipeline-compile:" stringByAppendingString:error.localizedDescription?:@"nil"],P::FailureClass::GpuExecution);return false;}
    f->scene=OwnedTexture(f->device,MTLPixelFormatRGBA8Unorm,MTLTextureUsageShaderRead,f->drawableWidth,f->drawableHeight);
    f->snapshot=OwnedTexture(f->device,MTLPixelFormatBGRA8Unorm,MTLTextureUsageShaderRead,f->drawableWidth,f->drawableHeight);
    f->ui=OwnedTexture(f->device,MTLPixelFormatRGBA8Unorm,MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite,f->drawableWidth,f->drawableHeight);
    f->stats=[f->device newBufferWithLength:StatsWords*sizeof(uint32_t) options:MTLResourceStorageModeShared];
    f->samples=[f->device newBufferWithLength:GridWidth*GridHeight*SampleStride options:MTLResourceStorageModeShared];
    if(!f->scene||!f->snapshot||!f->ui||!f->stats||!f->samples){Fail(f,@"owned-resource-allocation-failed",P::FailureClass::Memory);return false;}
    for(id<MTLResource> resource in @[f->scene,f->snapshot,f->ui,f->stats,f->samples])
        if(!P::addOwned(resource.allocatedSize,f->ownedBytes,f->ownedLimit)){Fail(f,@"owned-allocated-size-budget",P::FailureClass::Memory);return false;}
    memset(f->stats.contents,0,f->stats.length);memset(f->samples.contents,0,f->samples.length);return true;
}
// Product UI can legitimately create another admissible material pipeline
// after the bounded scan (scene streaming, map overlays, combat HUD). Keep the
// exact descriptor admission rule, but compile that pair lazily instead of
// converting a valid scene transition into a permanent FG fallback.
static bool PrepareDynamicPair(UFRUIAlphaFrameV1* f, NSNumber* key, id actual, bool first) {
    if(!f||!actual||!f->device||!f->capture)return false;
    if(f->pipelines.count>=P::PipelineLimit){Fail(f,@"pipeline-limit-or-nil",P::FailureClass::Descriptor);return false;}
    auto* saved=(UFRUIAlphaPipelineV1*)objc_getAssociatedObject(actual,&pipelineKey);
    if(!saved)return false;
    if(const char* reason=P::pipelineFailure(Shape(saved->descriptor),first)) {
        Fail(f,[NSString stringWithUTF8String:reason],P::FailureClass::Descriptor);return false;
    }
    NSError* error=nil;MTLRenderPipelineDescriptor* d=[saved->descriptor copy];auto* c=d.colorAttachments[0];
    if(first)c.writeMask=(MTLColorWriteMask)(MTLColorWriteMaskRed|MTLColorWriteMaskGreen|MTLColorWriteMaskBlue);
    else {c.writeMask=MTLColorWriteMaskAll;c.alphaBlendOperation=MTLBlendOperationAdd;
        c.sourceAlphaBlendFactor=MTLBlendFactorOne;c.destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;}
    id paired=nil;@try {UFRProbeScope internal;paired=[f->device newRenderPipelineStateWithDescriptor:d error:&error];}
    @catch(NSException* exception){error=[NSError errorWithDomain:@"UFRUIAlpha" code:1 userInfo:@{NSLocalizedDescriptionKey:exception.reason?:@"dynamic-pair-exception"}];}
    if(!paired){Fail(f,[NSString stringWithFormat:@"dynamic-paired-pipeline-compile:%@",error.localizedDescription?:@"nil"],P::FailureClass::GpuExecution);return false;}
    f->pipelines[key]=actual;f->paired[key]=paired;
    if(f->liveFrame)f->checkGPU=true;
    if(f->report)f->report[@"dynamicPipelinePairs"] = @([f->report[@"dynamicPipelinePairs"] unsignedIntValue]+1);
    return true;
}
static bool Arm(const void* spatialKey,NSString* tag,bool capture,unsigned flipY,
                uint64_t expectedWidth=Width,uint64_t expectedHeight=Height) {
    State& state=Shared();std::unique_lock<std::mutex> lock(state.mutex);
    if(state.stopped||!spatialKey||!P::validExtent(expectedWidth,expectedHeight)||
       (state.active&&(!state.active->ended||(state.active->capture&&!state.active->completed&&state.active->completionRegistered))))return false;
    auto* f=NewFrame(tag,capture,flipY,expectedWidth,expectedHeight);f->generation=++state.generation;f->deadline=Now()+6;
    if(!UFRUIRecordV1::UIReserveMutation(f->generation))return false;
    f->report[@"generation"]=@(f->generation);
    f->report[@"uiRecordStateAtArm"]=@(UFRUIRecordV1::uiState.load(std::memory_order_acquire));
    state.spatialKey=spatialKey;
    bool prepared=!capture;
    @try {if(capture)prepared=Prepare(f,state.scan);}
    @catch(NSException* exception){Fail(f,[@"prepare-exception:" stringByAppendingString:exception.name]);}
    if(!prepared){f->completed=true;f->report[@"status"]=@"REJECTED";lock.unlock();QueueWrite(f);return true;}
    state.active=f;armed.store(1,std::memory_order_release);return true;
}
static bool CancelScan(NSString* exactTag) {
    if(!exactTag)return false;
    State& state=Shared();std::unique_lock<std::mutex> lock(state.mutex);
    auto* f=state.active;
    if(!f||f->capture||f->ended||f->completed||!f->tag||![f->tag isEqualToString:exactTag])return false;
    f->cancelled.store(true,std::memory_order_release);
    Fail(f,@"scan-cancelled-by-exact-tag",P::FailureClass::Lifecycle);
    f->report[@"status"]=@"SCAN_CANCELLED";
    if(f->began)return true;
    f->ended.store(true,std::memory_order_release);
    f->completed.store(true,std::memory_order_release);
    state.active=nil;
    if(state.scan==f)state.scan=nil;
    armed.store(0,std::memory_order_release);
    lock.unlock();
    QueueWrite(f);
    return true;
}
// Main-thread preparation for a finite game experiment. These resources are
// templates, not selected frames; a caller must keep the common reservation
// until every derived frame's actual completion. No GPU commands are added.
static NSArray* PrepareStream(const void* spatialKey,NSString* tag,unsigned slots,
                              uint64_t* owner=nullptr,NSString** error=nullptr,
                              P::FailureClass* failureClass=nullptr,NSString* expectedScanTag=nil,
                              uint64_t expectedWidth=0,uint64_t expectedHeight=0) {
    if(owner)*owner=0;
    if(failureClass)*failureClass=P::FailureClass::None;
    State& state=Shared();std::lock_guard<std::mutex> lock(state.mutex);
    auto fail=[&](P::FailureClass kind,NSString* reason) {
        if(error)*error=reason;
        if(failureClass)*failureClass=kind;
        return nil;
    };
    // A completed scan remains in `active` so its immutable pipeline cache can
    // be reused. Product preparation is allowed to consume that cache after
    // Ended() marked the scan terminal; treating the retained terminal frame
    // as an in-flight stream makes every product arm fail with
    // `alpha-stream-not-idle`.
    if(state.active&&state.active->ended)state.active=nil;
    if(!Enabled()||state.stopped||!pthread_main_np()||!spatialKey||slots<1||slots>3||
       (state.active&&!state.active->ended))return fail(P::FailureClass::Lifecycle,@"alpha-stream-not-idle");
    auto* scan=state.scan;
    if(!scan||!scan->ended||!scan->tag)return fail(P::FailureClass::Validation,@"alpha-successful-scan-unavailable");
    if(expectedScanTag&&![scan->tag isEqualToString:expectedScanTag])
        return fail(P::FailureClass::Validation,@"alpha-scan-tag-mismatch");
    const uint64_t requestedWidth=expectedWidth?expectedWidth:scan->drawableWidth;
    const uint64_t requestedHeight=expectedHeight?expectedHeight:scan->drawableHeight;
    if(!P::validExtent(requestedWidth,requestedHeight)||scan->drawableWidth!=requestedWidth||
       scan->drawableHeight!=requestedHeight)
        return fail(P::FailureClass::Validation,@"alpha-scan-drawable-size-mismatch");
    const uint64_t generation=++state.generation;
    if(!UFRUIRecordV1::UIReserveMutation(generation))
        return fail(P::FailureClass::Lifecycle,@"alpha-common-mutation-reservation");
    NSMutableArray* prepared=[NSMutableArray array];
    @try {
        for(unsigned i=0;i<slots;i++) {
            auto* f=NewFrame(tag,true,1,requestedWidth,requestedHeight);f->generation=generation;
            if(!Prepare(f,scan)){
                UFRUIRecordV1::UIReleaseMutation(generation);
                return fail(f->failureClass,f->failure);
            }
            [prepared addObject:f];
        }
    }@catch(NSException* exception){
        UFRUIRecordV1::UIReleaseMutation(generation);
        return fail(P::FailureClass::Validation,[@"alpha-stream-prepare:" stringByAppendingString:exception.name]);
    }
    state.spatialKey=spatialKey;state.scan=nil;
    if(owner)*owner=generation;
    return [prepared copy];
}
static UFRUIAlphaFrameV1* FrameFromTemplate(UFRUIAlphaFrameV1* source,NSString* tag,uint64_t generation,double deadline,bool fullChecks) {
    auto* f=NewFrame(tag,true,1);f->generation=generation;f->deadline=deadline;f->liveFrame=true;f->checkGPU=fullChecks;
    f->drawableWidth=source->drawableWidth;f->drawableHeight=source->drawableHeight;
    f->expectedWidth=source->expectedWidth;f->expectedHeight=source->expectedHeight;f->ownedLimit=source->ownedLimit;
    // Each template owns one busy slot. Its bounded pipeline maps survive
    // source frames, so lazily paired pipelines compile at most once per slot.
    f->device=source->device;f->expectedSequence=source->expectedSequence;
    f->pipelines=source->pipelines;f->paired=source->paired;
    f->scene=source->scene;f->snapshot=source->snapshot;f->ui=source->ui;f->stats=source->stats;f->samples=source->samples;
    f->restorePipeline=source->restorePipeline;f->extractPipeline=source->extractPipeline;f->extractLivePipeline=source->extractLivePipeline;
    f->samplePipeline=source->samplePipeline;f->comparePipeline=source->comparePipeline;f->ownedBytes=source->ownedBytes;
    f->report[@"drawableWidth"]=@(f->drawableWidth);f->report[@"drawableHeight"]=@(f->drawableHeight);
    f->report[@"ownedLimitBytes"]=@(f->ownedLimit);f->report[@"ownedAllocatedBytes"]=@(f->ownedBytes);
    memset(f->stats.contents,0,f->stats.length);return f;
}
static bool ActivateStreamFrame(UFRUIAlphaFrameV1* f) {
    State& state=Shared();std::lock_guard<std::mutex> lock(state.mutex);
    if(state.stopped||!f||!f->liveFrame||(state.active&&!state.active->ended))return false;
    state.active=f;armed.store(1,std::memory_order_release);return true;
}
static bool Plain(id<MTLTexture> t) {
    return t&&t.textureType==MTLTextureType2D&&t.depth==1&&t.arrayLength==1&&t.mipmapLevelCount==1&&t.sampleCount==1;
}
static const char* PassFailure(id<MTLCommandBuffer> cb,MTLRenderPassDescriptor* d,id spatial,
                               uint64_t expectedWidth,uint64_t expectedHeight) {
    id<MTLTexture> t=d.colorAttachments[0].texture;
    if(!t)return "final-color-missing";
    P::Pass p{};p.expectedWidth=expectedWidth;p.expectedHeight=expectedHeight;
    p.width=t.width;p.height=t.height;p.format=t.pixelFormat;p.samples=t.sampleCount;p.store=d.colorAttachments[0].storeAction;
    p.retained=cb.retainedReferences;p.notEnqueued=cb.status==MTLCommandBufferStatusNotEnqueued;
    p.framebufferOnly=t.framebufferOnly;p.plain2D=Plain(t);
    p.renderAndRead=(t.usage&(MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead))==(MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead);
    p.ownable=t.device==cb.device&&!t.heap&&!t.isAliasable&&t.hazardTrackingMode==MTLHazardTrackingModeTracked;
    for(unsigned i=1;i<8;i++)if(d.colorAttachments[i].texture)p.extraColors=true;
    for(unsigned i=0;i<4;i++)if(d.sampleBufferAttachments[i].sampleBuffer)p.counters=true;
    p.visibility=d.visibilityResultBuffer!=nil;p.resolve=d.colorAttachments[0].resolveTexture!=nil;
    unsigned open=~0u;uintptr_t pending=0;bool selected=false,encoded=false;
    Field(spatial,"selected",&selected,sizeof(selected));Field(spatial,"encoded",&encoded,sizeof(encoded));
    Field(spatial,"pendingDescriptor",&pending,sizeof(pending));Field(spatial,"openEncoders",&open,sizeof(open));
    p.spatialSelected=selected;p.spatialEncoded=encoded;p.exactDescriptor=pending==(uintptr_t)(__bridge void*)d;p.zeroOpen=open==0;
    if(const char* reason=P::passFailure(p))return reason;
    auto* color=d.colorAttachments[0];
    if(color.level||color.slice||color.depthPlane||color.resolveLevel||color.resolveSlice||color.resolveDepthPlane)return "color-subresource-not-zero";
    // The public default is observed as 0 for a plain 2D pass; 1 is explicit
    // single-layer. The texture gate above rules out array textures in either.
    if(d.renderTargetArrayLength>1||d.imageblockSampleLength||d.threadgroupMemoryLength||d.rasterizationRateMap)return "pass-array-imageblock-memory-raster-map";
    if((d.renderTargetWidth&&d.renderTargetWidth!=p.width)||(d.renderTargetHeight&&d.renderTargetHeight!=p.height))return "pass-explicit-dimensions";
    id<MTLTexture> depth=d.depthAttachment.texture,stencil=d.stencilAttachment.texture;
    if(depth||stencil) {
        if(!depth||depth!=stencil||!Plain(depth)||depth.device!=cb.device||depth.width!=p.width||depth.height!=p.height||
           depth.pixelFormat!=MTLPixelFormatDepth32Float_Stencil8||depth.storageMode!=MTLStorageModeMemoryless||
           d.depthAttachment.loadAction!=MTLLoadActionClear||d.stencilAttachment.loadAction!=MTLLoadActionClear||
           d.depthAttachment.storeAction!=MTLStoreActionDontCare||d.stencilAttachment.storeAction!=MTLStoreActionDontCare||
           d.depthAttachment.resolveTexture||d.stencilAttachment.resolveTexture||d.depthAttachment.level||d.depthAttachment.slice||
           d.depthAttachment.depthPlane||d.stencilAttachment.level||d.stencilAttachment.slice||d.stencilAttachment.depthPlane)
            return "unsupported-depth-stencil-shape";
    }
    return nullptr;
}
static void FinishCompletion(UFRUIAlphaFrameV1* f,id<MTLCommandBuffer> cb) {
    @autoreleasepool {
        f->completed=true;f->report[@"commandBufferStatus"]=@(cb.status);
        f->report[@"commandBufferError"]=cb.error.localizedDescription?: (id)[NSNull null];
        f->report[@"gpuStartTime"]=@(cb.GPUStartTime);f->report[@"gpuEndTime"]=@(cb.GPUEndTime);
        if(cb.status!=MTLCommandBufferStatusCompleted||cb.error)
            Fail(f,@"actual-command-buffer-not-completed-or-error",P::FailureClass::GpuExecution);
        else if((!f->failure||f->mutated)&&(!f->ended||!f->mutated||!f->sceneCopies||
            !f->snapshotCopies||!f->extractEncodes||!f->restoreEncodes||(f->checkGPU&&!f->compareEncodes)))
            Fail(f,@"incomplete-gpu-stages",P::FailureClass::GpuExecution);
        if(f->cancelled.load())Fail(f,@"request-cancelled-or-deadline-expired",P::FailureClass::Lifecycle);
        if(f->checkGPU&&cb.status==MTLCommandBufferStatusCompleted&&!cb.error&&f->stats&&f->extractEncodes&&f->compareEncodes) {
            const uint32_t* s=(const uint32_t*)f->stats.contents;NSMutableArray* counters=[NSMutableArray array];
            for(unsigned i=0;i<StatsWords;i++)[counters addObject:@(s[i])];f->report[@"counters"]=counters;
            const uint64_t pixels=f->drawableWidth*f->drawableHeight;
            f->report[@"counterNames"]=@[@"pixels",@"alphaZero",@"alphaPartial",@"alphaFull",@"zeroIdentityBadAbove2",@"zeroFlipYBadAbove2",
                @"zeroIdentityMax",@"zeroFlipYMax",@"zeroIdentitySumR",@"zeroIdentitySumG",@"zeroIdentitySumB",@"zeroFlipYSumR",@"zeroFlipYSumG",@"zeroFlipYSumB",
                @"recomposeBadAbove2",@"recoveredRGBOutOfRangeAbove3",@"restorePixels",@"restoreRGBBadExact",@"restoreAlphaNotOne",@"restoreMaxDelta"];
            if(uint64_t(s[Pixels])!=pixels||uint64_t(s[RestorePixels])!=pixels||
               uint64_t(s[Zero])+s[Partial]+s[Full]!=pixels)Fail(f,@"full-frame-counter-coverage",P::FailureClass::GpuResult);
            if(!s[Zero]||!s[Partial])Fail(f,@"insufficient-zero-and-partial-alpha-regions",P::FailureClass::GpuResult);
            // Final-pass color grading can differ from the pre-final Spatial
            // texture by a few UNORM levels. Accept only a bounded mismatch:
            // <=20% of zero-alpha pixels, <=2 average channel levels and <=32
            // maximum. Larger errors still prove the orientation/scene pairing
            // is unsafe and keep product FG disabled.
            const unsigned badIndex=f->flipY?FlipBad:IdentityBad;
            const unsigned sumIndex=f->flipY?FlipSumR:IdentitySumR;
            const uint64_t zero=s[Zero],bad=s[badIndex];
            const uint64_t sum=uint64_t(s[sumIndex])+s[sumIndex+1]+s[sumIndex+2];
            const bool bounded=zero&&bad*100<=zero*20&&sum<=zero*3*2&&s[f->flipY?FlipMax:IdentityMax]<=32;
            if(!bounded)Fail(f,@"requested-scene-orientation-not-numerically-aligned",P::FailureClass::GpuResult);
            if(!P::boundedExtractionErrors(pixels,s[RecomposeBad],s[OutOfRange]))
                Fail(f,@"ui-extraction-recomposition-or-range",P::FailureClass::GpuResult);
            if(s[RestoreRGBBad]||s[RestoreAlphaBad])Fail(f,@"restored-visible-rgba-mismatch",P::FailureClass::GpuResult);
            // Keep the bounded sample grid for live product frames as well as
            // finite diagnostics. It is the only evidence that can distinguish
            // a genuinely opaque final pass from a failed UI pairing boundary.
            NSData* data=[NSData dataWithBytes:f->samples.contents length:f->samples.length];
            NSString* samplePath=[BasePath(f) stringByAppendingString:@".bin"];
            f->sampled=[data writeToFile:samplePath options:NSDataWritingAtomic error:nullptr];
            if(!f->sampled)Fail(f,@"sample-grid-write-failed",P::FailureClass::Lifecycle);
            else f->report[@"sampleGridPath"]=samplePath;
            f->report[@"sampleGrid"]=@{@"width":@(GridWidth),@"height":@(GridHeight),@"stride":@(SampleStride),
                @"fields":@[@"Q.float4",@"alignedC.float4",@"UIpremult.float4"],@"pixelCenters":@"floor((2*g+1)*textureSize/(2*gridSize))",@"bytes":@(data.length)};
        }
        f->report[@"gpuChecks"]=f->failure?@"FAIL":@"PASS";f->report[@"status"]=f->failure?@"DIAGNOSTIC_FAILED":@"DIAGNOSTIC_PASS_NOT_ADMITTED";
        if(f->liveFrame) {
            f->report[@"gpuChecks"]=f->checkGPU?(f->failure?@"FAIL":@"PASS"):@"NOT_SAMPLED";
            NotifyLiveTerminal(f,cb);
        }
        // Never retain the command buffer from its own completion lease.
        f->spatial=nil;f->effectiveDescriptor=nil;f->drawable=nil;
        f->scene=nil;f->snapshot=nil;f->ui=nil;f->stats=nil;f->samples=nil;f->paired=nil;
        QueueWrite(f);
    }
}
struct CompletionLease {
    __strong UFRUIAlphaFrameV1* frame;
    ~CompletionLease(){
        UFRUIAlphaFrameV1* abandoned=frame;
        if(!abandoned)return;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{@autoreleasepool {
            Fail(abandoned,@"source-command-buffer-abandoned",P::FailureClass::GpuExecution);
            abandoned->ended=true;abandoned->completed=true;
            abandoned->report[@"status"]=@"GPU_TERMINAL_ABANDONED";
            NotifyLiveTerminal(abandoned,nil);
            abandoned->spatial=nil;abandoned->effectiveDescriptor=nil;abandoned->drawable=nil;
            abandoned->scene=nil;abandoned->snapshot=nil;abandoned->ui=nil;
            abandoned->stats=nil;abandoned->samples=nil;abandoned->paired=nil;
            QueueWrite(abandoned);
        }});
    }
};
static void RegisterCompletion(UFRUIAlphaFrameV1* f,id<MTLCommandBuffer> cb) {
    if(f->completionRegistered)return;
    auto completionLease=std::make_shared<CompletionLease>();completionLease->frame=f;
    [cb addCompletedHandler:^(id<MTLCommandBuffer> actual){
        if(!actual||(actual.status!=MTLCommandBufferStatusCompleted&&actual.status!=MTLCommandBufferStatusError))return;
        UFRUIAlphaFrameV1* held=completionLease->frame;completionLease->frame=nil;
        if(held)FinishCompletion(held,actual);
    }];
    f->completionRegistered=true;f->report[@"completionRegisteredBeforeFirstAddedCommand"]=@YES;
}
static MTLRenderPassDescriptor* BeforeRender(id<MTLCommandBuffer> cb,MTLRenderPassDescriptor* original) {
    if(!armed.load(std::memory_order_acquire)||g_probeInternal||ufr_runtime_stopping()||!cb||!original)return original;
    State& state=Shared();std::unique_lock<std::mutex> lock(state.mutex);auto* f=state.active;
    if(!f||f->began||f->ended||state.stopped)return original;
    ++f->selectionCalls;
    if(Now()>f->deadline) {
        f->cancelled.store(true,std::memory_order_release);f->ended.store(true,std::memory_order_release);
        f->completed.store(true,std::memory_order_release);Fail(f,@"request-expired-before-selection",P::FailureClass::Lifecycle);
        armed.store(0,std::memory_order_release);lock.unlock();QueueWrite(f);return original;
    }
    id spatial=objc_getAssociatedObject(cb,state.spatialKey);bool selected=false,encoded=false;uintptr_t pending=0;
    if(!spatial){++f->selectionNoSpatial;return original;}
    if(!Field(spatial,"selected",&selected,sizeof(selected))||!selected){++f->selectionNotSelected;return original;}
    if(!Field(spatial,"encoded",&encoded,sizeof(encoded))||!encoded){++f->selectionNotEncoded;return original;}
    if(!Field(spatial,"pendingDescriptor",&pending,sizeof(pending))||pending!=(uintptr_t)(__bridge void*)original) {
        ++f->selectionDescriptorMismatch;return original;
    }
    const uint64_t expectedWidth=f->capture?f->drawableWidth:f->expectedWidth;
    const uint64_t expectedHeight=f->capture?f->drawableHeight:f->expectedHeight;
    if(const char* reason=PassFailure(cb,original,spatial,expectedWidth,expectedHeight)) {
        Fail(f,[NSString stringWithUTF8String:reason],P::FailureClass::Validation);
        f->ended.store(true,std::memory_order_release);f->completed.store(true,std::memory_order_release);
        f->report[@"status"]=@"REJECTED";armed.store(0,std::memory_order_release);
        lock.unlock();QueueWrite(f);return original;
    }
    id<MTLTexture> finalColor=original.colorAttachments[0].texture;
    f->drawableWidth=finalColor.width;f->drawableHeight=finalColor.height;
    f->report[@"drawableWidth"]=@(f->drawableWidth);f->report[@"drawableHeight"]=@(f->drawableHeight);
    f->began=true;f->device=cb.device;f->commandBuffer=cb;f->spatial=spatial;f->originalDescriptor=(uintptr_t)(__bridge void*)original;
    f->report[@"passValidation"]=@"accepted";
    f->report[@"commandBuffer"]=Pointer(cb);f->report[@"originalDescriptor"]=Pointer(original);
    f->report[@"originalColor"]=UFRUIRecordV1::UIAttachment(original.colorAttachments[0]);
    f->report[@"originalDepth"]=UFRUIRecordV1::UIAttachment(original.depthAttachment);
    f->report[@"originalStencil"]=UFRUIRecordV1::UIAttachment(original.stencilAttachment);
    armed.store(0,std::memory_order_release);
    if(!f->capture){wrapPending.store(true,std::memory_order_release);return original;}
    __unsafe_unretained id<MTLTexture> output=nil;
    if(!Field(spatial,"output",&output,sizeof(output))||!Plain(output)||output.device!=cb.device||
       output.width!=f->drawableWidth||output.height!=f->drawableHeight||
       output.pixelFormat!=MTLPixelFormatRGBA8Unorm||output==original.colorAttachments[0].texture||output.heap||output.isAliasable||output.framebufferOnly) {
        Fail(f,@"spatial-output-not-owned-copy-eligible",P::FailureClass::Validation);
        f->ended.store(true,std::memory_order_release);f->completed.store(true,std::memory_order_release);
        f->report[@"status"]=@"REJECTED";lock.unlock();QueueWrite(f);return original;
    }
    UFRProbeScope internal;
    @try {
        RegisterCompletion(f,cb);
        id<MTLBlitCommandEncoder> blit=[cb blitCommandEncoder];if(!blit){
            Fail(f,@"scene-copy-blit-nil",P::FailureClass::GpuExecution);f->ended=true;return original;
        }
        [blit copyFromTexture:output sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
            sourceSize:MTLSizeMake(f->drawableWidth,f->drawableHeight,1)
            toTexture:f->scene destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
        [blit endEncoding];++f->sceneCopies;
        f->effectiveDescriptor=[original copy];f->effectiveDescriptor.colorAttachments[0].loadAction=MTLLoadActionClear;
        f->effectiveDescriptor.colorAttachments[0].clearColor=MTLClearColorMake(0,0,0,0);
        f->plannedMutation=true;wrapPending.store(true,std::memory_order_release);return f->effectiveDescriptor;
    }@catch(NSException* exception){Fail(f,[@"before-render:" stringByAppendingString:exception.name],P::FailureClass::GpuExecution);f->ended=true;
        if(!f->completionRegistered){f->completed=true;lock.unlock();QueueWrite(f);}return original;}
}
static void Dispatch(id<MTLComputeCommandEncoder> e,id<MTLComputePipelineState> p,NSUInteger width,NSUInteger height) {
    [e setComputePipelineState:p];[e dispatchThreads:MTLSizeMake(width,height,1) threadsPerThreadgroup:MTLSizeMake(16,8,1)];
}
static void Restore(UFRUIAlphaFrameV1* f,id<MTLCommandBuffer> cb) {
    if(!P::mustRestore(f->mutated,f->ended,f->restoreAttempted))return;f->restoreAttempted=true;
    auto* pass=[MTLRenderPassDescriptor renderPassDescriptor];pass.colorAttachments[0].texture=f->drawable;
    pass.colorAttachments[0].loadAction=MTLLoadActionLoad;pass.colorAttachments[0].storeAction=MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e=[cb renderCommandEncoderWithDescriptor:pass];if(!e){Fail(f,@"restore-render-encoder-nil");return;}
    [e setRenderPipelineState:f->restorePipeline];
    [e setViewport:MTLViewport{0,0,double(f->drawableWidth),double(f->drawableHeight),0,1}];
    [e setScissorRect:MTLScissorRect{0,0,f->drawableWidth,f->drawableHeight}];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [e endEncoding];++f->restoreEncodes;
}
static void Ended(UFRUIAlphaFrameV1* f) {
    f->ended=true;if(Now()>f->deadline)f->cancelled.store(true);
    if(f->cancelled.load())Fail(f,@"request-cancelled-or-deadline-expired");
    bool closed=false,applied=false;unsigned open=~0u;
    f->spatialEndProven=Field(f->spatial,"finalClosed",&closed,sizeof(closed))&&closed&&Field(f->spatial,"applied",&applied,sizeof(applied))&&applied&&
        Field(f->spatial,"openEncoders",&open,sizeof(open))&&open==0;
    f->report[@"spatialFinalClosedAppliedOpenZero"]=@(f->spatialEndProven);
    if(!f->spatialEndProven)Fail(f,@"spatial-final-close-applied-open-boundary-unproven");
    if(f->sceneDraws!=1||!f->uiDraws)Fail(f,@"final-draw-profile");
    if(!f->capture) {
        f->report[@"status"]=f->failure?@"SCAN_REJECTED":@"SCANNED";
        {
            State& state=Shared();std::lock_guard<std::mutex> lock(state.mutex);
            // Publish the scan only once its reservation is available to the
            // consumer that prepares the live templates.
            UFRUIRecordV1::UIReleaseMutation(f->generation);
            f->spatial=nil;f->completed.store(true,std::memory_order_release);
            if(state.active==f&&!f->failure)state.scan=f;
        }
        QueueWrite(f);return;
    }
    if(!f->liveFrame&&![f->pipelineSequence isEqualToArray:f->expectedSequence])Fail(f,@"pipeline-sequence-changed-since-scan");
    id<MTLCommandBuffer> cb=f->commandBuffer;
    if(!cb||cb.status!=MTLCommandBufferStatusNotEnqueued){Fail(f,@"postend-command-buffer-not-notEnqueued");return;}
    UFRProbeScope internal;
    @try {
        // Freeze Q before touching its alpha. C was frozen before final factory.
        id<MTLBlitCommandEncoder> blit=[cb blitCommandEncoder];
        if(blit) {
            [blit copyFromTexture:f->drawable sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                sourceSize:MTLSizeMake(f->drawableWidth,f->drawableHeight,1)
                toTexture:f->snapshot destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
            [blit endEncoding];++f->snapshotCopies;
        }else Fail(f,@"snapshot-blit-nil");
        if(f->snapshotCopies&&f->spatialEndProven) {
            id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];
            if(e) {
                [e setTexture:f->snapshot atIndex:0];[e setTexture:f->scene atIndex:1];[e setTexture:f->ui atIndex:2];
                [e setBuffer:f->stats offset:0 atIndex:0];[e setBytes:&f->flipY length:sizeof(f->flipY) atIndex:1];
                Dispatch(e,f->checkGPU?f->extractPipeline:f->extractLivePipeline,f->drawableWidth,f->drawableHeight);++f->extractEncodes;
                if(f->checkGPU){[e setBuffer:f->samples offset:0 atIndex:0];Dispatch(e,f->samplePipeline,GridWidth,GridHeight);}
                [e endEncoding];
            }else Fail(f,@"extraction-compute-encoder-nil");
        }
    }@catch(NSException* exception){Fail(f,[@"postend-extract:" stringByAppendingString:exception.name]);}
    @finally {
        // Stop/TTL/unknown selectors never bypass this attempt. The real pass
        // has ended even if stop made Spatial's observational signal unavailable.
        @try {Restore(f,cb);}@catch(NSException* exception){Fail(f,[@"restore:" stringByAppendingString:exception.name]);}
    }
    @try {
        if(f->checkGPU&&f->restoreEncodes&&f->snapshotCopies) {
            id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];
            if(e){[e setTexture:f->snapshot atIndex:0];[e setTexture:f->drawable atIndex:1];
                [e setBuffer:f->stats offset:0 atIndex:0];
                Dispatch(e,f->comparePipeline,f->drawableWidth,f->drawableHeight);
                [e endEncoding];++f->compareEncodes;}
            else Fail(f,@"restore-comparison-compute-nil");
        }
    }@catch(NSException* exception){Fail(f,[@"restore-compare:" stringByAppendingString:exception.name]);}
    if(f->liveFrame&&f->uiReady)f->uiReady(f);
}
static uint64_t Word(NSInvocation* invocation,NSUInteger index) {
    uint64_t result=0;NSUInteger size=0;NSGetSizeAndAlignment([invocation.methodSignature getArgumentTypeAtIndex:index],&size,nullptr);
    if(size<=sizeof(result))[invocation getArgument:&result atIndex:index];return result;
}
static id<MTLTexture> TextureRoot(id<MTLTexture> texture) {
    for(unsigned i=0;texture&&i<8;i++) {
        id<MTLTexture> parent=texture.parentTexture;
        if(!parent)return texture;
        if(parent==texture)return nil;
        texture=parent;
    }
    return nil;
}
static void CheckLiveTexture(UFRUIAlphaFrameV1* f,id<MTLTexture> texture) {
    if(!f->liveFrame||!texture||!f->drawable)return;
    id<MTLTexture> inputRoot=TextureRoot(texture),targetRoot=TextureRoot(f->drawable);
    if(!inputRoot||!targetRoot||inputRoot==targetRoot)Fail(f,@"live-UI-sampled-destination-alias");
}
static void Invocation(UFRUIAlphaFrameV1* f,NSInvocation* invocation) {
    NSString* name=NSStringFromSelector(invocation.selector);++f->commands;
    if(f->commands>P::CommandLimit)Fail(f,@"command-limit");
    if(f->selectorCounts.count<64||f->selectorCounts[name])f->selectorCounts[name]=@([f->selectorCounts[name] unsignedIntValue]+1);
    if([name isEqual:@"setRenderPipelineState:"]) {
        __unsafe_unretained id actual=nil;[invocation getArgument:&actual atIndex:2];NSNumber* key=Key(actual);
        bool first=f->pipelineSequence.count==0;f->currentPipeline=key.unsignedLongLongValue;
        if(f->pipelineSequence.count<P::CommandLimit)[f->pipelineSequence addObject:key];
        const bool product=UFRFrameGenControllerV1::RuntimeConfig::ProductEnabled();
        if(!f->pipelines[key]) {
            if(f->capture&&(!product||!PrepareDynamicPair(f,key,actual,first)))Fail(f,@"pipeline-not-in-scan",P::FailureClass::Descriptor);
            if(f->pipelines.count<P::PipelineLimit&&actual)f->pipelines[key]=actual;else Fail(f,@"pipeline-limit-or-nil",P::FailureClass::Descriptor);
        }
        auto* saved=(UFRUIAlphaPipelineV1*)objc_getAssociatedObject(actual,&pipelineKey);
        if(!saved)Fail(f,@"pipeline-descriptor-not-cached",P::FailureClass::Descriptor);
        else if(const char* reason=P::pipelineFailure(Shape(saved->descriptor),first))Fail(f,[NSString stringWithUTF8String:reason],P::FailureClass::Descriptor);
        if(f->capture) {
            if(f->liveFrame) {
                if(!product&&first&&![key isEqual:f->expectedSequence.firstObject])
                    Fail(f,@"first-scene-pipeline-changed-since-scan",P::FailureClass::Descriptor);
            }else if(!UFRFrameGenControllerV1::RuntimeConfig::ProductEnabled() &&
                     (f->pipelineSequence.count>f->expectedSequence.count||![key isEqual:f->expectedSequence[f->pipelineSequence.count-1]]))
                Fail(f,@"pipeline-sequence-changed-since-scan",P::FailureClass::Descriptor);
            id replacement=f->paired[key];if(replacement)[invocation setArgument:&replacement atIndex:2];
            else Fail(f,@"precompiled-paired-pipeline-missing",P::FailureClass::Descriptor);
        }
        return;
    }
    if([name isEqual:@"drawPrimitives:vertexStart:vertexCount:"]) {
        ++f->sceneDraws;
        if(f->sceneDraws!=1||f->uiDraws||!f->pipelineSequence.count||f->currentPipeline!=[f->pipelineSequence.firstObject unsignedLongLongValue]||
            Word(invocation,2)!=MTLPrimitiveTypeTriangle||Word(invocation,3)||Word(invocation,4)!=3)Fail(f,@"unexpected-first-scene-draw");
        return;
    }
    bool shortIndexed=[name isEqual:@"drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:"];
    bool longIndexed=[name isEqual:@"drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:baseVertex:baseInstance:"];
    if(shortIndexed||longIndexed) {
        ++f->uiDraws;
        if(f->sceneDraws!=1||f->pipelineSequence.count<2||f->currentPipeline==[f->pipelineSequence.firstObject unsignedLongLongValue]||
           Word(invocation,2)!=MTLPrimitiveTypeTriangle||!Word(invocation,3)||Word(invocation,4)>MTLIndexTypeUInt32||
           (longIndexed&&Word(invocation,7)!=1))Fail(f,@"unexpected-ui-indexed-draw");
        return;
    }
    if([name isEqual:@"setViewport:"]) {
        MTLViewport viewport{};[invocation getArgument:&viewport atIndex:2];
        if(!std::isfinite(viewport.originX)||!std::isfinite(viewport.originY)||!std::isfinite(viewport.width)||!std::isfinite(viewport.height)||
            viewport.originX<0||viewport.originY<0||viewport.width<=0||viewport.height<=0||
            viewport.originX+viewport.width>f->drawableWidth||viewport.originY+viewport.height>f->drawableHeight)
            Fail(f,@"viewport-outside-final-texture");
        return;
    }
    if([name isEqual:@"setScissorRect:"]) {
        MTLScissorRect s{};[invocation getArgument:&s atIndex:2];
        if(s.x>f->drawableWidth||s.y>f->drawableHeight||
           s.width>f->drawableWidth-s.x||s.height>f->drawableHeight-s.y)
            Fail(f,@"scissor-outside-final-texture");
        return;
    }
    if(f->liveFrame&&([name isEqual:@"setVertexTexture:atIndex:"]||[name isEqual:@"setFragmentTexture:atIndex:"])) {
        __unsafe_unretained id<MTLTexture> texture=nil;[invocation getArgument:&texture atIndex:2];CheckLiveTexture(f,texture);return;
    }
    if(f->liveFrame&&([name isEqual:@"setVertexTextures:withRange:"]||[name isEqual:@"setFragmentTextures:withRange:"])) {
        const id<MTLTexture> __unsafe_unretained* textures=nullptr;NSRange range{};
        [invocation getArgument:&textures atIndex:2];[invocation getArgument:&range atIndex:3];
        if(range.location>=128||range.length>128-range.location)Fail(f,@"live-UI-texture-range");
        else for(NSUInteger i=0;textures&&i<range.length;i++)CheckLiveTexture(f,textures[i]);return;
    }
    // Q/2args is the observed no-argument uint64 getter; it has no state to
    // mirror. Its exact ABI is checked; every other unknown is a failed capture.
    if([name isEqual:@"globalTraceObjectID"]&&invocation.methodSignature.numberOfArguments==2&&
       !strcmp(invocation.methodSignature.methodReturnType,"Q")){++f->queryDiagnostics;return;}
    static NSArray* allowed=@[@"setDepthStencilState:",@"setVertexBuffers:offsets:withRange:",@"setFragmentBuffers:offsets:withRange:",
        @"setVertexTextures:withRange:",@"setFragmentTextures:withRange:",@"setVertexSamplerStates:withRange:",@"setFragmentSamplerStates:withRange:",
        @"setVertexBuffer:offset:atIndex:",@"setFragmentBuffer:offset:atIndex:",@"setVertexTexture:atIndex:",@"setFragmentTexture:atIndex:",
        @"setVertexSamplerState:atIndex:",@"setFragmentSamplerState:atIndex:",@"setVertexBytes:length:atIndex:",@"setFragmentBytes:length:atIndex:",
        @"endEncoding",@"label",@"setLabel:",@"device",@"pushDebugGroup:",@"popDebugGroup",@"insertDebugSignpost:"];
    if(![allowed containsObject:name])Fail(f,[@"unsupported-selector:" stringByAppendingString:name]);
}
} // namespace UFRUIAlphaV1

@interface UFRUIAlphaEncoderProxyV1 : NSProxy {
@public id<MTLRenderCommandEncoder> actual;UFRUIAlphaFrameV1* frame;
}
@end
@implementation UFRUIAlphaEncoderProxyV1
- (NSMethodSignature*)methodSignatureForSelector:(SEL)selector {return [(id)actual methodSignatureForSelector:selector];}
- (BOOL)respondsToSelector:(SEL)selector {return [(id)actual respondsToSelector:selector];}
- (BOOL)conformsToProtocol:(Protocol*)protocol {return [(id)actual conformsToProtocol:protocol];}
- (void)forwardInvocation:(NSInvocation*)invocation {
    using namespace UFRUIAlphaV1;
    if(!frame->ended)@try {Invocation(frame,invocation);}@catch(NSException* e){Fail(frame,[@"invocation-diagnostic:" stringByAppendingString:e.name]);}
    // Preserve original failures and ABI; no typed-word dispatch or replay.
    [invocation invokeWithTarget:actual];
    if(invocation.selector==@selector(endEncoding)&&!frame->ended) {
        @try {Ended(frame);}@catch(NSException* e){Fail(frame,[@"end-diagnostic:" stringByAppendingString:e.name],P::FailureClass::GpuExecution);
            frame->ended=true;
            if(frame->mutated){
                UFRProbeScope internal;
                @try {Restore(frame,frame->commandBuffer);}
                @catch(NSException* restore){
                    Fail(frame,[@"end-restore:" stringByAppendingString:restore.name],P::FailureClass::GpuExecution);
                }
            }
        }
    }
}
@end

@interface UFRUIAlphaFinalEndProxyV1 : NSProxy {
@public
    id actual;
    id<MTLCommandBuffer> commandBuffer;
    UFRUIAlphaFinalEndObservationV1* observation;
}
@end
@implementation UFRUIAlphaFinalEndProxyV1
- (NSMethodSignature*)methodSignatureForSelector:(SEL)selector {
    return [actual methodSignatureForSelector:selector];
}
- (BOOL)respondsToSelector:(SEL)selector {
    return [actual respondsToSelector:selector];
}
- (BOOL)conformsToProtocol:(Protocol*)protocol {
    return [actual conformsToProtocol:protocol];
}
- (void)forwardInvocation:(NSInvocation*)invocation {
    if(invocation.selector!=@selector(endEncoding)) {
        [invocation invokeWithTarget:actual];
        return;
    }
    @try {
        [invocation invokeWithTarget:actual];
    }@catch(NSException*) {
        UFRUIAlphaV1::FinishFinalEnd(commandBuffer,observation,NO);
        @throw;
    }
    UFRUIAlphaV1::FinishFinalEnd(commandBuffer,observation,YES);
}
@end

namespace UFRUIAlphaV1 {
static UFRUIAlphaFinalEndObservationV1* ClaimFinalEndObservation(id<MTLCommandBuffer> cb,MTLRenderPassDescriptor* original) {
    if(!cb||!original||pendingFinalEndCount.load(std::memory_order_acquire)==0)return nil;
    auto* observation=(UFRUIAlphaFinalEndObservationV1*)objc_getAssociatedObject(cb,&finalEndKey);
    if(!observation||observation->descriptor!=original)return nil;
    bool expected=false;
    if(!observation->claimed.compare_exchange_strong(expected,true,std::memory_order_acq_rel))return nil;
    uint32_t cur=pendingFinalEndCount.load(std::memory_order_relaxed);
    while(cur>0&&!pendingFinalEndCount.compare_exchange_weak(cur,cur-1,std::memory_order_release,std::memory_order_relaxed)){}
    return observation;
}
static id WrapAlphaCapture(id<MTLCommandBuffer> cb,id<MTLRenderCommandEncoder> encoder,MTLRenderPassDescriptor* original) {
    if(g_probeInternal||!wrapPending.load(std::memory_order_acquire))return encoder;
    State& state=Shared();std::unique_lock<std::mutex> lock(state.mutex);auto* f=state.active;
    if(!f||!f->began||f->ended||f->commandBuffer!=cb||f->originalDescriptor!=(uintptr_t)(__bridge void*)original)return encoder;
    wrapPending.store(false,std::memory_order_release);
    if(!encoder) {
        Fail(f,@"original-final-encoder-nil",P::FailureClass::GpuExecution);
        f->ended.store(true,std::memory_order_release);
        f->completed.store(true,std::memory_order_release);
        lock.unlock();QueueWrite(f);
        return encoder;
    }
    f->encoder=encoder;f->mutated=f->plannedMutation;
    if(f->mutated)f->drawable=original.colorAttachments[0].texture;
    auto* proxy=[UFRUIAlphaEncoderProxyV1 alloc];proxy->actual=encoder;proxy->frame=f;return proxy;
}
static id Wrap(id<MTLCommandBuffer> cb,id<MTLRenderCommandEncoder> encoder,MTLRenderPassDescriptor* original) {
    auto* observation=ClaimFinalEndObservation(cb,original);
    id wrapped=WrapAlphaCapture(cb,encoder,original);
    if(!observation)return wrapped;
    if(!wrapped) {
        FinishFinalEnd(cb,observation,NO);
        return nil;
    }
    auto* proxy=[UFRUIAlphaFinalEndProxyV1 alloc];
    proxy->actual=wrapped;
    proxy->commandBuffer=cb;
    proxy->observation=observation;
    return proxy;
}
static void Poll(const void* spatialKey) {
    if(!Enabled()||ufr_runtime_stopping()||!spatialKey)return;
    @try {
        State& state=Shared();
        UFRUIAlphaFrameV1* expired=nil;
        {
            std::unique_lock<std::mutex> lock(state.mutex);
            if(state.stopped)return;
            auto* f=state.active;
            if(f&&!f->completed&&Now()>f->deadline) {
                f->cancelled.store(true,std::memory_order_release);
                if(!f->began&&!f->ended){
                    f->ended.store(true,std::memory_order_release);
                    f->completed.store(true,std::memory_order_release);
                    armed.store(0,std::memory_order_release);
                    Fail(f,@"request-expired-before-selection",P::FailureClass::Lifecycle);
                    expired=f;
                }
            }
        }
        if(expired)QueueWrite(expired);
        NSString* path=[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-ui-alpha.request.json"];
        int fd=open(path.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);if(fd<0)return;
        struct stat info{};char bytes[1025]{};ssize_t count=-1;
        if(!fstat(fd,&info)&&S_ISREG(info.st_mode)&&info.st_size>0&&info.st_size<=1024)count=read(fd,bytes,1024);close(fd);
        if(count<=0||count!=info.st_size)return;
        id request=[NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:bytes length:(NSUInteger)count] options:0 error:nullptr];
        double age=[NSDate date].timeIntervalSince1970-double(info.st_mtimespec.tv_sec)-double(info.st_mtimespec.tv_nsec)*1.e-9;
        if(![request isKindOfClass:[NSDictionary class]]||![request[@"schema"] isEqual:@"ufr.ui-alpha.request.v1"]||
           ![request[@"pid"] isKindOfClass:[NSNumber class]]||!P::requestIdentity([request[@"pid"] doubleValue],(uint32_t)getpid(),age)||
           ![request[@"flipY"] isKindOfClass:[NSNumber class]]||!P::flipValue([request[@"flipY"] doubleValue])||
           ![request[@"tag"] isKindOfClass:[NSString class]]||!UFRUIRecordV1::UIUnityBuild())return;
        NSData* tag=[request[@"tag"] dataUsingEncoding:NSASCIIStringEncoding allowLossyConversion:NO];
        if(!tag||!P::validTag((const char*)tag.bytes,tag.length))return;
        bool capture=[request[@"mode"] isEqual:@"capture"];if(!capture&&![request[@"mode"] isEqual:@"scan"])return;
        if(UFRUIRecordV1::uiState.load()==1||UFRUIRecordV1::uiState.load()==2)return;
        if(Arm(spatialKey,request[@"tag"],capture,[request[@"flipY"] unsignedIntValue]))[[NSFileManager defaultManager] removeItemAtPath:path error:nullptr];
    }@catch(NSException* exception){ULog("[UI-ALPHA] poll exception: %s",exception.name.UTF8String);}
}
static void Stop() {
    State& state=Shared();UFRUIAlphaFrameV1* stoppedFrame=nil;
    std::unique_lock<std::mutex> lock(state.mutex);state.stopped=true;armed.store(0);
    if(state.active&&!state.active->completed) {
        auto* f=state.active;f->cancelled.store(true,std::memory_order_release);
        if(!f->began){
            f->ended.store(true,std::memory_order_release);f->completed.store(true,std::memory_order_release);
            Fail(f,@"stopped-before-selection",P::FailureClass::Lifecycle);stoppedFrame=f;
        }
    }
    // A live proxy still holds its own frame. Every capture with added GPU work
    // also has a real completion lease. No game method/resource read is made.
    state.scan=nil;
    lock.unlock();
    if(stoppedFrame)QueueWrite(stoppedFrame);
}
} // namespace UFRUIAlphaV1
