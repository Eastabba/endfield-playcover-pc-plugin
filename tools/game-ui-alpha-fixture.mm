// Independent CPU policy and owned-GPU fixture. Never attaches to a game.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <memory>
#include <algorithm>
#include "UFRUIAlphaPolicy.hpp"
#include <cassert>
#include <cstdio>
#include <limits>
#include <initializer_list>
static thread_local bool g_probeInternal=false;
static bool fixtureStopping=false,fixtureEnabled=true;
static bool ufr_runtime_stopping(){return fixtureStopping;}
static bool ufr_cpp_control_requested(const char*){return fixtureEnabled;}
struct UFRProbeScope {bool previous;UFRProbeScope():previous(g_probeInternal){g_probeInternal=true;}~UFRProbeScope(){g_probeInternal=previous;}};
#include "game-ui-replay-probe.mm"
#include "game-ui-alpha-probe.mm"
namespace P=UFRUIAlphaPolicy;
static void PolicyTests() {
    // Removing the known blend/attachment restrictions must fail these cases.
    P::Pipeline scene{};assert(!P::pipelineFailure(scene,true));
    scene.blend=true;assert(P::pipelineFailure(scene,true));scene.blend=false;
    P::Pipeline ui{};ui.blend=true;ui.sourceRGB=4;ui.destinationRGB=5;
    assert(!P::pipelineFailure(ui,false));ui.sourceRGB=1;assert(!P::pipelineFailure(ui,false));
    for(uint64_t factor:{0ull,2ull,3ull,5ull,6ull,7ull,8ull,9ull,10ull,11ull}) {
        ui.sourceRGB=factor;assert(P::pipelineFailure(ui,false));
    }
    ui.sourceRGB=4;ui.destinationRGB=7;assert(P::pipelineFailure(ui,false));
    ui.destinationRGB=5;ui.rgbOperation=1;assert(P::pipelineFailure(ui,false));ui.rgbOperation=0;
    ui.writeMask=7;assert(P::pipelineFailure(ui,false));ui.writeMask=15;
    ui.samples=4;assert(P::pipelineFailure(ui,false));ui.samples=1;
    ui.alphaToCoverage=true;assert(P::pipelineFailure(ui,false));ui.alphaToCoverage=false;
    ui.extraColors=true;assert(P::pipelineFailure(ui,false));ui.extraColors=false;
    ui.indirect=true;assert(P::pipelineFailure(ui,false));
    P::Pass pass{};assert(!P::passFailure(pass));
    pass.framebufferOnly=true;assert(P::passFailure(pass));pass.framebufferOnly=false;
    pass.width=2016;assert(P::passFailure(pass));pass.width=3024;
    pass.retained=false;assert(P::passFailure(pass));pass.retained=true;
    pass.exactDescriptor=false;assert(P::passFailure(pass));pass.exactDescriptor=true;
    pass.zeroOpen=false;assert(P::passFailure(pass));pass.zeroOpen=true;
    pass.resolve=true;assert(P::passFailure(pass));pass.resolve=false;
    pass.renderAndRead=false;assert(P::passFailure(pass));pass.renderAndRead=true;
    pass.counters=true;assert(P::passFailure(pass));pass.counters=false;
    assert(P::requestIdentity(123,123,0)&&P::requestIdentity(123,123,8));
    assert(!P::requestIdentity(123.1,123,0)&&!P::requestIdentity(123,123,-.001));
    assert(!P::requestIdentity(123,123,8.001)&&!P::requestIdentity(123,124,1));
    assert(!P::requestIdentity(std::numeric_limits<double>::quiet_NaN(),123,0));
    assert(P::flipValue(0)&&P::flipValue(1)&&!P::flipValue(.5));
    assert(P::validTag("capture-A1",10)&&!P::validTag("../x",4));
    const char nul[]={'a',0,'b'};assert(!P::validTag(nul,3));
    uint64_t used=0;assert(P::addOwned(24*1024*1024,used)&&used==24*1024*1024);
    assert(!P::addOwned(UINT64_MAX,used)&&used==24*1024*1024);
    used=P::OwnedLimit-1;assert(P::addOwned(1,used)&&!P::addOwned(1,used));
    // Stop/deadline cannot suppress restoration of an already mutated frame.
    assert(P::mustRestore(true,true,false));
    assert(!P::mustRestore(false,true,false)&&!P::mustRestore(true,false,false)&&!P::mustRestore(true,true,true));
    puts("PASS: alpha policy rejects unsafe blend/pass/request/budget shapes; mutated end requires restoration");
}
// Minimal production-shaped token. The real integration fixture separately
// checks that Spatial's original hook publishes these fields at the boundary.
@interface UFRCPPSpatialFrame : NSObject {
@public bool selected,encoded,applied,finalClosed;unsigned openEncoders;
    uintptr_t pendingDescriptor;id<MTLTexture> output;
}
@end
@implementation UFRCPPSpatialFrame
@end
@interface UFRUIAlphaFixtureEndV1 : NSProxy {
@public id<MTLRenderCommandEncoder> actual;UFRCPPSpatialFrame* token;
}
@end
@implementation UFRUIAlphaFixtureEndV1
- (NSMethodSignature*)methodSignatureForSelector:(SEL)selector{return [(id)actual methodSignatureForSelector:selector];}
- (void)forwardInvocation:(NSInvocation*)invocation {
    [invocation invokeWithTarget:actual];
    if(invocation.selector==@selector(setFragmentTexture:atIndex:))token->applied=true;
    if(invocation.selector==@selector(endEncoding)&&!fixtureStopping){token->finalClosed=true;token->openEncoders=0;}
}
@end
static NSString* FixtureShader() {return @R"MSL(
#include <metal_stdlib>
using namespace metal;
struct V {float4 p [[position]];};
vertex V v(uint i [[vertex_id]]){const float2 p[3]={float2(-1,-1),float2(3,-1),float2(-1,3)};return {float4(p[i],0,1)};}
kernel void fill(texture2d<float,access::write> t [[texture(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=t.get_width()||p.y>=t.get_height())return;
    t.write(float4(.1f+.3f*float(p.x)/3024.f,.12f+.5f*float(p.y)/1890.f,.18f,1),p);
}
fragment float4 scene(V in [[stage_in]],texture2d<float,access::read> t [[texture(0)]]){return t.read(uint2(in.p.xy));}
fragment float4 ui(V in [[stage_in]],constant uint& layer [[buffer(0)]]) {
    uint2 p=uint2(in.p.xy);bool inside=layer?(p.x>=900&&p.x<2000&&p.y>=600&&p.y<1400):(p.x>=400&&p.x<1600&&p.y>=300&&p.y<900);
    return inside?(layer?float4(.2f,.8f,.35f,.65f):float4(.9f,.15f,.25f,.42f)):float4(0);
}
)MSL";}
static id<MTLRenderPipelineState> FixturePipeline(id<MTLDevice> device,id<MTLLibrary> library,bool ui) {
    auto* d=[MTLRenderPipelineDescriptor new];d.vertexFunction=[library newFunctionWithName:@"v"];
    d.fragmentFunction=[library newFunctionWithName:ui?@"ui":@"scene"];d.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm;
    if(ui){auto* c=d.colorAttachments[0];c.blendingEnabled=YES;c.sourceRGBBlendFactor=MTLBlendFactorSourceAlpha;
        c.destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;c.sourceAlphaBlendFactor=MTLBlendFactorOne;
        c.destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;}
    id saved=UFRUIAlphaV1::SnapshotPipeline(d);assert(saved);
    NSError* error=nil;id pso=[device newRenderPipelineStateWithDescriptor:d error:&error];assert(pso&&!error);
    UFRUIAlphaV1::PipelineCreated(pso,saved);return pso;
}
static void OwnedGPU() {
    using namespace UFRUIAlphaV1;
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();assert(device);
    NSError* error=nil;id<MTLLibrary> library=[device newLibraryWithSource:FixtureShader() options:nil error:&error];assert(library&&!error);
    id<MTLRenderPipelineState> scenePipeline=FixturePipeline(device,library,false),uiPipeline=FixturePipeline(device,library,true);
    id<MTLComputePipelineState> fill=[device newComputePipelineStateWithFunction:[library newFunctionWithName:@"fill"] error:&error];assert(fill&&!error);
    id<MTLTexture> source=OwnedTexture(device,MTLPixelFormatRGBA8Unorm,MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite);
    id<MTLTexture> reference=OwnedTexture(device,MTLPixelFormatBGRA8Unorm,MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead);
    id<MTLTexture> target=OwnedTexture(device,MTLPixelFormatBGRA8Unorm,MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead);
    assert(source&&reference&&target);
    const uint16_t indices[]={0,1,2};id<MTLBuffer> index=[device newBufferWithBytes:indices length:sizeof(indices) options:MTLResourceStorageModeShared];assert(index);
    id<MTLCommandQueue> queue=[device newCommandQueue];assert(queue);static char key;
    id<MTLCommandBuffer> setup=[queue commandBuffer];id<MTLComputeCommandEncoder> c=[setup computeCommandEncoder];
    [c setTexture:source atIndex:0];Dispatch(c,fill,Width,Height);[c endEncoding];[setup commit];[setup waitUntilCompleted];assert(setup.status==MTLCommandBufferStatusCompleted&&!setup.error);
    auto render=[&](bool capture,bool unknown,bool stopping){
        assert(Arm(&key,capture?@"fixtureCapture":@"fixtureScan",capture,0));
        id<MTLCommandBuffer> cb=[queue commandBuffer];
        auto* d=[MTLRenderPassDescriptor renderPassDescriptor];d.colorAttachments[0].texture=capture?target:reference;
        d.colorAttachments[0].loadAction=MTLLoadActionDontCare;d.colorAttachments[0].storeAction=MTLStoreActionStore;
        auto* spatial=[UFRCPPSpatialFrame new];spatial->selected=true;spatial->encoded=true;spatial->output=source;
        spatial->pendingDescriptor=(uintptr_t)(__bridge void*)d;objc_setAssociatedObject(cb,&key,spatial,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        MTLRenderPassDescriptor* effective=BeforeRender(cb,d);
        auto* frame=Shared().active;
        if(frame->failure){fprintf(stderr,"Before failure: %s array=%lu image=%lu mem=%lu rate=%p\n",frame->failure.UTF8String,(unsigned long)d.renderTargetArrayLength,(unsigned long)d.imageblockSampleLength,(unsigned long)d.threadgroupMemoryLength,(__bridge void*)d.rasterizationRateMap);assert(false);}
        assert(capture?(effective!=d&&frame->sceneCopies==1):(effective==d&&!frame->sceneCopies));
        auto* wrapper=[UFRUIAlphaFixtureEndV1 alloc];wrapper->actual=[cb renderCommandEncoderWithDescriptor:effective];wrapper->token=spatial;assert(wrapper->actual);
        spatial->pendingDescriptor=0;spatial->openEncoders=1;
        id<MTLRenderCommandEncoder> e=Wrap(cb,(id)wrapper,d);assert((id)e!=(id)wrapper);
        [e setViewport:MTLViewport{0,0,double(Width),double(Height),0,1}];[e setScissorRect:MTLScissorRect{0,0,Width,Height}];
        [e setRenderPipelineState:scenePipeline];[e setFragmentTexture:source atIndex:0];[e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [e setRenderPipelineState:uiPipeline];
        for(unsigned layer=0;layer<2;layer++) {
            [e setFragmentBytes:&layer length:sizeof(layer) atIndex:0];
            [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:3 indexType:MTLIndexTypeUInt16 indexBuffer:index indexBufferOffset:0 instanceCount:1 baseVertex:0 baseInstance:0];
        }
        if(unknown)[e setCullMode:MTLCullModeNone];
        if(stopping){Stop();fixtureStopping=true;}
        [e endEncoding];assert(frame->ended);
        id<MTLBuffer> comparison=nil;
        if(capture) {
            assert(frame->restoreAttempted&&frame->restoreEncodes==1);
            comparison=[device newBufferWithLength:StatsWords*sizeof(uint32_t) options:MTLResourceStorageModeShared];memset(comparison.contents,0,comparison.length);
            id<MTLComputeCommandEncoder> compare=[cb computeCommandEncoder];
            [compare setTexture:reference atIndex:0];[compare setTexture:target atIndex:1];[compare setBuffer:comparison offset:0 atIndex:0];
            Dispatch(compare,frame->comparePipeline,Width,Height);[compare endEncoding];
        }
        dispatch_semaphore_t done=dispatch_semaphore_create(0);[cb addCompletedHandler:^(id<MTLCommandBuffer> actual){(void)actual;dispatch_semaphore_signal(done);}];
        [cb commit];[cb waitUntilCompleted];assert(dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,5*NSEC_PER_SEC))==0);
        assert(cb.status==MTLCommandBufferStatusCompleted&&!cb.error);
        if(capture) {
            const uint32_t* s=(const uint32_t*)comparison.contents;
            assert(s[RestorePixels]==5715360&&s[RestoreRGBBad]==0&&s[RestoreAlphaBad]==0&&s[RestoreMax]==0);
            assert(frame->completed&&!frame->scene&&!frame->snapshot&&!frame->ui&&!frame->stats&&!frame->samples);
            if(unknown)assert([frame->failure hasPrefix:@"unsupported-selector:"]);
            else if(stopping)assert(frame->cancelled.load()&&frame->failure&&!frame->spatialEndProven);
            else if(frame->failure){fprintf(stderr,"Capture failure: %s\n",frame->failure.UTF8String);assert(false);}
        }else assert(!frame->failure&&frame->completed);
        assert(UFRUIRecordV1::uiMutationOwner.load()==0);
        if(capture)printf("PASS: owned 3024x1890 capture%s%s; restore/reference all 5715360 RGBA pixels exact\n",unknown?" unknown-selector":"",stopping?" stop-mid-pass":"");
        else puts("PASS: owned 3024x1890 scan; zero additional GPU commands");
    };
    render(false,false,false);render(true,false,false);render(true,true,false);render(true,false,true);
}
int main(int argc,const char* argv[]) {@autoreleasepool {
    if(argc>1&&!strcmp(argv[1],"--disabled")) {
        fixtureEnabled=false;auto* d=[MTLRenderPipelineDescriptor new];assert(!UFRUIAlphaV1::SnapshotPipeline(d));
        auto* pass=[MTLRenderPassDescriptor renderPassDescriptor];
        assert(UFRUIAlphaV1::BeforeRender(nil,pass)==pass&&!UFRUIAlphaV1::Wrap(nil,nil,pass)&&!UFRUIAlphaV1::snapshotCount.load());
        puts("PASS: default-off path creates no device/snapshot/GPU commands");return 0;
    }
    PolicyTests();OwnedGPU();return 0;
}}
