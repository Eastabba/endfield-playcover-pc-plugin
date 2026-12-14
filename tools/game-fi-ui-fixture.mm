// Bounded, owned-GPU test of MetalFX's optional UI interfaces. This executable
// never attaches to or presents into the game. It does not validate game FG.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <simd/simd.h>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

static constexpr NSUInteger CW=3024,CH=1890,FW=2016,FH=1260,GW=126,GH=79;
static constexpr uint64_t MaximumOwned=200ull*1024*1024;
struct PixelSample {simd_float4 baseline,current,ui,output,knownUI;};
static_assert(sizeof(PixelSample)==80,"five float4 values");
struct alignas(16) RegionStats {uint32_t count,bad,maxDelta,r,g,b,reserved0,reserved1;};
static_assert(sizeof(RegionStats)==32,"MSL region counter ABI");
static id<MTLTexture> Texture(id<MTLDevice> device,MTLPixelFormat format,NSUInteger w,NSUInteger h,MTLTextureUsage usage) {
    auto* d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:w height:h mipmapped:NO];
    d.storageMode=MTLStorageModePrivate;d.hazardTrackingMode=MTLHazardTrackingModeTracked;d.usage=usage;
    return [device newTextureWithDescriptor:d];
}
static bool Write(NSString* path,NSDictionary* value) {
    NSData* data=[NSJSONSerialization dataWithJSONObject:value options:NSJSONWritingPrettyPrinted error:nullptr];
    return data&&[data writeToFile:path options:NSDataWritingAtomic error:nullptr];
}
static NSString* Shader() {return @R"MSL(
#include <metal_stdlib>
using namespace metal;
constant uint CW=3024,CH=1890,FW=2016,FH=1260;
bool foreground(uint2 p,uint n) {float x=float(p.x)-32.f*float(n);return x>=900&&x<2100&&p.y>=550&&p.y<1350;}
float4 scene(uint2 p,uint n) {
    float x=(float(p.x)-32.f*float(n))/CW,y=float(p.y)/CH;
    if(foreground(p,n))return float4(.72f+.12f*sin(x*53.f+y*17.f),.12f+.04f*cos(x*31.f-y*11.f),.06f,1);
    float c=((p.x/24+p.y/24)&1)?.09f:.17f;return float4(c*.45f,c,c*1.5f,1);
}
float4 knownUI(uint2 p,uint n) {
    if(p.x>=120&&p.x<840&&p.y>=150&&p.y<420) {
        bool stroke=(p.x/24)%3==0||(p.y/24)%4==0;
        return stroke?float4(.95f,.85f,.15f,1):float4(.1f,.25f,.5f,.45f);
    }
    if(p.x>=1000&&p.x<1850&&p.y>=650&&p.y<1040)return float4(.2f,.65f,.9f,.2f+.6f*float(p.x-1000)/850.f);
    int2 d=int2(p)-int2(1500+int(n)*5,1150);
    if((abs(d.x)<9&&abs(d.y)<80)||(abs(d.y)<9&&abs(d.x)<80))return float4(1,.1f,.7f,1);
    return float4(0);
}
float4 extraUI(uint2 p) {return p.x>=1400&&p.x<1720&&p.y>=800&&p.y<960?float4(.9f,.15f,.3f,.38f):float4(0);}
float4 knownForMode(uint2 p,uint n,uint mode) {
    float4 a=knownUI(p,n);if(mode!=8)return a;float4 b=extraUI(p);
    float alpha=b.a+a.a*(1-b.a);return float4(alpha>0?(b.rgb*b.a+a.rgb*a.a*(1-b.a))/alpha:float3(0),alpha);
}
kernel void source(texture2d<float,access::write> color [[texture(0)]],constant uint& n [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x<CW&&p.y<CH)color.write(scene(p,n),p);
}
kernel void motion(texture2d<float,access::write> mv [[texture(0)]],constant uint& n [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=FW||p.y>=FH)return;uint2 q=uint2((float2(p)+.5f)*float2(CW,CH)/float2(FW,FH));
    mv.write(float4(foreground(q,n)?-32.f/1.5f:0,0,0,0),p);
}
struct V {float4 p [[position]];};
vertex V vmain(uint id [[vertex_id]]) {const float2 p[3]={float2(-1,-1),float2(3,-1),float2(-1,3)};return {float4(p[id],0,1)};}
fragment float4 sceneFragment(V in [[stage_in]],texture2d<float,access::read> t [[texture(0)]]) {return t.read(uint2(in.p.xy));}
fragment float4 uiFragment(V in [[stage_in]],constant uint2& spec [[buffer(0)]]) {return spec.y?extraUI(uint2(in.p.xy)):knownUI(uint2(in.p.xy),spec.x);}
fragment float4 restoreFragment() {return float4(0,0,0,1);}
struct D {float z [[depth(any)]];};
fragment D depthMain(V in [[stage_in]],constant uint& n [[buffer(0)]]) {
    uint2 q=uint2(in.p.xy*float2(CW,CH)/float2(FW,FH));return {foreground(q,n)?(.1f/3.f):(.1f/10.f)};
}
kernel void ui(texture2d<float,access::read> c [[texture(0)]],texture2d<float,access::write> u [[texture(1)]],
    constant uint2& spec [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=CW||p.y>=CH)return;float4 v=knownForMode(p,spec.x,spec.y);
    if(spec.y==1)v.rgb*=v.a; // Pure premultiplied UI.
    if(spec.y>=3)v=float4(v.rgb*v.a+c.read(p).rgb*(1-v.a),1); // Actual final composite shape.
    if(spec.y==5)v=c.read(p); // Positive no-UI decomposition control.
    if(spec.y==6)v=float4(knownUI(p,spec.x).rgb*knownUI(p,spec.x).a+c.read(uint2(p.x,CH-1-p.y)).rgb*(1-knownUI(p,spec.x).a),1);
    u.write(v,p);
}
struct Stats {atomic_uint count,bad,maxDelta,r,g,b,reserved0,reserved1;};
kernel void recover(texture2d<float,access::read> q [[texture(0)]],texture2d<float,access::read> c [[texture(1)]],
    texture2d<float,access::write> u [[texture(2)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=CW||p.y>=CH)return;float4 v=q.read(p);u.write(float4(clamp(v.rgb-c.read(p).rgb*(1-v.a),0.f,1.f),v.a),p);
}
kernel void captureCheck(texture2d<float,access::read> q [[texture(0)]],texture2d<float,access::read> original [[texture(1)]],
    device Stats* s [[buffer(0)]],constant uint2& spec [[buffer(1)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=CW||p.y>=CH)return;float4 v=q.read(p);uint m;
    if(spec.y==0)m=uint(round(abs(v.a-knownForMode(p,spec.x,8).a)*255.f));
    else m=uint(round(max(max(abs(v.r-original.read(p).r),abs(v.g-original.read(p).g)),max(abs(v.b-original.read(p).b),abs(v.a-original.read(p).a)))*255.f));
    atomic_fetch_add_explicit(&s[spec.y].count,1,memory_order_relaxed);
    atomic_fetch_add_explicit(&s[spec.y].bad,uint(m>(spec.y==0?1:0)),memory_order_relaxed);
    atomic_fetch_max_explicit(&s[spec.y].maxDelta,m,memory_order_relaxed);
}
kernel void compare(texture2d<float,access::read> base [[texture(0)]],texture2d<float,access::read> out [[texture(1)]],
    device Stats* s [[buffer(0)]],constant uint2& spec [[buffer(1)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=CW||p.y>=CH)return;float4 v=knownForMode(p,spec.x,spec.y);
    uint region=v.a==0?0:(v.a==1?1:2);if(p.y>=650&&p.y<1040&&v.a>0&&v.a<1)region=3;
    float3 expected=(spec.y==0||spec.y==5||spec.y==7)?base.read(p).rgb:v.rgb*v.a+base.read(p).rgb*(1-v.a);
    uint3 a=uint3(round(clamp(expected,0.f,1.f)*255.f)),b=uint3(round(clamp(out.read(p).rgb,0.f,1.f)*255.f));
    uint3 d=uint3(abs(int3(a)-int3(b)));uint m=max(d.x,max(d.y,d.z));
    atomic_fetch_add_explicit(&s[region].count,1,memory_order_relaxed);
    atomic_fetch_add_explicit(&s[region].bad,uint(m>2),memory_order_relaxed);
    atomic_fetch_max_explicit(&s[region].maxDelta,m,memory_order_relaxed);
    atomic_fetch_add_explicit(&s[region].r,d.x,memory_order_relaxed);
    atomic_fetch_add_explicit(&s[region].g,d.y,memory_order_relaxed);
    atomic_fetch_add_explicit(&s[region].b,d.z,memory_order_relaxed);
}
kernel void samples(texture2d<float,access::read> base [[texture(0)]],texture2d<float,access::read> c [[texture(1)]],
    texture2d<float,access::read> u [[texture(2)]],texture2d<float,access::read> out [[texture(3)]],
    device float4* s [[buffer(0)]],constant uint2& spec [[buffer(1)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=126||p.y>=79)return;uint2 q=uint2((2*p+1)*uint2(CW,CH)/uint2(252,158));uint i=(p.y*126+p.x)*5;
    s[i]=base.read(q);s[i+1]=c.read(q);s[i+2]=u.read(q);s[i+3]=out.read(q);s[i+4]=knownForMode(q,spec.x,spec.y);
}
)MSL";}

API_AVAILABLE(macos(27.0),macCatalyst(27.0)) static int Run(NSString* directory) {
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();id<MTLCommandQueue> queue=[device newCommandQueue];
    NSError* error=nil;id<MTLLibrary> library=[device newLibraryWithSource:Shader() options:nil error:&error];
    if(!library){fprintf(stderr,"shader: %s\n",error.localizedDescription.UTF8String);return 2;}
    const auto pipeline=[&](NSString* name){return [device newComputePipelineStateWithFunction:[library newFunctionWithName:name] error:&error];};
    id<MTLComputePipelineState> source=pipeline(@"source"),motion=pipeline(@"motion"),ui=pipeline(@"ui"),compare=pipeline(@"compare"),samples=pipeline(@"samples"),recover=pipeline(@"recover"),captureCheck=pipeline(@"captureCheck");
    auto* pd=[MTLRenderPipelineDescriptor new];pd.vertexFunction=[library newFunctionWithName:@"vmain"];pd.fragmentFunction=[library newFunctionWithName:@"depthMain"];pd.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;
    id<MTLRenderPipelineState> depthPipeline=[device newRenderPipelineStateWithDescriptor:pd error:&error];
    auto* dd=[MTLDepthStencilDescriptor new];dd.depthCompareFunction=MTLCompareFunctionAlways;dd.depthWriteEnabled=YES;
    id<MTLDepthStencilState> depthState=[device newDepthStencilStateWithDescriptor:dd];
    if(!source||!motion||!ui||!compare||!samples||!recover||!captureCheck||!depthPipeline||!depthState)return 2;
    auto* cp=[MTLRenderPipelineDescriptor new];cp.vertexFunction=[library newFunctionWithName:@"vmain"];cp.fragmentFunction=[library newFunctionWithName:@"sceneFragment"];cp.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm;
    id<MTLRenderPipelineState> originalScene=[device newRenderPipelineStateWithDescriptor:cp error:&error];
    cp.colorAttachments[0].writeMask=MTLColorWriteMaskRed|MTLColorWriteMaskGreen|MTLColorWriteMaskBlue;
    id<MTLRenderPipelineState> rgbScene=[device newRenderPipelineStateWithDescriptor:cp error:&error];
    cp.colorAttachments[0].writeMask=MTLColorWriteMaskAll;cp.fragmentFunction=[library newFunctionWithName:@"uiFragment"];
    cp.colorAttachments[0].blendingEnabled=YES;cp.colorAttachments[0].sourceRGBBlendFactor=MTLBlendFactorSourceAlpha;cp.colorAttachments[0].destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
    cp.colorAttachments[0].sourceAlphaBlendFactor=MTLBlendFactorOne;cp.colorAttachments[0].destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
    id<MTLRenderPipelineState> uiScene=[device newRenderPipelineStateWithDescriptor:cp error:&error];
    cp.colorAttachments[0].blendingEnabled=NO;cp.colorAttachments[0].writeMask=MTLColorWriteMaskAlpha;cp.fragmentFunction=[library newFunctionWithName:@"restoreFragment"];
    id<MTLRenderPipelineState> restoreScene=[device newRenderPipelineStateWithDescriptor:cp error:&error];
    if(!originalScene||!rgbScene||!uiScene||!restoreScene)return 2;
    auto* fd=[MTLFXFrameInterpolatorDescriptor new];fd.colorTextureFormat=MTLPixelFormatRGBA8Unorm;fd.outputTextureFormat=MTLPixelFormatRGBA8Unorm;
    fd.uiTextureFormat=MTLPixelFormatBGRA8Unorm;fd.depthTextureFormat=MTLPixelFormatDepth32Float;fd.motionTextureFormat=MTLPixelFormatRG16Float;
    fd.inputWidth=FW;fd.inputHeight=FH;fd.outputWidth=CW;fd.outputHeight=CH;fd.requiresPrevColorTexture=YES;fd.distortionTextureEnabled=NO;fd.scaler=nil;
    id<MTLFXFrameInterpolator> first=[fd newFrameInterpolatorWithDevice:device];if(!first)return 3;
    MTLTextureUsage colors=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite|first.colorTextureUsage;
    std::array<__strong id<MTLTexture>,2> color{Texture(device,MTLPixelFormatRGBA8Unorm,CW,CH,colors),Texture(device,MTLPixelFormatRGBA8Unorm,CW,CH,colors)};
    id<MTLTexture> uiInput=Texture(device,MTLPixelFormatBGRA8Unorm,CW,CH,MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite|first.uiTextureUsage);
    id<MTLTexture> out=Texture(device,MTLPixelFormatRGBA8Unorm,CW,CH,MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite|first.outputTextureUsage);
    id<MTLTexture> baseline=Texture(device,MTLPixelFormatRGBA8Unorm,CW,CH,MTLTextureUsageShaderRead);
    id<MTLTexture> mv=Texture(device,MTLPixelFormatRG16Float,FW,FH,MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite|first.motionTextureUsage);
    id<MTLTexture> depth=Texture(device,MTLPixelFormatDepth32Float,FW,FH,MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget|first.depthTextureUsage);
    id<MTLTexture> originalUI=Texture(device,MTLPixelFormatBGRA8Unorm,CW,CH,MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget);
    id<MTLTexture> alphaUI=Texture(device,MTLPixelFormatBGRA8Unorm,CW,CH,MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget);
    id<MTLBuffer> statistics=[device newBufferWithLength:4*sizeof(RegionStats) options:MTLResourceStorageModeShared|MTLResourceHazardTrackingModeTracked];
    id<MTLBuffer> readback=[device newBufferWithLength:GW*GH*sizeof(PixelSample) options:MTLResourceStorageModeShared|MTLResourceHazardTrackingModeTracked];
    id<MTLBuffer> captureStats=[device newBufferWithLength:2*sizeof(RegionStats) options:MTLResourceStorageModeShared|MTLResourceHazardTrackingModeTracked];
    if(!color[0]||!color[1]||!uiInput||!out||!baseline||!mv||!depth||!statistics||!readback||!captureStats||!originalUI||!alphaUI)return 4;
    uint64_t own=statistics.allocatedSize+readback.allocatedSize+captureStats.allocatedSize;
    for(id<MTLTexture> texture in @[color[0],color[1],uiInput,out,baseline,mv,depth,originalUI,alphaUI])own+=texture.allocatedSize;
    if(own>MaximumOwned)return 4;
    NSMutableArray* reports=[NSMutableArray array];NSArray* names=@[@"baseline",@"pure-premultiplied",@"pure-straight",@"composited",@"negative-composite-as-pure",@"composited-no-ui",@"negative-flipped-scene",@"repeat-baseline",@"alpha-recovered-overlap"];
    const auto dispatch=[&](id<MTLComputeCommandEncoder> e,NSUInteger w,NSUInteger h){[e dispatchThreads:MTLSizeMake(w,h,1) threadsPerThreadgroup:MTLSizeMake(16,16,1)];};
    for(unsigned mode=0;mode<names.count;++mode) { @autoreleasepool {
        id<MTLFXFrameInterpolator> fi=mode?[fd newFrameInterpolatorWithDevice:device]:first;if(!fi)return 3;
        NSMutableArray* completions=[NSMutableArray array];
        for(unsigned n=0;n<5;++n) {
            id<MTLCommandBuffer> cb=[queue commandBuffer];id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];
            [e setComputePipelineState:source];[e setTexture:color[n%2] atIndex:0];[e setBytes:&n length:sizeof(n) atIndex:0];dispatch(e,CW,CH);
            [e setComputePipelineState:motion];[e setTexture:mv atIndex:0];dispatch(e,FW,FH);
            simd_uint2 spec{n,mode};[e setComputePipelineState:ui];[e setTexture:color[n%2] atIndex:0];[e setTexture:uiInput atIndex:1];[e setBytes:&spec length:sizeof(spec) atIndex:0];dispatch(e,CW,CH);[e endEncoding];
            if(mode==8) {
                for(unsigned variant=0;variant<2;++variant) {
                    auto* p=[MTLRenderPassDescriptor renderPassDescriptor];p.colorAttachments[0].texture=variant?alphaUI:originalUI;p.colorAttachments[0].loadAction=MTLLoadActionClear;p.colorAttachments[0].storeAction=MTLStoreActionStore;p.colorAttachments[0].clearColor=MTLClearColorMake(0,0,0,0);
                    id<MTLRenderCommandEncoder> a=[cb renderCommandEncoderWithDescriptor:p];[a setRenderPipelineState:variant?rgbScene:originalScene];[a setFragmentTexture:color[n%2] atIndex:0];[a drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[a setRenderPipelineState:uiScene];
                    for(unsigned layer=0;layer<2;++layer){simd_uint2 u{n,layer};[a setFragmentBytes:&u length:sizeof(u) atIndex:0];[a drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];}[a endEncoding];
                }
                id<MTLBlitCommandEncoder> b=[cb blitCommandEncoder];[b fillBuffer:captureStats range:NSMakeRange(0,captureStats.length) value:0];[b endEncoding];
                e=[cb computeCommandEncoder];[e setComputePipelineState:recover];[e setTexture:alphaUI atIndex:0];[e setTexture:color[n%2] atIndex:1];[e setTexture:uiInput atIndex:2];dispatch(e,CW,CH);
                simd_uint2 before{n,0};[e setComputePipelineState:captureCheck];[e setTexture:originalUI atIndex:1];[e setBuffer:captureStats offset:0 atIndex:0];[e setBytes:&before length:sizeof(before) atIndex:1];dispatch(e,CW,CH);[e endEncoding];
                auto* restore=[MTLRenderPassDescriptor renderPassDescriptor];restore.colorAttachments[0].texture=alphaUI;restore.colorAttachments[0].loadAction=MTLLoadActionLoad;restore.colorAttachments[0].storeAction=MTLStoreActionStore;
                id<MTLRenderCommandEncoder> a=[cb renderCommandEncoderWithDescriptor:restore];[a setRenderPipelineState:restoreScene];[a drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[a endEncoding];
                e=[cb computeCommandEncoder];[e setComputePipelineState:captureCheck];[e setTexture:alphaUI atIndex:0];[e setTexture:originalUI atIndex:1];[e setBuffer:captureStats offset:0 atIndex:0];simd_uint2 after{n,1};[e setBytes:&after length:sizeof(after) atIndex:1];dispatch(e,CW,CH);[e endEncoding];
            }
            auto* pass=[MTLRenderPassDescriptor renderPassDescriptor];pass.depthAttachment.texture=depth;pass.depthAttachment.loadAction=MTLLoadActionDontCare;pass.depthAttachment.storeAction=MTLStoreActionStore;
            id<MTLRenderCommandEncoder> r=[cb renderCommandEncoderWithDescriptor:pass];[r setRenderPipelineState:depthPipeline];[r setDepthStencilState:depthState];[r setCullMode:MTLCullModeNone];
            [r setFragmentBytes:&n length:sizeof(n) atIndex:0];[r drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[r endEncoding];
            if(n) {
                fi.colorTexture=color[n%2];fi.prevColorTexture=color[(n+1)%2];fi.outputTexture=out;fi.depthTexture=depth;fi.motionTexture=mv;
                fi.uiTexture=mode&&mode!=7?uiInput:nil;fi.uiTextureComposited=mode==3||mode==5||mode==6;fi.shouldResetHistory=n==1;
                fi.motionVectorScaleX=1;fi.motionVectorScaleY=1;fi.contentWidth=FW;fi.contentHeight=FH;fi.deltaTime=1.f/60;
                fi.nearPlane=.1f;fi.farPlane=10000;fi.fieldOfView=58;fi.aspectRatio=1.6f;fi.depthReversed=YES;fi.jitterOffsetX=0;fi.jitterOffsetY=0;
                fi.worldToViewMatrix=matrix_identity_float4x4;
                fi.viewToClipMatrix={simd_float4{1.1275296211242676f,0,0,0},simd_float4{0,-1.8040474653244019f,0,0},simd_float4{0,0,9.953975677490233e-6f,-1},simd_float4{0,0,.10000099241733551f,0}};
                [fi encodeToCommandBuffer:cb];fi.colorTexture=nil;fi.prevColorTexture=nil;fi.outputTexture=nil;fi.depthTexture=nil;fi.motionTexture=nil;fi.uiTexture=nil;
            }
            if(n==4) {
                if(!mode){id<MTLBlitCommandEncoder> b=[cb blitCommandEncoder];[b copyFromTexture:out sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(CW,CH,1) toTexture:baseline destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];[b endEncoding];}
                id<MTLBlitCommandEncoder> b=[cb blitCommandEncoder];[b fillBuffer:statistics range:NSMakeRange(0,statistics.length) value:0];[b endEncoding];
                e=[cb computeCommandEncoder];[e setComputePipelineState:compare];[e setTexture:baseline atIndex:0];[e setTexture:out atIndex:1];[e setBuffer:statistics offset:0 atIndex:0];[e setBytes:&spec length:sizeof(spec) atIndex:1];dispatch(e,CW,CH);
                [e setComputePipelineState:samples];[e setTexture:color[n%2] atIndex:1];[e setTexture:uiInput atIndex:2];[e setTexture:out atIndex:3];[e setBuffer:readback offset:0 atIndex:0];[e setBytes:&spec length:sizeof(spec) atIndex:1];dispatch(e,GW,GH);[e endEncoding];
            }
            dispatch_semaphore_t done=dispatch_semaphore_create(0);[cb addCompletedHandler:^(__unused id<MTLCommandBuffer> c){dispatch_semaphore_signal(done);}];[cb commit];
            if(dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,15*NSEC_PER_SEC)))return 5;
            if(cb.status!=MTLCommandBufferStatusCompleted||cb.error)return 5;
            [completions addObject:@{@"source":@(n),@"status":@(cb.status),@"error":cb.error.localizedDescription?:[NSNull null],@"wholeCBMilliseconds":@((cb.GPUEndTime-cb.GPUStartTime)*1000)}];
        }
        NSMutableArray* regions=[NSMutableArray array];auto* s=static_cast<const RegionStats*>(statistics.contents);
        for(unsigned i=0;i<4;++i)[regions addObject:@{@"region":@(i),@"pixels":@(s[i].count),@"pixelsOver2UNORM":@(s[i].bad),@"maxUNORMDelta":@(s[i].maxDelta),@"sumAbsUNORM":@[@(s[i].r),@(s[i].g),@(s[i].b)]}];
        NSString* stem=[directory stringByAppendingPathComponent:names[mode]];
        NSData* data=[NSData dataWithBytes:readback.contents length:GW*GH*sizeof(PixelSample)];
        if(![data writeToFile:[stem stringByAppendingString:@".bin"] options:NSDataWritingAtomic error:nullptr])return 6;
        NSMutableDictionary* report=[@{@"schema":@"ufr.fi-ui-fixture.v1",@"mode":names[mode],@"uiTextureComposited":@(mode==3||mode==5||mode==6),@"UIFormat":@(fi.uiTextureFormat),@"sourceFormat":@70,@"sourceCount":@5,@"interpolations":@4,@"completions":completions,@"regions":regions,@"sampleGrid":@[@(GW),@(GH)],@"sampleBytes":@(data.length),@"scope":@"owned synthetic UI API comparison, no game or presentation acceptance"} mutableCopy];
        if(mode==8){auto* a=static_cast<const RegionStats*>(captureStats.contents);report[@"alphaCaptureValidation"]=@{@"coveragePixels":@(a[0].count),@"coverageOver1UNORM":@(a[0].bad),@"coverageMaxUNORMDelta":@(a[0].maxDelta),@"visiblePixels":@(a[1].count),@"visibleRGBAUnequalPixels":@(a[1].bad),@"visibleMaxUNORMDelta":@(a[1].maxDelta),@"overlappingLayers":@2};}
        if(!Write([stem stringByAppendingString:@".json"],report))return 6;[reports addObject:report];
        printf("mode=%s complete; regions=%s\n",[names[mode] UTF8String],regions.description.UTF8String);
    }}
    return Write([directory stringByAppendingPathComponent:@"summary.json"],@{@"schema":@"ufr.fi-ui-fixture.summary.v1",@"device":device.name,@"ownedBytes":@(own),@"ownedByteLimit":@(MaximumOwned),@"opaqueMetalFXAllocationsExcluded":@YES,@"modes":reports,@"numericalAcceptance":@"PENDING independent analysis",@"gameModified":@NO,@"presentedFrames":@0})?0:6;
}
int main(int argc,char** argv) { @autoreleasepool {
    if(argc!=2)return 1;NSString* directory=[NSString stringWithUTF8String:argv[1]];
    if(![[NSFileManager defaultManager] createDirectoryAtPath:directory withIntermediateDirectories:YES attributes:nil error:nullptr])return 1;
    if(@available(macOS 27.0,macCatalyst 27.0,*))return Run(directory);return 1;
}}
