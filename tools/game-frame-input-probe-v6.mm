// Explicitly armed native diagnostics. No constructor, hooks, presentation or
// game-setting writes. The external, bounded controller observes the existing
// Spatial before-render function and passes its real arguments to observe().
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include "../UFRFrameInputPolicy.hpp"
#include <atomic>
#include <algorithm>
#include <cstring>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <mutex>
#include <time.h>

static_assert(MTLPixelFormatRGBA8Unorm==70 && MTLPixelFormatRGB10A2Unorm==90 &&
              MTLPixelFormatDepth32Float_Stencil8==260 && MTLStorageModePrivate==2 &&
              MTLStoreActionStore==1, "Policy must match the actual Metal SDK");
static constexpr NSUInteger FGWidth=504, FGHeight=315, FGBytes=FGWidth*FGHeight*32;
static_assert(FGBytes*2<16*1024*1024,"Two bounded GPU readback buffers");
static std::atomic<unsigned> fgEncoded{0},fgCompleted{0},fgErrors{0},fgCreated{0};
static std::atomic<bool> fgArmed{false};
static double fgUntil=0;
static const void* fgSpatialKey=nullptr;
static unsigned fgBudget=0;
static NSString* fgTag;
static id<MTLComputePipelineState> fgPipeline;
static std::mutex fgMutex;
static char fgFrameKey,fgEncoderKey;

@interface UFRFGInputsFrameV6 : NSObject {
@public
    __strong id<MTLTexture> color,source,motion,depth;
    __strong id<MTLBuffer> samples,uniformSamples;
    __strong id<MTLBuffer> boundBuffers[62];
    NSUInteger boundOffsets[62];
    __strong NSData* cpuBindingData[62];
    __strong NSDictionary* cpuBindingInfo[62];
    __strong NSDictionary* rejectedBindingInfo[62];
    __strong NSData* cpuSamples;
    __strong id<MTLBuffer> cameraBuffer;
    NSUInteger cameraOffset,cameraSlot;int cameraStage;
    __strong NSData* cameraAtBind;
    NSUInteger uniformBytes;
    __strong NSDictionary* metadata;
    NSUInteger motionStore,depthStore;
    bool encoded;
}
@end
@implementation UFRFGInputsFrameV6
@end

static double FGNow()
{
    timespec ts{};clock_gettime(CLOCK_MONOTONIC_RAW,&ts);
    return double(ts.tv_sec)+double(ts.tv_nsec)*1e-9;
}
static NSString* FGPointer(id value)
{ return [NSString stringWithFormat:@"0x%llx",(unsigned long long)(__bridge void*)value]; }
static bool FGBuild()
{
    const uint8_t uuid[16]={0x40,0xb9,0xc9,0x54,0x02,0x07,0x3f,0xd5,0x9e,0x81,0xe3,0x87,0xd0,0x87,0xd4,0x80};
    for(uint32_t i=0;i<_dyld_image_count();++i) {
        const char* name=_dyld_get_image_name(i);
        if(!name || !strstr(name,"/UnityFramework.framework/UnityFramework"))continue;
        auto* h=(const mach_header_64*)_dyld_get_image_header(i);
        if(h->magic!=MH_MAGIC_64 || h->cputype!=CPU_TYPE_ARM64 || h->ncmds>4096 ||
           h->sizeofcmds>16*1024*1024)return false;
        const uint8_t* p=(const uint8_t*)(h+1),*end=p+h->sizeofcmds;
        for(uint32_t j=0;j<h->ncmds && size_t(end-p)>=sizeof(load_command);++j) {
            auto* c=(const load_command*)p;
            if(c->cmdsize<sizeof(load_command)||c->cmdsize>size_t(end-p))return false;
            if(c->cmd==LC_UUID && c->cmdsize==sizeof(uuid_command))
                return !memcmp(((const uuid_command*)c)->uuid,uuid,16);
            p+=c->cmdsize;
        }
    }
    return false;
}
static NSDictionary* FGTexture(id<MTLTexture> t)
{
    if(!t)return @{};
    id resourceID=[NSNull null];
    if(@available(macOS 13.0,iOS 16.0,macCatalyst 16.0,*))resourceID=@(t.gpuResourceID._impl);
    return @{@"object":FGPointer(t),@"width":@(t.width),@"height":@(t.height),
        @"format":@(t.pixelFormat),@"storage":@(t.storageMode),@"usage":@(t.usage),
        @"samples":@(t.sampleCount),@"hazardTracking":@(t.hazardTrackingMode),
        @"framebufferOnly":@(t.framebufferOnly),@"gpuID":resourceID,
        @"heap":FGPointer(t.heap),@"label":t.label?:@""};
}
static UFRFGInputShape FGShape(id<MTLTexture> t,NSUInteger store)
{
    if(!t)return {};
    return {t.width,t.height,t.pixelFormat,t.usage,t.storageMode,t.sampleCount,store};
}
static bool FGPlain(id<MTLTexture> t)
{
    return t && t.textureType==MTLTextureType2D && t.sampleCount==1 &&
        t.arrayLength==1 && !t.parentTexture && !t.framebufferOnly &&
        t.hazardTrackingMode!=MTLHazardTrackingModeUntracked;
}
static bool FGReadBytes(id object,const char* name,void* dest,size_t length)
{
    Class cls=objc_getClass("UFRCPPSpatialFrame");
    if(!object || object_getClass(object)!=cls)return false;
    Ivar ivar=class_getInstanceVariable(cls,name);
    if(!ivar)return false;
    ptrdiff_t offset=ivar_getOffset(ivar);
    if(offset<ptrdiff_t(sizeof(id)) || size_t(offset)+length>class_getInstanceSize(cls))return false;
    memcpy(dest,(const char*)(__bridge void*)object+offset,length);return true;
}
static id FGReadObject(id object,const char* name)
{
    __unsafe_unretained id value=nil;
    return FGReadBytes(object,name,&value,sizeof(value))?value:nil;
}
static bool FGBool(id object,const char* name)
{ bool value=false;return FGReadBytes(object,name,&value,sizeof(value))&&value; }
static dispatch_queue_t FGWriter()
{
    static dispatch_queue_t queue=dispatch_queue_create("ufr.fg-inputs.bounded-writer",DISPATCH_QUEUE_SERIAL);
    return queue;
}
static void FGWrite(NSDictionary* json,NSData* bytes,NSString* stem)
{
    NSString* base=[NSTemporaryDirectory() stringByAppendingPathComponent:stem];
    if(bytes && ![bytes writeToFile:[base stringByAppendingString:@".bin"] options:NSDataWritingAtomic error:nullptr])
        fgErrors.fetch_add(1);
    NSData* data=[NSJSONSerialization dataWithJSONObject:json options:NSJSONWritingPrettyPrinted error:nullptr];
    if(!data || data.length>64*1024 ||
       ![data writeToFile:[base stringByAppendingString:@".json"] options:NSDataWritingAtomic error:nullptr])
        fgErrors.fetch_add(1);
}


// Exact real encoder bindings, not shader reflection or a memory search.
extern "C" __attribute__((visibility("default"))) void
ufr_fg_inputs_v6_encoder_begin(void* buffer,void* encoder,void* descriptor)
{
    if(!fgArmed.load(std::memory_order_acquire))return;
    @autoreleasepool { @try {
        std::lock_guard<std::mutex> lock(fgMutex);
        id<MTLCommandBuffer> cb=(__bridge id<MTLCommandBuffer>)buffer;
        id enc=(__bridge id)encoder;
        MTLRenderPassDescriptor* d=(__bridge MTLRenderPassDescriptor*)descriptor;
        UFRFGInputsFrameV6* f=objc_getAssociatedObject(cb,&fgFrameKey);
        if(!f || !enc || !d || f->encoded)return;
        auto* m=d.colorAttachments[1];auto* z=d.depthAttachment;
        if(m.texture==f->motion && z.texture==f->depth && f->motion && f->depth &&
            ufr_fg_readable_input(FGShape(m.texture,m.storeAction),90) &&
            ufr_fg_readable_input(FGShape(z.texture,z.storeAction),260))
            objc_setAssociatedObject(enc,&fgEncoderKey,f,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    } @catch(NSException*) {fgErrors.fetch_add(1);fgArmed.store(false);} }
}
extern "C" __attribute__((visibility("default"))) void
ufr_fg_inputs_v6_bind(void* encoder,void* buffer,uint64_t offset,unsigned index,int stage)
{
    if(!fgArmed.load(std::memory_order_acquire) || index>=31 || stage<0 || stage>1 || !buffer)return;
    @autoreleasepool { @try {
        std::lock_guard<std::mutex> lock(fgMutex);
        UFRFGInputsFrameV6* f=objc_getAssociatedObject((__bridge id)encoder,&fgEncoderKey);
        if(!f || f->encoded)return;
        id<MTLBuffer> b=(__bridge id<MTLBuffer>)buffer;
        if(!f->cameraBuffer && b.storageMode==MTLStorageModeShared && b.contents &&
           b.hazardTrackingMode==MTLHazardTrackingModeTracked && !b.heap && !b.isAliasable &&
           offset<b.length && b.length-offset>=1312) {
            float m[48];memcpy(m,(const char*)b.contents+offset,sizeof(m));
            bool finite=true;for(float x:m)finite=finite&&std::isfinite(x);
            if(finite && std::abs(m[3])<1e-6f && std::abs(m[7])<1e-6f && std::abs(m[11])<1e-6f &&
               std::abs(m[15]-1)<1e-6f && m[32]>.1f && m[32]<4 && m[37]<-.1f && m[37]>-8 &&
               std::abs(m[43]+1)<1e-6f && m[46]>.001f && m[46]<10 && std::abs(m[47])<1e-6f &&
               std::abs(std::abs(m[37]/m[32])-1.6f)<.01f) {
                f->cameraBuffer=b;f->cameraOffset=offset;f->cameraSlot=index;f->cameraStage=stage;
                f->cameraAtBind=[NSData dataWithBytes:(const char*)b.contents+offset length:1312];
            }
        }
        if(f->boundBuffers[stage*31+index] || f->cpuBindingData[stage*31+index])return;
        if(offset<b.length && b.length-offset>=64 && b.storageMode==MTLStorageModeShared && b.contents) {
            const unsigned i=stage*31+index;
            const NSUInteger n=std::min<NSUInteger>(4096,b.length-offset);
            f->cpuBindingData[i]=[NSData dataWithBytes:(const char*)b.contents+offset length:n];
            f->cpuBindingInfo[i]=@{@"kind":@"shared-buffer exact bytes at actual Metal bind",@"buffer":FGPointer(b),
                @"sourceOffset":@(offset),@"storage":@(b.storageMode),@"hazardTracking":@(b.hazardTrackingMode)};
            // Tracked shared bindings are also independently copied by the actual GPU below.
        }
        if(offset>=b.length || b.length-offset<64 || b.hazardTrackingMode==MTLHazardTrackingModeUntracked ||
           b.storageMode==MTLStorageModeMemoryless || b.heap || b.isAliasable) {
            const unsigned i=stage*31+index;
            if(!f->rejectedBindingInfo[i])f->rejectedBindingInfo[i]=@{@"stage":stage?@"fragment":@"vertex",@"slot":@(index),
              @"buffer":FGPointer(b),@"offset":@(offset),@"length":@(b.length),@"storage":@(b.storageMode),
              @"hazardTracking":@(b.hazardTrackingMode),@"heap":FGPointer(b.heap),@"aliasable":@(b.isAliasable)};
            return;
        }
        f->boundBuffers[stage*31+index]=b;f->boundOffsets[stage*31+index]=offset;
    } @catch(NSException*) {fgErrors.fetch_add(1);fgArmed.store(false);} }
}
extern "C" __attribute__((visibility("default"))) void
ufr_fg_inputs_v6_inline_bytes(void* encoder,const void* bytes,uint64_t length,unsigned index,int stage)
{
    if(!fgArmed.load(std::memory_order_acquire) || !bytes || length<64 || length>4096 || index>=31 || stage<0 || stage>1)return;
    @autoreleasepool { @try {
        std::lock_guard<std::mutex> lock(fgMutex);
        UFRFGInputsFrameV6* f=objc_getAssociatedObject((__bridge id)encoder,&fgEncoderKey);
        const unsigned i=stage*31+index;
        if(!f || f->encoded || f->cpuBindingData[i] || f->boundBuffers[i])return;
        f->cpuBindingData[i]=[NSData dataWithBytes:bytes length:length];
        f->cpuBindingInfo[i]=@{@"kind":@"inline bytes exact actual Metal setBytes payload"};
    } @catch(NSException*) {fgErrors.fetch_add(1);fgArmed.store(false);} }
}

extern "C" __attribute__((visibility("default"))) void
ufr_fg_inputs_v6_bind_array(void* encoder,void* const* buffers,const uint64_t* offsets,
                            uint64_t location,uint64_t length,int stage)
{
    if(!fgArmed.load(std::memory_order_acquire) || !buffers || !offsets || location>=31 || length>31)return;
    for(uint64_t i=0;i<length && location+i<31;++i)
        ufr_fg_inputs_v6_bind(encoder,buffers[i],offsets[i],unsigned(location+i),stage);
}

extern "C" __attribute__((visibility("default"))) int
ufr_fg_inputs_v6_arm(const void* spatialKey,const char* tag,unsigned frames,double seconds)
{
    @autoreleasepool { @try {
        std::lock_guard<std::mutex> lock(fgMutex);
        if(!pthread_main_np() || !FGBuild() || fgArmed.load() ||
           ![NSBundle.mainBundle.bundleIdentifier isEqualToString:@"com.gryphline.endfield.ios"] ||
           !spatialKey || !tag || frames<1 || frames>2 || !std::isfinite(seconds) || seconds<=0 || seconds>8 ||
           fgCompleted.load()!=fgEncoded.load())return -1;
        Dl_info info{};
        if(!dladdr(spatialKey,&info) || !info.dli_fname ||
           !strstr(info.dli_fname,"libUnityFPSResolutionUnlocker.dylib"))return -2;
        size_t n=strnlen(tag,49);if(!n||n>48)return -3;
        for(size_t i=0;i<n;++i)if(!((tag[i]>='a'&&tag[i]<='z')||(tag[i]>='A'&&tag[i]<='Z')||
            (tag[i]>='0'&&tag[i]<='9')||tag[i]=='-'))return -3;
        Class cls=objc_getClass("UFRCPPSpatialFrame");
        if(!cls || !class_getInstanceVariable(cls,"source") || !class_getInstanceVariable(cls,"output") ||
           !class_getInstanceVariable(cls,"openEncoders"))return -4;
        if(!fgPipeline) {
            id<MTLDevice> device=MTLCreateSystemDefaultDevice();NSError* error=nil;
            NSString* source=[NSString stringWithUTF8String:R"METAL(
#include <metal_stdlib>
using namespace metal;
struct Sample { float4 color; float4 aux; };
kernel void fg_sample(texture2d<float,access::read> color [[texture(0)]],
                      texture2d<float,access::read> motion [[texture(1)]],
                      depth2d<float,access::sample> depth [[texture(2)]],
                      device Sample* out [[buffer(0)]],uint2 gid [[thread_position_in_grid]]) {
    if(gid.x>=504 || gid.y>=315)return;
    uint2 p=gid*4+2,q=gid*6+3;
    float4 m=motion.read(p);
    out[gid.y*504+gid.x].color=color.read(q);
    out[gid.y*504+gid.x].aux=float4(m.xy,depth.read(p),m.w);
}
)METAL"];
            id<MTLLibrary> library=[device newLibraryWithSource:source options:nil error:&error];
            id<MTLFunction> function=[library newFunctionWithName:@"fg_sample"];
            fgPipeline=function?[device newComputePipelineStateWithFunction:function error:&error]:nil;
            if(!fgPipeline) { FGWrite(@{@"error":error.description?:@"pipeline creation failed"},nil,@"ufr-fg-inputs-v6-build-error");return -5; }
        }
        fgEncoded.store(0);fgCompleted.store(0);fgErrors.store(0);fgCreated.store(0);
        fgTag=[NSString stringWithUTF8String:tag];fgSpatialKey=spatialKey;fgBudget=frames;
        fgUntil=FGNow()+seconds;fgArmed.store(true,std::memory_order_release);return 1;
    } @catch(NSException* e) { FGWrite(@{@"error":e.reason?:@"arm exception"},nil,@"ufr-fg-inputs-v6-arm-error");return -6; } }
}

extern "C" __attribute__((visibility("default"))) uint64_t ufr_fg_inputs_v6_state()
{
    return uint64_t(fgEncoded.load()) | (uint64_t(fgCompleted.load())<<16) |
           (uint64_t(fgErrors.load())<<32);
}

extern "C" __attribute__((visibility("default"))) void
ufr_fg_inputs_v6_observe(void* buffer,void* descriptor,int phase)
{
    if(!fgArmed.load(std::memory_order_acquire))return;
    @autoreleasepool { @try {
        std::lock_guard<std::mutex> lock(fgMutex);
        if(!fgArmed.load() || FGNow()>fgUntil || fgEncoded.load()>=fgBudget) {
            fgArmed.store(false);return;
        }
        id<MTLCommandBuffer> cb=(__bridge id<MTLCommandBuffer>)buffer;
        MTLRenderPassDescriptor* d=(__bridge MTLRenderPassDescriptor*)descriptor;
        if(!cb || !d || cb.status!=MTLCommandBufferStatusNotEnqueued)return;
        UFRFGInputsFrameV6* f=objc_getAssociatedObject(cb,&fgFrameKey);
        if(!f) {
            if(phase || fgCreated.fetch_add(1)>=32)return;
            f=[UFRFGInputsFrameV6 new];objc_setAssociatedObject(cb,&fgFrameKey,f,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
        if(f->encoded)return;
        if(!phase) {
            auto* m=d.colorAttachments[1];auto* z=d.depthAttachment;
            if(m.texture && z.texture &&
               ufr_fg_readable_input(FGShape(m.texture,m.storeAction),90) &&
               ufr_fg_readable_input(FGShape(z.texture,z.storeAction),260) &&
               !m.resolveTexture && !z.resolveTexture && !m.level && !m.slice && !m.depthPlane &&
               !z.level && !z.slice && !z.depthPlane) {
                f->motion=m.texture;f->depth=z.texture;f->motionStore=m.storeAction;f->depthStore=z.storeAction;
            }
            return;
        }
        id spatial=objc_getAssociatedObject(cb,fgSpatialKey);
        unsigned open=UINT32_MAX;
        if(!spatial || !FGReadBytes(spatial,"openEncoders",&open,sizeof(open)) || open ||
           !FGBool(spatial,"selected") || !FGBool(spatial,"encoded"))return;
        id<MTLTexture> drawable=FGReadObject(spatial,"drawable");
        if(drawable!=d.colorAttachments[0].texture)return;
        f->source=FGReadObject(spatial,"source");f->color=FGReadObject(spatial,"output");
        if(!ufr_fg_input_shapes(FGShape(f->source,1),FGShape(f->motion,f->motionStore),FGShape(f->depth,f->depthStore)) ||
           !f->color || f->color.width!=3024 || f->color.height!=1890 || f->color.pixelFormat!=MTLPixelFormatRGBA8Unorm ||
           f->color.device!=cb.device || f->source.device!=cb.device || f->motion.device!=cb.device ||
           f->depth.device!=cb.device || fgPipeline.device!=cb.device)
            return;
        unsigned index=fgEncoded.load();NSString* tag=[fgTag copy];
        NSString* stem=[NSString stringWithFormat:@"ufr-fg-inputs-v6-%@-%d-%u",tag,getpid(),index];
        NSMutableDictionary* metadata=[@{@"schema":@"ufr.fg-game-inputs.v1",@"pid":@(getpid()),@"tag":tag,
            @"index":@(index),@"atUnix":@(NSDate.date.timeIntervalSince1970),@"monotonic":@(FGNow()),
            @"source":FGTexture(f->source),@"color":FGTexture(f->color),@"motion":FGTexture(f->motion),
            @"depth":FGTexture(f->depth),@"commandBuffer":FGPointer(cb),@"queue":FGPointer(cb.commandQueue),
            @"boundary":@"after genuine Spatial encode, before original final render factory; zero open encoders",
            @"motionStore":@(f->motionStore),@"depthStore":@(f->depthStore),
            @"grid":@[@(FGWidth),@(FGHeight)],@"sampleBytes":@32,@"readbackBytes":@(FGBytes),
            @"colorCoordinates":@"(x*6+3,y*6+3) in true 3024x1890 Spatial output",
            @"auxCoordinates":@"(x*4+2,y*4+2) in real 2016x1260 RGB10A2 and depth",
            @"layout":@"little-endian float32: colorRGBA, packedMotionRG, rawDepth, packedA; 8 floats per sample",
            @"gameFrameGenerationEnabled":@NO,@"displayUnchanged":@YES} mutableCopy];
        if(!FGPlain(f->source)||!FGPlain(f->color)||!FGPlain(f->motion)||!FGPlain(f->depth)) {
            metadata[@"error"]=@"untracked/framebufferOnly/nonplain input rejected before GPU work";
            FGWrite(metadata,nil,stem);fgErrors.fetch_add(1);fgArmed.store(false);return;
        }
        f->samples=[cb.device newBufferWithLength:FGBytes options:MTLResourceStorageModeShared];
        if(!f->samples) {metadata[@"error"]=@"sample allocation failed";FGWrite(metadata,nil,stem);fgErrors.fetch_add(1);fgArmed.store(false);return;}
        NSMutableArray* uniforms=[NSMutableArray array];
        f->uniformBytes=0;
        for(unsigned i=0;i<62;++i) {
            id<MTLBuffer> b=f->boundBuffers[i];if(!b)continue;
            const NSUInteger n=std::min<NSUInteger>(4096,b.length-f->boundOffsets[i]);
            [uniforms addObject:@{@"stage":i<31?@"vertex":@"fragment",@"slot":@(i%31),
                @"buffer":FGPointer(b),@"sourceOffset":@(f->boundOffsets[i]),@"length":@(n),
                @"readbackOffset":@(f->uniformBytes),@"storage":@(b.storageMode),@"hazardTracking":@(b.hazardTrackingMode)}];
            f->uniformBytes+=(n+255)&~NSUInteger(255);
        }
        if(f->cameraBuffer) {
            [uniforms addObject:@{@"camera":@YES,@"stage":f->cameraStage?@"fragment":@"vertex",@"slot":@(f->cameraSlot),
              @"buffer":FGPointer(f->cameraBuffer),@"sourceOffset":@(f->cameraOffset),@"length":@1312,
              @"readbackOffset":@(f->uniformBytes),@"storage":@(f->cameraBuffer.storageMode),@"hazardTracking":@(f->cameraBuffer.hazardTrackingMode)}];
            f->uniformBytes+=1536;
        }
        metadata[@"cameraMatrixBindingFound"]=@(f->cameraBuffer!=nil);
        metadata[@"cameraBindingGate"]=@"real tracked shared producer binding with affine view and Metal perspective projection (aspect1.6), not first default buffer";
        NSMutableArray* rejected=[NSMutableArray array];for(unsigned i=0;i<62;++i)if(f->rejectedBindingInfo[i])[rejected addObject:f->rejectedBindingInfo[i]];
        metadata[@"rejectedBindings"]=rejected;
        metadata[@"actualUniformBindings"]=uniforms;
        NSMutableData* cpuSamples=[NSMutableData data];NSMutableArray* cpuInfo=[NSMutableArray array];
        for(unsigned i=0;i<62;++i)if(f->cpuBindingData[i]) {
            NSMutableDictionary* info=[f->cpuBindingInfo[i] mutableCopy];
            info[@"stage"]=i<31?@"vertex":@"fragment";info[@"slot"]=@(i%31);
            info[@"length"]=@(f->cpuBindingData[i].length);info[@"readbackOffset"]=@(cpuSamples.length);
            [cpuInfo addObject:info];[cpuSamples appendData:f->cpuBindingData[i]];
        }
        f->cpuSamples=[cpuSamples copy];metadata[@"actualCPUUniformBindings"]=cpuInfo;
        metadata[@"CPUUniformProvenance"]=@"CPU copies of exact inline/shared payload at actual producer encoder binding, retained through true same-CB GPU completion; these bytes are NOT GPU readbacks";
        metadata[@"uniformScope"]=@"first actual tracked buffer binding in each slot0..30 of depth+packedMotion producer; GPU copy, no reflection";
        if(f->uniformBytes) {
            f->uniformSamples=[cb.device newBufferWithLength:f->uniformBytes options:MTLResourceStorageModeShared];
            if(!f->uniformSamples){fgErrors.fetch_add(1);fgArmed.store(false);return;}
            memset(f->uniformSamples.contents,0xff,f->uniformBytes);
        }
        memset(f->samples.contents,0xff,FGBytes); // NaN poison must be overwritten by actual GPU samples.
        // Completion owns every input and staging resource even if a subsequent
        // encode operation throws. No strong CB reference and no CPU GPU wait.
        [cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
            const bool ok=done.status==MTLCommandBufferStatusCompleted && !done.error &&
                [metadata[@"readbackEncoded"] boolValue] && !metadata[@"encodeError"];
            dispatch_async(FGWriter(),^{ @autoreleasepool {
                NSMutableDictionary* result=[metadata mutableCopy];
                result[@"completion"]=@{@"status":@(done.status),@"error":done.error.description?:[NSNull null],
                    @"gpuStartTime":@(done.GPUStartTime),@"gpuEndTime":@(done.GPUEndTime)};
                NSData* bytes=ok?[NSData dataWithBytes:f->samples.contents length:FGBytes]:nil;
                FGWrite(result,bytes,stem);
                if(ok && f->uniformSamples) {
                    NSData* uniformData=[NSData dataWithBytes:f->uniformSamples.contents length:f->uniformBytes];
                    if(![uniformData writeToFile:[[NSTemporaryDirectory() stringByAppendingPathComponent:stem] stringByAppendingString:@"-uniforms.bin"] options:NSDataWritingAtomic error:nullptr])fgErrors.fetch_add(1);
                }
                if(!ok)fgErrors.fetch_add(1);
                if(ok && f->cpuSamples.length && ![f->cpuSamples writeToFile:[[NSTemporaryDirectory() stringByAppendingPathComponent:stem] stringByAppendingString:@"-cpu-uniforms.bin"] options:NSDataWritingAtomic error:nullptr])fgErrors.fetch_add(1);
                if(ok && f->cameraAtBind && ![f->cameraAtBind writeToFile:[[NSTemporaryDirectory() stringByAppendingPathComponent:stem] stringByAppendingString:@"-camera-cpu.bin"] options:NSDataWritingAtomic error:nullptr])fgErrors.fetch_add(1);
                f->cameraBuffer=nil;f->cameraAtBind=nil;
                f->cpuSamples=nil;for(auto& b:f->cpuBindingData)b=nil;for(auto& b:f->cpuBindingInfo)b=nil;
                f->uniformSamples=nil;for(auto& b:f->boundBuffers)b=nil;
                f->samples=nil;f->source=nil;f->color=nil;f->depth=nil;f->motion=nil;
                fgCompleted.fetch_add(1);
            }});
        }];
        f->encoded=true;fgEncoded.fetch_add(1);
        if(f->uniformSamples) {
            id<MTLBlitCommandEncoder> blit=[cb blitCommandEncoder];
            if(!blit){metadata[@"encodeError"]=@"uniform blit nil";fgErrors.fetch_add(1);fgArmed.store(false);return;}
            @try {
                for(NSDictionary* u in uniforms) {
                    const unsigned i=[u[@"slot"] unsignedIntValue]+([u[@"stage"] isEqual:@"fragment"]?31:0);
                    [blit copyFromBuffer:[u[@"camera"] boolValue]?f->cameraBuffer:f->boundBuffers[i] sourceOffset:[u[@"camera"] boolValue]?f->cameraOffset:f->boundOffsets[i]
                        toBuffer:f->uniformSamples destinationOffset:[u[@"readbackOffset"] unsignedIntegerValue]
                        size:[u[@"length"] unsignedIntegerValue]];
                }
                metadata[@"uniformCopyEncoded"]=@YES;
            } @catch(NSException* ex) {metadata[@"encodeError"]=ex.reason?:@"uniform blit exception";fgErrors.fetch_add(1);fgArmed.store(false);}
            @finally {[blit endEncoding];}
        }
        id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];
        if(!e) {metadata[@"encodeError"]=@"compute encoder nil";fgErrors.fetch_add(1);fgArmed.store(false);return;}
        @try {
            e.label=@"UFR bounded game color/motion/depth sample; display unchanged";
            [e setComputePipelineState:fgPipeline];[e setTexture:f->color atIndex:0];
            [e setTexture:f->motion atIndex:1];[e setTexture:f->depth atIndex:2];
            [e setBuffer:f->samples offset:0 atIndex:0];
            [e dispatchThreads:MTLSizeMake(FGWidth,FGHeight,1) threadsPerThreadgroup:MTLSizeMake(16,8,1)];
            metadata[@"readbackEncoded"]=@YES;
        } @catch(NSException* error) {
            metadata[@"encodeError"]=error.reason?:@"sampling encode failed";fgErrors.fetch_add(1);
        } @finally { [e endEncoding]; }
        if(fgEncoded.load()>=fgBudget)fgArmed.store(false);
    } @catch(NSException* e) {
        fgErrors.fetch_add(1);fgArmed.store(false);
        FGWrite(@{@"error":e.reason?:@"observe exception"},nil,@"ufr-fg-inputs-v6-observe-error");
    } }
}
