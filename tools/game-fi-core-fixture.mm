// Component GPU test of the exact game-format FI core. Synthetic known motion,
// explicitly NOT an Endfield scene/presentation acceptance test. No UI actions.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#include "UFRGameFrameInterpolation.hpp"
#include <array>
#include <cstdio>
#include <time.h>

namespace FI=UFRGameFrameInterpolationV1;
struct alignas(16) Draw {
    simd_float4x4 projection;
    float currentX,previousX,z;
    uint32_t foreground;
};
static_assert(sizeof(Draw)==80,"MSL uniform layout");
static double Now(){timespec t{};clock_gettime(CLOCK_MONOTONIC_RAW,&t);return double(t.tv_sec)+t.tv_nsec*1.e-9;}
static id<MTLTexture> Texture(id<MTLDevice> d,MTLPixelFormat format,NSUInteger w,NSUInteger h,MTLTextureUsage usage) {
    auto* t=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:w height:h mipmapped:NO];
    t.storageMode=MTLStorageModePrivate;t.hazardTrackingMode=MTLHazardTrackingModeTracked;t.usage=usage;
    return [d newTextureWithDescriptor:t];
}
static bool Write(NSDictionary* json,NSData* data,NSString* stem) {
    NSError* error=nil;
    NSData* j=[NSJSONSerialization dataWithJSONObject:json options:NSJSONWritingPrettyPrinted error:&error];
    if(!j||![j writeToFile:[stem stringByAppendingString:@".json"] options:NSDataWritingAtomic error:&error])return false;
    return !data||[data writeToFile:[stem stringByAppendingString:@".bin"] options:NSDataWritingAtomic error:&error];
}
API_AVAILABLE(macCatalyst(27.0),macos(27.0)) static int Run(NSString* out,bool paced,bool smallMotion,bool forwardDepth,bool longHistory,bool uniqueTexture,bool renderPixelMotion,bool denseROI,bool offsetROI,bool vertical) {
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();NSError* error=nil;
    id<MTLCommandQueue> queue=[device newCommandQueue];
    auto experiment=FI::Experiment::create(device,&error);
    const unsigned sourceCount=longHistory?FI::kMaximumSourceFrames:FI::kMinimumValidationSourceFrames;
    UFRFGSampleRegion region;
    if(denseROI)region=vertical?UFRFGSampleRegion{1008,430,1008,790}:UFRFGSampleRegion{900,504,1008,948};
    if(offsetROI){region.x+=4;region.y+=5;}
    if(!experiment||!experiment->arm(renderPixelMotion?-1008:-1512,renderPixelMotion?-630:-945,sourceCount,&error,
        renderPixelMotion?UFRFGMotionCoordinateSpace::InputRenderPixels:UFRFGMotionCoordinateSpace::OutputColorPixels,region)) {
        Write(@{@"error":error.localizedDescription?:@"core factory/arm failed"},nil,[out stringByAppendingPathComponent:@"failure"]);return 2;
    }
    NSString* source=[FI::Detail::SamplingShaderSource() stringByAppendingString:@R"MSL(
#include <metal_stdlib>
using namespace metal;
struct Draw {float4x4 projection;float currentX,previousX,z;uint foreground;};
struct Vertex {float4 position [[position]];float4 currentClip,previousClip;float2 uv;uint foreground [[flat]];};
vertex Vertex fixture_vertex(uint id [[vertex_id]],constant Draw& d [[buffer(0)]]) {
    const float2 corners[6]={float2(-1,-1),float2(1,-1),float2(-1,1),float2(-1,1),float2(1,-1),float2(1,1)};
    float2 q=corners[id];bool vertical=(d.foreground&4)!=0;
    float2 extent=d.foreground?(vertical?float2(.68,.55):float2(.55,.68)):float2(100,100);
    Vertex v;v.currentClip=d.projection*float4(q*extent+(vertical?float2(0,d.currentX):float2(d.currentX,0)),d.z,1);
    v.previousClip=d.projection*float4(q*extent+(vertical?float2(0,d.previousX):float2(d.previousX,0)),d.z,1);
    v.position=v.currentClip;v.uv=q*.5+.5;v.foreground=d.foreground;return v;
}
struct Fragment {float4 color [[color(0)]];float4 motion [[color(1)]];};
fragment Fragment fixture_fragment(Vertex v [[stage_in]]) {
    Fragment f;float2 velocity=v.currentClip.xy/v.currentClip.w-v.previousClip.xy/v.previousClip.w;
    velocity.y=-velocity.y;float2 s=sign(velocity)*sqrt(abs(velocity)*.5f);
    f.motion=float4(.5f+.5f*s,0,1);
    if(v.foreground&2) {
        float x=v.uv.x,y=v.uv.y;
        float r=.8f+.09f*sin(x*17.3f+y*13.1f)+.04f*cos(x*53.7f-y*7.9f)+.015f*sin(x*y*121.3f);
        float g=.09f+.035f*sin(x*31.7f+y*27.9f)+.015f*cos(x*x*91.1f+y*41.3f);
        f.color=float4(r,g,.04f+.02f*sin(y*39.7f+x*11.3f),1);
    } else if(v.foreground){float stripe=fmod(floor(v.uv.x*14)+floor(v.uv.y*12),2.f);f.color=float4(.8f+.15f*stripe,.07f+.04f*stripe,.04f,1);}
    else {uint2 p=uint2(v.position.xy)/24;float c=((p.x+p.y)&1)?.07f:.16f;f.color=float4(c*.5f,c,c*1.4f,1);}
    return f;
}
kernel void fixture_sample_color(texture2d<float,access::read> color [[texture(0)]],
    device float4* samples [[buffer(0)]],constant uint4& region [[buffer(1)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=126||p.y>=79)return;
    uint2 xy=ufr_fi_sample_color_pixel(p,region);
    samples[p.y*126+p.x]=color.read(xy);
}
)MSL"];
    id<MTLLibrary> lib=[device newLibraryWithSource:source options:nil error:&error];
    auto* pd=[MTLRenderPipelineDescriptor new];pd.vertexFunction=[lib newFunctionWithName:@"fixture_vertex"];
    pd.fragmentFunction=[lib newFunctionWithName:@"fixture_fragment"];
    pd.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA8Unorm;
    pd.colorAttachments[1].pixelFormat=MTLPixelFormatRGB10A2Unorm;
    pd.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float_Stencil8;
    pd.stencilAttachmentPixelFormat=MTLPixelFormatDepth32Float_Stencil8;
    id<MTLRenderPipelineState> pso=[device newRenderPipelineStateWithDescriptor:pd error:&error];
    id<MTLComputePipelineState> samplePSO=[device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"fixture_sample_color"] error:&error];
    auto* ds=[MTLDepthStencilDescriptor new];ds.depthCompareFunction=forwardDepth?MTLCompareFunctionLess:MTLCompareFunctionGreater;ds.depthWriteEnabled=YES;
    id<MTLDepthStencilState> depthState=[device newDepthStencilStateWithDescriptor:ds];
    auto* sd=[MTLFXSpatialScalerDescriptor new];sd.inputWidth=2016;sd.inputHeight=1260;sd.outputWidth=3024;sd.outputHeight=1890;
    sd.colorTextureFormat=MTLPixelFormatRGBA8Unorm;sd.outputTextureFormat=MTLPixelFormatRGBA8Unorm;
    sd.colorProcessingMode=MTLFXSpatialScalerColorProcessingModePerceptual;
    id<MTLFXSpatialScaler> scaler=[sd newSpatialScalerWithDevice:device];
    if(!pso||!samplePSO||!depthState||!scaler) {
        Write(@{@"error":error.localizedDescription?:@"source/Spatial pipeline factory failed"},nil,[out stringByAppendingPathComponent:@"failure"]);return 3;
    }
    struct Inputs {__strong id<MTLTexture> color,motion,depth,scaled;};
    // Private, tracked source textures may be reused by the fixture's same
    // serial GPU queue, after each prior same-queue independent color copy.
    // This keeps extended history from allocating twelve sets of 2K/3K inputs.
    std::array<Inputs,3> input;
    for(auto& i:input) {
        i.color=Texture(device,MTLPixelFormatRGBA8Unorm,2016,1260,MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget|scaler.colorTextureUsage);
        i.motion=Texture(device,MTLPixelFormatRGB10A2Unorm,2016,1260,MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget);
        i.depth=Texture(device,MTLPixelFormatDepth32Float_Stencil8,2016,1260,MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget);
        i.scaled=Texture(device,MTLPixelFormatRGBA8Unorm,3024,1890,MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite|scaler.outputTextureUsage);
        if(!i.color||!i.motion||!i.depth||!i.scaled)return 4;
    }
    FI::CameraSnapshot camera;camera.worldToView=matrix_identity_float4x4;
    // Saved genuine Endfield GPU convention, negative Y and reversed Z. World
    // view is identity in this controlled fixture, not a claimed game camera.
    camera.viewToClip={simd_float4{1.1275296211242676f,0,0,0},simd_float4{0,-1.8040474653244019f,0,0},
        simd_float4{0,0,9.953975677490233e-6f,-1},simd_float4{0,0,.10000099241733551f,0}};
    camera.nearPlane=.1f;camera.farPlane=10000;camera.fieldOfViewDegrees=58;camera.aspectRatio=1.6f;
    camera.jitterPixelsX=camera.jitterPixelsY=0;camera.depthReversed=!forwardDepth;camera.continuityID=1;
    if(forwardDepth) {
        // Identical scene/color/MV; change only the depth representation and
        // corresponding exact camera Z projection/API flag for diagnosis.
        camera.viewToClip.columns[2].z=-(10000.f/(10000.f-.1f));
        camera.viewToClip.columns[3].z=-.1f*10000.f/(10000.f-.1f);
    }
    const float pixelsPerWorld=(vertical?1890.f*std::abs(camera.viewToClip.columns[1].y):3024.f*camera.viewToClip.columns[0].x)/(2.f*3.f);
    const float worldStep=smallMotion?16.f/pixelsPerWorld:.18f;
    const float pixelStep=worldStep*pixelsPerWorld;
    std::array<std::shared_ptr<FI::FrameRecord>,FI::kMaximumSourceFrames> records;
    std::array<__strong id<MTLCommandBuffer>,FI::kMaximumSourceFrames> buffers;
    dispatch_group_t group=dispatch_group_create();
    const auto renderSource=[&](Inputs& i,id<MTLCommandBuffer> cb,float phase) {
        auto* pass=[MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture=i.color;pass.colorAttachments[0].loadAction=MTLLoadActionClear;pass.colorAttachments[0].storeAction=MTLStoreActionStore;
        pass.colorAttachments[1].texture=i.motion;pass.colorAttachments[1].loadAction=MTLLoadActionClear;pass.colorAttachments[1].storeAction=MTLStoreActionStore;
        pass.depthAttachment.texture=i.depth;pass.depthAttachment.loadAction=MTLLoadActionClear;pass.depthAttachment.storeAction=MTLStoreActionStore;pass.depthAttachment.clearDepth=forwardDepth?1:0;
        pass.stencilAttachment.texture=i.depth;pass.stencilAttachment.loadAction=MTLLoadActionClear;pass.stencilAttachment.storeAction=MTLStoreActionDontCare;
        id<MTLRenderCommandEncoder> e=[cb renderCommandEncoderWithDescriptor:pass];
        [e setRenderPipelineState:pso];[e setDepthStencilState:depthState];[e setCullMode:MTLCullModeNone];
        Draw d{camera.viewToClip,0,0,-10,0};[e setVertexBytes:&d length:sizeof(d) atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
        d.currentX=-.3f+worldStep*phase;d.previousX=d.currentX-worldStep;d.z=-3;d.foreground=(uniqueTexture?3:1)|(vertical?4:0);
        [e setVertexBytes:&d length:sizeof(d) atIndex:0];[e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];[e endEncoding];
        scaler.colorTexture=i.color;scaler.outputTexture=i.scaled;scaler.inputContentWidth=2016;scaler.inputContentHeight=1260;
        [scaler encodeToCommandBuffer:cb];scaler.colorTexture=nil;scaler.outputTexture=nil;
    };
    bool encodeOK=true;unsigned accepted=0;NSString* failure=nil;double previousSourceTime=0;
    const double spacing=longHistory?1./30.:1./60.;
    for(unsigned n=0;n<sourceCount;++n) {
        if(paced&&previousSourceTime>0){double remaining=previousSourceTime+spacing-Now();if(remaining>0)[NSThread sleepForTimeInterval:remaining];}
        auto& i=input[n%input.size()];id<MTLCommandBuffer> cb=[queue commandBuffer];buffers[n]=cb;
        cb.label=[NSString stringWithFormat:@"UFR game-format core synthetic source%u (not game acceptance)",n];
        const double time=Now();previousSourceTime=time;
        renderSource(i,cb,float(n));
        bool ok=experiment->encode(cb,i.scaled,i.depth,i.motion,camera,n+1,time,&records[n],&error);
        if(records[n])++accepted;
        if(!ok){encodeOK=false;failure=error.localizedDescription?:@"core rejected source";}
        dispatch_group_enter(group);[cb addCompletedHandler:^(__unused id<MTLCommandBuffer> done){dispatch_group_leave(group);}];
        [cb enqueue];[cb commit];if(!ok)break;
    }
    const bool timeout=dispatch_group_wait(group,dispatch_time(DISPATCH_TIME_NOW,15*NSEC_PER_SEC))!=0;
    // A timed-out run exits without reading in-flight buffers. Resources remain
    // process-owned; no live game or settings are touched by this executable.
    if(timeout){Write(@{@"error":@"15s GPU completion deadline"},nil,[out stringByAppendingPathComponent:@"failure"]);return 5;}
    // Independently render known subframe positions through the identical
    // source + real Apple Spatial path. Source 0 is safe to reuse only after
    // ALL previous GPU work has completed. This wait is fixture-only.
    constexpr unsigned refCount=3;
    constexpr NSUInteger referenceBytes=FI::kSampleWidth*FI::kSampleHeight*sizeof(simd_float4);
    std::array<__strong id<MTLBuffer>,refCount> references;
    std::array<__strong id<MTLCommandBuffer>,refCount> refCommands;
    for(unsigned j=0;j<refCount;++j) {
        references[j]=[device newBufferWithLength:referenceBytes options:MTLResourceStorageModeShared|MTLResourceHazardTrackingModeTracked];
        if(!references[j]||!references[j].contents)return 7;
        memset(references[j].contents,0xff,referenceBytes);
        id<MTLCommandBuffer> cb=[queue commandBuffer];refCommands[j]=cb;
        cb.label=@"UFR independent known-subframe reference (fixture only)";
        const float fraction=.25f*float(j+1);
        renderSource(input[0],cb,float(sourceCount-2)+fraction);
        id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];
        if(!e)return 7;
        [e setComputePipelineState:samplePSO];[e setTexture:input[0].scaled atIndex:0];[e setBuffer:references[j] offset:0 atIndex:0];
        [e setBytes:&region length:sizeof(region) atIndex:1];
        [e dispatchThreads:MTLSizeMake(FI::kSampleWidth,FI::kSampleHeight,1) threadsPerThreadgroup:MTLSizeMake(16,16,1)];[e endEncoding];
        dispatch_group_enter(group);[cb addCompletedHandler:^(__unused id<MTLCommandBuffer> done){dispatch_group_leave(group);}];
        [cb commit];
    }
    if(dispatch_group_wait(group,dispatch_time(DISPATCH_TIME_NOW,15*NSEC_PER_SEC))!=0)return 7;
    for(unsigned j=0;j<refCount;++j) {
        id<MTLCommandBuffer> cb=refCommands[j];
        NSDictionary* m=@{@"fixtureOnly":@YES,@"gameAcceptance":@NO,@"phaseFromPreviousToCurrent":@(.25f*float(j+1)),
            @"sourceFramePhase":@(float(sourceCount-2)+.25f*float(j+1)),@"status":@(cb.status),
            @"error":cb.error.localizedDescription?:[NSNull null],@"sampleGrid":@[@(FI::kSampleWidth),@(FI::kSampleHeight)],
            @"sampleRegionColorPixels":@[@(region.x),@(region.y),@(region.width),@(region.height)],
            @"method":@"independent synthetic scene rendered at exact phase, then identical real MetalFX Spatial; float4 RGBA GPU readback"};
        NSData* data=[NSData dataWithBytes:references[j].contents length:referenceBytes];
        if(cb.status!=MTLCommandBufferStatusCompleted||cb.error||!Write(m,data,[out stringByAppendingPathComponent:[NSString stringWithFormat:@"reference-phase-%u",25*(j+1)]]))return 7;
    }
    NSMutableArray* summaries=[NSMutableArray array];bool complete=true;
    for(unsigned n=0;n<sourceCount;++n)if(records[n]) {
        auto r=records[n];if(!r->completed.load(std::memory_order_acquire)){complete=false;continue;}
        NSMutableDictionary* m=[r->metadata mutableCopy];m[@"fixture"]=@YES;m[@"gameAcceptance"]=@NO;
        m[@"fixtureMotion"]=@"red plane shifts per frame at z=-3; static patterned blue-green background";
        m[@"fixtureMotionAxis"]=vertical?@"y":@"x";
        m[@"fixtureWorldStep"]=@(worldStep);m[@"fixtureColorPixelStep"]=@(pixelStep);
        m[@"fixtureTexture"]=uniqueTexture?@"nonrepeating deterministic multi-frequency red pattern":@"periodic 14x12 red checker";
        m[@"fixtureMotionScaleHypothesis"]=renderPixelMotion?@"DIAGNOSTIC: input-render-pixel scale instead of output-color-pixel scale":@"output-color-pixel scale";
        m[@"completion"]=@{@"status":@(r->completionStatus),@"error":r->completionError?:[NSNull null],@"encodeError":r->encodeError?:[NSNull null],
            @"gpuSucceeded":@(r->gpuSucceeded),@"gpuStartTime":@(r->gpuStartTime),@"gpuEndTime":@(r->gpuEndTime)};
        NSData* bytes=r->samples()?[NSData dataWithBytes:r->samples() length:FI::kSampleBytes]:nil;
        if(!Write(m,bytes,[out stringByAppendingPathComponent:[NSString stringWithFormat:@"source-%u",n]]))complete=false;
        [summaries addObject:@{@"source":@(n),@"kind":m[@"kind"],@"completion":m[@"completion"],@"sampleBytes":@(bytes.length)}];
        complete=complete&&r->gpuSucceeded;
    }
    NSDictionary* summary=@{@"schema":@"ufr.game-format-core-fixture.v1",@"fixture":@YES,@"gameAcceptance":@NO,
        @"device":device.name?:@"",@"accepted":@(accepted),@"encodeOK":@(encodeOK),@"complete":@(complete),
        @"nativeSourcePaced":@(paced),@"minimumSourceSpacingSeconds":@(spacing),@"sourceCount":@(sourceCount),
        @"numericalValidationRequiredSeparately":@YES,
        @"failure":failure?:[NSNull null],@"sources":summaries,@"peakOwnBytes":@(experiment->peakOwnAllocatedBytes()),
        @"realSourceRGBA8Size":@[@2016,@1260],@"realSpatialOutputRGBA8Size":@[@3024,@1890],
        @"fieldFormats":@[@260,@90],@"displayOrGameModified":@NO};
    Write(summary,nil,[out stringByAppendingPathComponent:@"summary"]);
    printf("%s\n",[[summary description] UTF8String]);return encodeOK&&complete?0:6;
}
int main(int argc,const char* argv[]) {
    @autoreleasepool {
        if(argc<2||argc>11){fprintf(stderr,"usage: game-fi-core-fixture OUTPUT_DIRECTORY [--pace-60] [--small-motion] [--forward-depth] [--long-history] [--unique-texture] [--render-pixel-motion] [--dense-roi] [--offset-roi] [--vertical-motion]\n");return 1;}
        bool paced=false,smallMotion=false,forwardDepth=false,longHistory=false,uniqueTexture=false,renderPixelMotion=false,denseROI=false,offsetROI=false,vertical=false;
        for(int j=2;j<argc;++j) {
            if(!strcmp(argv[j],"--pace-60"))paced=true;
            else if(!strcmp(argv[j],"--small-motion"))smallMotion=true;
            else if(!strcmp(argv[j],"--forward-depth"))forwardDepth=true;
            else if(!strcmp(argv[j],"--long-history"))longHistory=true;
            else if(!strcmp(argv[j],"--unique-texture"))uniqueTexture=true;
            else if(!strcmp(argv[j],"--render-pixel-motion"))renderPixelMotion=true;
            else if(!strcmp(argv[j],"--dense-roi"))denseROI=true;
            else if(!strcmp(argv[j],"--offset-roi"))offsetROI=true;
            else if(!strcmp(argv[j],"--vertical-motion"))vertical=true;
            else return 1;
        }
        NSString* out=[NSString stringWithUTF8String:argv[1]];NSError* error=nil;
        if(![NSFileManager.defaultManager createDirectoryAtPath:out withIntermediateDirectories:YES attributes:nil error:&error])return 1;
        if(offsetROI&&!denseROI)return 1;
        if(@available(macCatalyst 27.0,macOS 27.0,*))return Run(out,paced,smallMotion,forwardDepth,longHistory,uniqueTexture,renderPixelMotion,denseROI,offsetROI,vertical);
        fprintf(stderr,"MetalFX FI API27 required\n");return 1;
    }
}
