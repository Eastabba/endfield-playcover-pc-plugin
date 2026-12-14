// Explicitly armed real-game OFFSCREEN FI experiment. No constructor, swizzle,
// commit, wait, setting write, or presentation. External bounded hooks only.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include "UFRGameFrameInterpolation.hpp"
#include "../UFRFrameCameraPolicy.hpp"
#include <array>
#include <vector>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <time.h>

namespace FI = UFRGameFrameInterpolationV1;
struct SceneInput {
    float view[380]{}, other[20]{};
    uint32_t frame=0, sceneFrame=0;
    double monotonic=0;
    bool reset=false, valid=false;
};
@interface UFRGameFIProbeFrameV4 : NSObject {
@public
    __strong id<MTLTexture> source,color,motion,depth;
    __strong NSDictionary* binding;
    SceneInput scene;
    bool cameraFound, encoded;
    NSUInteger motionStore,depthStore;
}
@end
@implementation UFRGameFIProbeFrameV4
@end
@interface UFRGameFIProbeEncoderV4 : NSObject {
@public
    __strong UFRGameFIProbeFrameV4* frame;
    __strong NSData* basic,*global;
    __strong NSDictionary* basicBinding,*globalBinding;
}
@end
@implementation UFRGameFIProbeEncoderV4
@end

static std::mutex fiMutex;
static std::atomic<bool> fiArmed{false};
static std::atomic<unsigned> fiEncoded{0},fiCompleted{0},fiErrors{0};
static thread_local bool fiInside=false;
static const void* fiSpatialKey=nullptr;
static char fiFrameKey,fiEncoderKey;
static NSString* fiTag;
static double fiUntil=0;
static unsigned fiSourceBudget=0,fiJitterMode=0,fiRingNext=0;
static float fiNear=NAN,fiFar=NAN,fiFov=NAN,fiAspect=NAN;
static uint64_t fiCameraID=0;
static std::array<SceneInput,64> fiRing;
API_AVAILABLE(macCatalyst(27.0)) static std::unique_ptr<FI::Experiment> fiExperiment;
struct Item {
    std::shared_ptr<FI::FrameRecord> record;
    __strong NSDictionary* caller;
    bool submitted=false;
};
static std::vector<Item> fiItems;
static std::array<std::atomic<uint64_t>,12> fiDebug;
static bool fiDebugWritten=false;


static double FINow() {
    timespec t{};clock_gettime(CLOCK_MONOTONIC_RAW,&t);
    return double(t.tv_sec)+double(t.tv_nsec)*1.e-9;
}
static NSString* FIPointer(id o) {
    return [NSString stringWithFormat:@"0x%llx",(unsigned long long)(__bridge void*)o];
}
static bool FIBuild() {
    const uint8_t expected[16]={0x40,0xb9,0xc9,0x54,0x02,0x07,0x3f,0xd5,0x9e,0x81,0xe3,0x87,0xd0,0x87,0xd4,0x80};
    for(uint32_t i=0;i<_dyld_image_count();++i) {
        const char* name=_dyld_get_image_name(i);
        if(!name||!strstr(name,"/UnityFramework.framework/UnityFramework"))continue;
        auto* h=(const mach_header_64*)_dyld_get_image_header(i);
        if(h->magic!=MH_MAGIC_64||h->cputype!=CPU_TYPE_ARM64||h->ncmds>4096||h->sizeofcmds>16*1024*1024)return false;
        const uint8_t* p=(const uint8_t*)(h+1),*end=p+h->sizeofcmds;
        for(uint32_t j=0;j<h->ncmds&&size_t(end-p)>=sizeof(load_command);++j) {
            auto* c=(const load_command*)p;
            if(c->cmdsize<sizeof(load_command)||c->cmdsize>size_t(end-p))return false;
            if(c->cmd==LC_UUID&&c->cmdsize==sizeof(uuid_command))
                return !memcmp(((const uuid_command*)c)->uuid,expected,16);
            p+=c->cmdsize;
        }
    }
    return false;
}
static dispatch_queue_t FIWriter() {
    static dispatch_queue_t q=dispatch_queue_create("ufr.game-fi.bounded-writer",DISPATCH_QUEUE_SERIAL);
    return q;
}
static void FIWrite(NSDictionary* json,NSData* bytes,NSString* stem) {
    NSString* p=[NSTemporaryDirectory() stringByAppendingPathComponent:stem];
    NSError* error=nil;
    NSData* data=[NSJSONSerialization dataWithJSONObject:json options:NSJSONWritingPrettyPrinted error:&error];
    if(!data||data.length>96*1024||![data writeToFile:[p stringByAppendingString:@".json"] options:NSDataWritingAtomic error:&error])fiErrors.fetch_add(1);
    if(bytes&&![bytes writeToFile:[p stringByAppendingString:@".bin"] options:NSDataWritingAtomic error:&error])fiErrors.fetch_add(1);
}
static bool FIRead(id object,const char* name,void* value,size_t bytes) {
    Class cls=objc_getClass("UFRCPPSpatialFrame");
    if(!object||object_getClass(object)!=cls)return false;
    Ivar iv=class_getInstanceVariable(cls,name);if(!iv)return false;
    ptrdiff_t off=ivar_getOffset(iv);
    if(off<ptrdiff_t(sizeof(id))||size_t(off)+bytes>class_getInstanceSize(cls))return false;
    memcpy(value,(const char*)(__bridge void*)object+off,bytes);return true;
}
static id FIObject(id object,const char* name) {
    __unsafe_unretained id value=nil;return FIRead(object,name,&value,sizeof(value))?value:nil;
}
static bool FIBool(id object,const char* name) {
    bool value=false;return FIRead(object,name,&value,sizeof(value))&&value;
}
static UFRFGInputShape FIShape(id<MTLTexture> t,NSUInteger store) {
    if(!t)return {};return {t.width,t.height,t.pixelFormat,t.usage,t.storageMode,t.sampleCount,store};
}

// Called at the genuine HGRenderPath_Render icall. This records CPU render
// input, never GPU memory. Exact matrix matching at the producer's real Metal
// binding associates it with that scene; ambiguous/missing matches are refused.
extern "C" __attribute__((visibility("default"))) void ufr_game_fi_render_input(const void* parameters) {
    if(!fiArmed.load(std::memory_order_acquire)||fiInside||!parameters)return;
    fiDebug[0].fetch_add(1);
    const char* p=(const char*)parameters;
    int basic=0,global=0;memcpy(&basic,p+16,4);memcpy(&global,p+12,4);
    int sceneSize[2]{},finalSize[2]{};memcpy(sceneSize,p+216,8);memcpy(finalSize,p+240,8);
    if(basic!=1312||global!=3328||sceneSize[0]!=2016||sceneSize[1]!=1260||finalSize[0]!=3024||finalSize[1]!=1890)return;
    const void* v=nullptr;const void* o=nullptr;memcpy(&v,p+40,8);memcpy(&o,p+24,8);
    if(!v||!o||(uintptr_t(v)&3)||(uintptr_t(o)&3))return;
    SceneInput s;memcpy(s.view,v,sizeof(s.view));memcpy(s.other,o,sizeof(s.other));
    memcpy(&s.frame,p+96,4);memcpy(&s.sceneFrame,(const char*)o+64,4);memcpy(&s.reset,p+74,1);
    s.monotonic=FINow();s.valid=true;
    for(float f:s.view)if(!std::isfinite(f))return;
    if(!s.frame||s.frame!=s.sceneFrame)return;
    std::lock_guard<std::mutex> lock(fiMutex);
    if(fiArmed.load()){fiRing[fiRingNext++%fiRing.size()]=s;fiDebug[1].fetch_add(1);}
}
static void FIBindBytes(UFRGameFIProbeEncoderV4* e,const void* bytes,size_t length,unsigned index,NSDictionary* binding) {
    UFRGameFIProbeFrameV4* f=e?e->frame:nil;
    if(!f||f->encoded||f->cameraFound||!bytes||(uintptr_t(bytes)&3))return;
    // BasicTransform and GlobalConstants must be observed on this SAME genuine
    // MRT encoder. A static camera's matrices alone cannot identify a frame.
    if(index==0&&length>=1312) {
        const float* p=(const float*)bytes;
        if(!(p[32]>.1f&&p[32]<4&&p[37]<-.1f&&p[37]>-8&&std::abs(p[43]+1)<1.e-5f))return;
        e->basic=[NSData dataWithBytes:bytes length:1312];e->basicBinding=binding;fiDebug[5].fetch_add(1);
    } else if(index==1) {
        uint32_t frame=0;if(!ufr_fg_shader_scene_frame(bytes,length,&frame))return;
        e->global=[NSData dataWithBytes:bytes length:432];e->globalBinding=binding;fiDebug[9].fetch_add(1);
    } else return;
    if(!e->basic||!e->global)return;
    unsigned matches=0;SceneInput selected;uint32_t shaderFrame=0;
    if(!ufr_fg_shader_scene_frame(e->global.bytes,e->global.length,&shaderFrame))return;
    for(const SceneInput& s:fiRing) {
        if(!s.valid||s.frame!=shaderFrame||FINow()-s.monotonic>.25)continue;
        if(ufr_fg_camera_frame_matches((const float*)e->basic.bytes,e->basic.length,e->global.bytes,e->global.length,s.view,sizeof(s.view),s.frame)){
            ++matches;selected=s;
        }
    }
    if(matches!=1){fiDebug[matches?7:6].fetch_add(1);return;}
    fiDebug[8].fetch_add(1);
    f->scene=selected;f->cameraFound=true;f->binding=@{@"basic":e->basicBinding?:@{},@"global":e->globalBinding?:@{},
        @"globalSceneFrameByteOffset":@428,@"globalSceneFrame":@(shaderFrame),@"sameProducerEncoder":@YES};
    if(!fiDebugWritten) {
        FIWrite(@{@"shaderSceneFrame":@(shaderFrame),@"cpuSceneFrame":@(selected.frame),@"matches":@(matches),
            @"age":@(FINow()-selected.monotonic),@"proof":@"bound GlobalConstants frame ID plus exact 15 BasicTransform matrices on the same MRT encoder",
            @"constantsDirectGPUReadback":@NO},nil,[NSString stringWithFormat:@"ufr-game-fi-%@-%d-binding-debug",fiTag,getpid()]);
        fiDebugWritten=true;
    }
}
extern "C" __attribute__((visibility("default"))) void
ufr_game_fi_encoder_begin(void* buffer,void* encoder,void* descriptor) {
    if(!fiArmed.load(std::memory_order_acquire)||fiInside)return;
    @autoreleasepool { @try {
        std::lock_guard<std::mutex> lock(fiMutex);
        id<MTLCommandBuffer> cb=(__bridge id<MTLCommandBuffer>)buffer;
        MTLRenderPassDescriptor* d=(__bridge MTLRenderPassDescriptor*)descriptor;
        UFRGameFIProbeFrameV4* f=objc_getAssociatedObject(cb,&fiFrameKey);
        if(f&&!f->encoded&&encoder&&d&&f->motion&&f->depth&&
           d.colorAttachments[1].texture==f->motion&&d.depthAttachment.texture==f->depth) {
            UFRGameFIProbeEncoderV4* e=[UFRGameFIProbeEncoderV4 new];e->frame=f;
            objc_setAssociatedObject((__bridge id)encoder,&fiEncoderKey,e,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
    } @catch(NSException*) {fiErrors.fetch_add(1);fiArmed.store(false);} }
}
extern "C" __attribute__((visibility("default"))) void
ufr_game_fi_bind(void* encoder,void* buffer,uint64_t offset,unsigned index,int stage) {
    if(!fiArmed.load(std::memory_order_acquire)||fiInside||!encoder||!buffer||index>1||stage<0||stage>1)return;
    @autoreleasepool { @try {
        UFRGameFIProbeEncoderV4* e=objc_getAssociatedObject((__bridge id)encoder,&fiEncoderKey);
        UFRGameFIProbeFrameV4* f=e?e->frame:nil;
        if(!f||f->encoded||f->cameraFound)return;
        fiDebug[3].fetch_add(1);
        id<MTLBuffer> b=(__bridge id<MTLBuffer>)buffer;
        const size_t required=index==0?1312:432;
        if(b.storageMode!=MTLStorageModeShared||!b.contents||(offset&3)||offset>=b.length||b.length-offset<required)return;
        std::lock_guard<std::mutex> lock(fiMutex);
        fiDebug[4].fetch_add(1);
        FIBindBytes(e,(const char*)b.contents+offset,required,index,@{@"kind":@"exact CPU payload at genuine producer Metal binding; not GPU constant readback",
            @"stage":stage?@"fragment":@"vertex",@"slot":@(index),@"buffer":FIPointer(b),@"offset":@(offset),
            @"heapBacked":@(b.heap!=nil),@"aliasable":@(b.isAliasable),@"GPUCopyOfHeapBufferAttempted":@NO});
    } @catch(NSException*) {fiErrors.fetch_add(1);fiArmed.store(false);} }
}
extern "C" __attribute__((visibility("default"))) void
ufr_game_fi_bind_array(void* encoder,void*const* buffers,const uint64_t* offsets,uint64_t location,uint64_t length,int stage) {
    if(!buffers||!offsets||location>=31||length>31)return;
    for(uint64_t i=0;i<length&&location+i<31;++i)ufr_game_fi_bind(encoder,buffers[i],offsets[i],unsigned(location+i),stage);
}
extern "C" __attribute__((visibility("default"))) void
ufr_game_fi_inline_bytes(void* encoder,const void* bytes,uint64_t length,unsigned index,int stage) {
    if(!fiArmed.load(std::memory_order_acquire)||fiInside||!encoder||!bytes||length<432||length>4096||index>1||stage<0||stage>1)return;
    @autoreleasepool { @try {
        UFRGameFIProbeEncoderV4* e=objc_getAssociatedObject((__bridge id)encoder,&fiEncoderKey);
        UFRGameFIProbeFrameV4* f=e?e->frame:nil;
        if(!f||f->encoded||f->cameraFound)return;
        fiDebug[3].fetch_add(1);
        std::lock_guard<std::mutex> lock(fiMutex);
        FIBindBytes(e,bytes,length,index,@{@"kind":@"exact genuine Metal setBytes CPU payload; not GPU readback",@"stage":stage?@"fragment":@"vertex",@"slot":@(index)});
    } @catch(NSException*) {fiErrors.fetch_add(1);fiArmed.store(false);} }
}

extern "C" __attribute__((visibility("default"))) int
ufr_game_fi_arm(const void* key,const char* tag,unsigned frames,double seconds,
                float nearPlane,float farPlane,float fov,float aspect,uint64_t cameraID,unsigned jitterMode) {
    @autoreleasepool { @try {
        std::lock_guard<std::mutex> lock(fiMutex);
        if(!pthread_main_np()||!FIBuild()||fiArmed.load()||fiEncoded.load()!=fiCompleted.load()||
           ![NSBundle.mainBundle.bundleIdentifier isEqualToString:@"com.gryphline.endfield.ios"]||
           !key||!tag||frames!=FI::kMinimumValidationSourceFrames||!std::isfinite(seconds)||seconds<=0||seconds>8||jitterMode>1)return -1;
        Dl_info info{};if(!dladdr(key,&info)||!info.dli_fname||!strstr(info.dli_fname,"libUnityFPSResolutionUnlocker.dylib"))return -2;
        const size_t n=strnlen(tag,49);if(!n||n>48)return -3;
        for(size_t i=0;i<n;++i)if(!isalnum((unsigned char)tag[i])&&tag[i]!='-')return -3;
        FI::CameraSnapshot check;check.worldToView=matrix_identity_float4x4;check.viewToClip=matrix_identity_float4x4;
        check.nearPlane=nearPlane;check.farPlane=farPlane;check.fieldOfViewDegrees=fov;check.aspectRatio=aspect;
        check.jitterPixelsX=check.jitterPixelsY=0;check.continuityID=cameraID;
        if(!FI::Detail::SaneCamera(check))return -4;
        if(@available(macCatalyst 27.0,*)) {
            NSError* error=nil;
            auto experiment=FI::Experiment::create(MTLCreateSystemDefaultDevice(),&error);
            if(!experiment||!experiment->arm(-1008,-630,frames,&error,UFRFGMotionCoordinateSpace::InputRenderPixels)) {
                FIWrite(@{@"error":error.localizedDescription?:@"FI factory/arm failed",@"gameFrameGenerationEnabled":@NO},nil,@"ufr-game-fi-arm-error");return -5;
            }
            fiExperiment=std::move(experiment);
        } else return -6;
        fiItems.clear();fiRing={};fiRingNext=0;for(auto& n:fiDebug)n.store(0);fiDebugWritten=false;
        fiEncoded.store(0);fiCompleted.store(0);fiErrors.store(0);
        fiNear=nearPlane;fiFar=farPlane;fiFov=fov;fiAspect=aspect;fiCameraID=cameraID;
        fiJitterMode=jitterMode;fiTag=[NSString stringWithUTF8String:tag];fiSpatialKey=key;fiSourceBudget=frames;
        fiUntil=FINow()+seconds;fiArmed.store(true,std::memory_order_release);return 1;
    } @catch(NSException* e) {FIWrite(@{@"error":e.reason?:@"arm exception"},nil,@"ufr-game-fi-arm-error");return -7;} }
}

extern "C" __attribute__((visibility("default"))) void
ufr_game_fi_observe(void* buffer,void* descriptor,int phase) {
    if(!fiArmed.load(std::memory_order_acquire)||fiInside)return;
    @autoreleasepool { @try {
        std::lock_guard<std::mutex> lock(fiMutex);
        if(!fiArmed.load()||FINow()>fiUntil||fiEncoded.load()>=fiSourceBudget){fiArmed.store(false);return;}
        id<MTLCommandBuffer> cb=(__bridge id<MTLCommandBuffer>)buffer;
        MTLRenderPassDescriptor* d=(__bridge MTLRenderPassDescriptor*)descriptor;
        if(!cb||!d||cb.status!=MTLCommandBufferStatusNotEnqueued)return;
        UFRGameFIProbeFrameV4* f=objc_getAssociatedObject(cb,&fiFrameKey);
        if(!phase) {
            auto* m=d.colorAttachments[1];auto* z=d.depthAttachment;
            if(!ufr_fg_readable_input(FIShape(m.texture,m.storeAction),90)||!ufr_fg_readable_input(FIShape(z.texture,z.storeAction),260)||
               m.resolveTexture||z.resolveTexture||m.level||m.slice||m.depthPlane||z.level||z.slice||z.depthPlane)return;
            if(!f){fiDebug[2].fetch_add(1);f=[UFRGameFIProbeFrameV4 new];objc_setAssociatedObject(cb,&fiFrameKey,f,OBJC_ASSOCIATION_RETAIN_NONATOMIC);}
            if(!f->encoded){
                // Every eligible MRT must prove the camera/frame again at its
                // own encoder bindings, even when it reuses these textures.
                f->cameraFound=false;f->binding=nil;f->scene={};
                f->motion=m.texture;f->depth=z.texture;f->motionStore=m.storeAction;f->depthStore=z.storeAction;
            }
            return;
        }
        if(!f||f->encoded||!f->cameraFound)return;
        id spatial=objc_getAssociatedObject(cb,fiSpatialKey);unsigned open=UINT32_MAX;
        if(!FIRead(spatial,"openEncoders",&open,sizeof(open))||open||!FIBool(spatial,"selected")||!FIBool(spatial,"encoded")||
           FIObject(spatial,"drawable")!=d.colorAttachments[0].texture)return;
        f->source=FIObject(spatial,"source");f->color=FIObject(spatial,"output");
        if(!ufr_fg_input_shapes(FIShape(f->source,1),FIShape(f->motion,f->motionStore),FIShape(f->depth,f->depthStore)))return;
        if(f->scene.reset&&fiEncoded.load()) {fiErrors.fetch_add(1);fiArmed.store(false);return;}
        FI::CameraSnapshot camera;
        memcpy(&camera.worldToView,f->scene.view,64);
        memcpy(&camera.viewToClip,(const char*)f->scene.view+(fiJitterMode?128:192),64);
        camera.nearPlane=fiNear;camera.farPlane=fiFar;camera.fieldOfViewDegrees=fiFov;camera.aspectRatio=fiAspect;
        camera.depthReversed=true;camera.continuityID=fiCameraID;
        camera.jitterPixelsX=fiJitterMode?f->scene.other[4]*1.5f:0;
        camera.jitterPixelsY=fiJitterMode?f->scene.other[5]*1.5f:0;
        const float expectedY=1.f/std::tan(fiFov*float(M_PI)/360.f);
        if(std::abs(camera.viewToClip.columns[1].y+expectedY)>.0001f||
           std::abs(camera.viewToClip.columns[0].x-expectedY/fiAspect)>.0001f) {
            fiErrors.fetch_add(1);fiArmed.store(false);return;
        }
        f->encoded=true;
        std::shared_ptr<FI::FrameRecord> record;NSError* error=nil;bool ok=false;
        struct Inside {Inside(){fiInside=true;}~Inside(){fiInside=false;}} inside;
        if(@available(macCatalyst 27.0,*))ok=fiExperiment->encode(cb,f->color,f->depth,f->motion,camera,f->scene.frame,f->scene.monotonic,&record,&error);
        if(record) {
            fiItems.push_back({record,@{@"actualSceneFrame":@(f->scene.frame),@"actualSceneFrameCount":@(f->scene.sceneFrame),
                @"cameraBinding":f->binding?:@{},@"cameraAssociation":@"exact GlobalConstants scene frame plus 15 BasicTransform matrices, at the same genuine MRT encoder bindings",
                @"cameraMatricesDirectGPUReadback":@NO,@"sourceTAAJitterPixels2K":@[@(f->scene.other[4]),@(f->scene.other[5])],
                @"jitterPolicyCandidate":fiJitterMode?@"jittered GPU projection plus 1.5x source pixel jitter":@"post-TAA color assumed stable: nonjittered GPU projection, zero color jitter",
                @"jitterPolicyVerified":@NO,@"boundary":@"genuine Spatial completed, zero open encoders, before original final render factory",
                @"motionStore":@(f->motionStore),@"depthStore":@(f->depthStore),@"displayUnchanged":@YES,
                @"sourceDeltaTimeSeconds":@(f->scene.other[14]),@"atUnix":@(NSDate.date.timeIntervalSince1970)},false});
            fiEncoded.fetch_add(1);
        }
        if(!ok) {
            FIWrite(@{@"error":error.localizedDescription?:@"encode rejected",@"actualSceneFrame":@(f->scene.frame),@"encoded":@(fiEncoded.load()),
                @"displayUnchanged":@YES},nil,[NSString stringWithFormat:@"ufr-game-fi-%@-%d-failure",fiTag,getpid()]);
            fiErrors.fetch_add(1);fiArmed.store(false);
        }
        if(fiEncoded.load()>=fiSourceBudget)fiArmed.store(false);
    } @catch(NSException* e) {fiErrors.fetch_add(1);fiArmed.store(false);FIWrite(@{@"error":e.reason?:@"observe exception"},nil,@"ufr-game-fi-observe-error");} }
}

extern "C" __attribute__((visibility("default"))) uint64_t ufr_game_fi_state() {
    @autoreleasepool {
        std::lock_guard<std::mutex> lock(fiMutex);
        if(fiArmed.load()&&FINow()>fiUntil)fiArmed.store(false);
        for(unsigned i=0;i<fiItems.size();++i) {
            Item& item=fiItems[i];auto r=item.record;
            if(item.submitted||!r->completed.load(std::memory_order_acquire))continue;
            item.submitted=true;
            NSDictionary* caller=item.caller;NSString* stem=[NSString stringWithFormat:@"ufr-game-fi-%@-%d-%u",fiTag,getpid(),i];
            dispatch_async(FIWriter(),^{@autoreleasepool {
                NSMutableDictionary* result=[r->metadata mutableCopy];result[@"caller"]=caller;
                result[@"completion"]=@{@"status":@(r->completionStatus),@"error":r->completionError?:[NSNull null],
                    @"encodeError":r->encodeError?:[NSNull null],@"gpuSucceeded":@(r->gpuSucceeded),
                    @"gpuStartTime":@(r->gpuStartTime),@"gpuEndTime":@(r->gpuEndTime),
                    @"liveOwnBytesAtCompletion":@(r->liveOwnAllocatedBytesAtCompletion)};
                NSData* bytes=r->samples()?[NSData dataWithBytes:r->samples() length:FI::kSampleBytes]:nil;
                FIWrite(result,bytes,stem);if(!r->gpuSucceeded)fiErrors.fetch_add(1);fiCompleted.fetch_add(1);
            }});
        }
        return uint64_t(fiEncoded.load())|(uint64_t(fiCompleted.load())<<16)|(uint64_t(fiErrors.load())<<32);
    }
}

extern "C" __attribute__((visibility("default"))) uint64_t ufr_game_fi_debug(unsigned i) { return i<fiDebug.size()?fiDebug[i].load():0; }

extern "C" __attribute__((visibility("default"))) void ufr_game_fi_stop() {
    std::lock_guard<std::mutex> lock(fiMutex);
    fiArmed.store(false,std::memory_order_release);
    if(@available(macCatalyst 27.0,*))fiExperiment.reset();
    // GPU completion Work owns its FI object/resources independently. Samples
    // remain with fiItems/the bounded writer until harvested; no dlclose.
}
