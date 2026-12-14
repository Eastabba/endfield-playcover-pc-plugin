#pragma once
// Bounded, explicitly armed recording of the final genuine game encoder.
// V1 records typed effective bindings and SDK resource metadata only. It never
// alters a pass, submits/waits/presents, reflects shaders, or replays raw pointers.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include "UFRUIReplayPolicy.hpp"
#include <array>
#include <atomic>
#include <map>
#include <mutex>
#include <vector>
#include <time.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <fcntl.h>
#include <sys/stat.h>

namespace UFRUIRecordV1 {
namespace P=UFRUIReplayPolicy;
enum class Kind : unsigned {
    Unknown,Viewport,Scissor,Pipeline,Depth,VertexBuffers,FragmentBuffers,
    FragmentTextures,DrawPrimitives,VertexBuffer,FragmentSamplers,DrawIndexed,
    DrawIndexedExtended,VertexSamplers,VertexTextures,End,FragmentBuffer,
    VertexTexture,FragmentTexture,VertexSampler,FragmentSampler,VertexBytes,
    FragmentBytes,Debug
};
struct Event {
    Kind kind=Kind::Unknown;
    std::array<uint64_t,8> values{};
    std::array<__strong id,32> objects{};
    __strong NSData* bytes=nil;
    MTLViewport viewport{};
    MTLScissorRect scissor{};
};
struct Frame {
    __strong NSString* tag=nil;
    uint64_t generation=0;
    __strong id<MTLCommandBuffer> cb=nil;
    __strong id<MTLRenderCommandEncoder> encoder=nil;
    __strong MTLRenderPassDescriptor* descriptor=nil;
    __strong NSMutableDictionary* record=nil;
    __strong NSMutableDictionary* pipelines=[NSMutableDictionary dictionary];
    std::vector<Event> events;
    std::map<uintptr_t,__strong id<MTLBuffer>> buffers;
    std::map<uintptr_t,__strong id<MTLTexture>> textures;
    std::map<unsigned,unsigned> counts;
    __strong NSString* failure=nil;
    unsigned effectiveSpatialBindings=0;
    size_t payloadBytes=0;
    bool ended=false;
};
static std::mutex& UIMutex() {static auto* value=new std::mutex;return *value;}
// The diagnostic mutator and the read-only recorder share one reservation
// boundary. Matching-owner release prevents a late completion clearing a
// newer request, and all admissions use the same mutex.
static std::atomic<uint64_t> uiMutationOwner{0};
static std::unique_ptr<Frame> uiFrame;
static std::atomic<uintptr_t> uiEncoder{0};
static std::atomic<unsigned> uiState{0}; //0off,1armed,2recording,3written,4failed
static const void* uiSpatialKey=nullptr;
static NSString* uiTag=nil;
static double uiDeadline=0;
static uint64_t uiGeneration=1; // Protected with every request field by UIMutex.
// Optional caller supplies immutable cached factory metadata, never shader
// reflection or a function/library getter at the final render boundary.
static NSDictionary* (*uiPipelineMetadata)(id)=nullptr;
static thread_local bool uiInside=false;

static double UINow() {
    timespec t{};clock_gettime(CLOCK_MONOTONIC_RAW,&t);
    return double(t.tv_sec)+double(t.tv_nsec)*1.e-9;
}
static bool UIValidTag(NSString* tag) {
    return [tag isKindOfClass:[NSString class]] && tag.length && tag.length<=40 &&
        [tag rangeOfCharacterFromSet:[[NSCharacterSet characterSetWithCharactersInString:@"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-"] invertedSet]].location==NSNotFound;
}
static unsigned UIArmRequest(const void* spatialKey,NSString* tag,double seconds) {
    // Validate an immutable local before touching a previously admitted request.
    NSString* candidate=[tag copy];
    if(!spatialKey||!std::isfinite(seconds)||seconds<=0||seconds>8||!UIValidTag(candidate))return 0;
    std::lock_guard<std::mutex> lock(UIMutex());
    if(uiState.load()==2||uiMutationOwner.load(std::memory_order_acquire))return 0;
    ++uiGeneration;uiFrame.reset();uiEncoder.store(0);uiSpatialKey=spatialKey;uiTag=candidate;
    uiDeadline=UINow()+seconds;uiState.store(1,std::memory_order_release);return 1;
}
static bool UIReserveMutation(uint64_t owner) {
    std::lock_guard<std::mutex> lock(UIMutex());
    if(!owner||uiState.load()==1||uiState.load()==2||uiMutationOwner.load())return false;
    uiMutationOwner.store(owner,std::memory_order_release);return true;
}
static bool UIReleaseMutation(uint64_t owner) {
    return owner&&uiMutationOwner.compare_exchange_strong(owner,0,std::memory_order_acq_rel);
}
static void UIExpire(double now) {
    std::lock_guard<std::mutex> lock(UIMutex());
    const unsigned state=uiState.load();
    if((state!=1&&state!=2)||now<=uiDeadline)return;
    ++uiGeneration;uiEncoder.store(0);uiFrame.reset();uiTag=nil;uiSpatialKey=nullptr;uiDeadline=0;
    uiState.store(4,std::memory_order_release);
}
static void UIWriteComplete(uint64_t generation,bool ok) {
    std::lock_guard<std::mutex> lock(UIMutex());
    if(generation==uiGeneration&&uiState.load()==2)uiState.store(ok?3:4,std::memory_order_release);
}
static NSString* UIPointer(id object) {
    return [NSString stringWithFormat:@"0x%llx",(unsigned long long)(__bridge void*)object];
}
static id UIObject(uint64_t v) {return (__bridge id)(void*)(uintptr_t)v;}
static void UIFail(Frame& f,NSString* reason) {if(!f.failure)f.failure=[reason copy];}
static NSDictionary* UIResource(id<MTLResource> r) {
    if(!r)return @{};
    return @{ @"object":UIPointer(r), @"label":r.label?:@"", @"storage":@(r.storageMode),
              @"hazard":@(r.hazardTrackingMode), @"heap":UIPointer(r.heap),
              @"aliasable":@(r.isAliasable), @"allocated":@(r.allocatedSize) };
}
static NSDictionary* UITexture(id<MTLTexture> t) {
    if(!t)return @{};
    NSMutableDictionary* d=[UIResource(t) mutableCopy];
    [d addEntriesFromDictionary:@{ @"width":@(t.width), @"height":@(t.height), @"depth":@(t.depth),
        @"format":@(t.pixelFormat), @"type":@(t.textureType), @"samples":@(t.sampleCount),
        @"mips":@(t.mipmapLevelCount), @"arrayLength":@(t.arrayLength), @"usage":@(t.usage),
        @"framebufferOnly":@(t.framebufferOnly), @"parentTexture":UIPointer(t.parentTexture),
        @"buffer":UIPointer(t.buffer) }];
    return d;
}
static NSDictionary* UIAttachment(MTLRenderPassAttachmentDescriptor* a) {
    return @{ @"texture":UITexture(a.texture), @"resolve":UITexture(a.resolveTexture),
              @"load":@(a.loadAction), @"store":@(a.storeAction), @"level":@(a.level),
              @"slice":@(a.slice), @"depthPlane":@(a.depthPlane) };
}
static bool UIField(id object,const char* name,void* destination,size_t bytes) {
    if(!object)return false;
    Class actual=object_getClass(object);
    Class spatialCls=objc_getClass("UFRCPPSpatialFrame");
    Class temporalCls=objc_getClass("UFRCPPTemporalFGShim");
    if(actual!=spatialCls && (!temporalCls || actual!=temporalCls))return false;
    Ivar iv=class_getInstanceVariable(actual,name);if(!iv)return false;
    ptrdiff_t off=ivar_getOffset(iv);
    if(off<ptrdiff_t(sizeof(id))||size_t(off)+bytes>class_getInstanceSize(actual))return false;
    memcpy(destination,(const char*)(__bridge void*)object+off,bytes);return true;
}
static void UIKeepBuffer(Frame& f,id<MTLBuffer> b) {
    if(b)f.buffers.emplace((uintptr_t)(__bridge void*)b,b);
}
static void UIKeepTexture(Frame& f,id<MTLTexture> t) {
    if(t)f.textures.emplace((uintptr_t)(__bridge void*)t,t);
}
static NSString* UIRecordPath(NSString* tag,uint64_t generation) {
    return [NSTemporaryDirectory() stringByAppendingPathComponent:
        [NSString stringWithFormat:@"ufr-ui-record-%@-%d-g%llu.json",tag,getpid(),(unsigned long long)generation]];
}
static void UIWrite(std::unique_ptr<Frame> holder) {
    Frame& f=*holder;
    @try {
        NSMutableArray* buffers=[NSMutableArray array];
        for(const auto& pair:f.buffers) {
            NSMutableDictionary* d=[UIResource(pair.second) mutableCopy];
            d[@"length"]=@(pair.second.length);[buffers addObject:d];
        }
        NSMutableArray* textures=[NSMutableArray array];
        for(const auto& pair:f.textures)[textures addObject:UITexture(pair.second)];
        NSMutableDictionary* counts=[NSMutableDictionary dictionary];
        for(const auto& pair:f.counts)counts[[NSString stringWithFormat:@"%u",pair.first]]=@(pair.second);
        NSMutableArray* commands=[NSMutableArray array];
        for(const Event& event:f.events) {
            NSMutableArray* values=[NSMutableArray array],*objects=[NSMutableArray array];
            for(uint64_t value:event.values)[values addObject:@(value)];
            for(id object:event.objects)[objects addObject:UIPointer(object)];
            NSMutableDictionary* c=[@{ @"kind":@((unsigned)event.kind), @"values":values,
                @"objects":objects, @"inlineBytes":@(event.bytes.length) } mutableCopy];
            if(event.kind==Kind::VertexBuffers||event.kind==Kind::FragmentBuffers) {
                NSMutableArray* offsets=[NSMutableArray array];
                const NSUInteger* source=(const NSUInteger*)event.bytes.bytes;
                for(size_t i=0;i<event.bytes.length/sizeof(NSUInteger);i++)[offsets addObject:@(source[i])];
                c[@"offsets"]=offsets;
            } else if(event.kind==Kind::VertexBytes||event.kind==Kind::FragmentBytes)
                c[@"payloadBase64"]=[event.bytes base64EncodedStringWithOptions:0]?:@"";
            if(event.kind==Kind::Viewport)c[@"viewport"]=@[@(event.viewport.originX),@(event.viewport.originY),
                @(event.viewport.width),@(event.viewport.height),@(event.viewport.znear),@(event.viewport.zfar)];
            if(event.kind==Kind::Scissor)c[@"scissor"]=@[@(event.scissor.x),@(event.scissor.y),@(event.scissor.width),@(event.scissor.height)];
            if(event.kind==Kind::DrawIndexedExtended)c[@"signedBaseVertex"]=@((int64_t)event.values[6]);
            [commands addObject:c];
        }
        f.record[@"buffers"]=buffers;f.record[@"textures"]=textures;f.record[@"counts"]=counts;
        f.record[@"pipelines"]=f.pipelines;
        f.record[@"commands"]=commands;f.record[@"failure"]=f.failure?: (id)[NSNull null];
        f.record[@"ended"]=@(f.ended);f.record[@"gpuWorkAdded"]=@NO;f.record[@"replayed"]=@NO;
        f.record[@"effectiveSpatialBindings"]=@(f.effectiveSpatialBindings);
        f.record[@"sourcePointersSavedAsDiagnosticOnly"]=@YES;
        f.record[@"typedPayloadsComplete"]=@(f.failure==nil);
        f.record[@"generation"]=@(f.generation);
        f.record[@"tag"]=f.tag;
        NSError* error=nil;NSData* data=[NSJSONSerialization dataWithJSONObject:f.record options:NSJSONWritingPrettyPrinted error:&error];
        NSString* path=UIRecordPath(f.tag,f.generation);
        bool ok=data&&data.length<1024*1024&&[data writeToFile:path options:NSDataWritingAtomic error:&error];
        UIWriteComplete(f.generation,ok);
    } @catch(NSException* exception) { (void)exception;UIWriteComplete(f.generation,false); }
}

extern "C" __attribute__((visibility("default"))) unsigned ufr_ui_arm(const void* spatialKey,const char* tag,double seconds) {
    if(!tag||![[NSBundle mainBundle].bundleIdentifier isEqualToString:@"com.gryphline.endfield.ios"])return 0;
    return UIArmRequest(spatialKey,[NSString stringWithUTF8String:tag],seconds);
}
extern "C" __attribute__((visibility("default"))) unsigned ufr_ui_state() {return uiState.load(std::memory_order_acquire);}
extern "C" __attribute__((visibility("default"))) void ufr_ui_stop() {
    std::lock_guard<std::mutex> lock(UIMutex());++uiGeneration;uiEncoder.store(0);uiFrame.reset();
    uiTag=nil;uiSpatialKey=nullptr;uiDeadline=0;uiState.store(0);
}
extern "C" __attribute__((visibility("default"))) void ufr_ui_begin(id<MTLCommandBuffer> cb,id<MTLRenderCommandEncoder> encoder,MTLRenderPassDescriptor* d) {
    if(uiInside||uiState.load(std::memory_order_acquire)!=1||!cb||!encoder||!d)return;
    UIExpire(UINow());
    std::lock_guard<std::mutex> lock(UIMutex());if(uiState.load()!=1)return;
    if(UINow()>uiDeadline)return;
    @try {
        id spatial=objc_getAssociatedObject(cb,uiSpatialKey);bool selected=false,encoded=false;uintptr_t pending=0;
        if(!UIField(spatial,"selected",&selected,1)||!selected||!UIField(spatial,"encoded",&encoded,1)||!encoded||
           !UIField(spatial,"pendingDescriptor",&pending,sizeof(pending))||pending!=(uintptr_t)(__bridge void*)d)return;
        auto f=std::make_unique<Frame>();f->cb=cb;f->encoder=encoder;f->descriptor=[d copy];
        f->tag=uiTag;f->generation=uiGeneration;
        id<MTLTexture> color=d.colorAttachments[0].texture;
        unsigned extraColors=0,counterCount=0;
        for(unsigned i=1;i<8;i++)if(d.colorAttachments[i].texture)++extraColors;
        // Metal exposes four render-pass counter attachment slots.
        for(unsigned i=0;i<4;i++)if(d.sampleBufferAttachments[i].sampleBuffer)++counterCount;
        P::Pass shape{color.width,color.height,color.pixelFormat,color.sampleCount,
            d.colorAttachments[0].storeAction,d.colorAttachments[0].loadAction,
            d.depthAttachment.texture!=nil,d.stencilAttachment.texture!=nil,d.visibilityResultBuffer!=nil,
            counterCount!=0,d.colorAttachments[0].resolveTexture!=nil};
        f->record=[@{ @"schema":@"ufr.ui-record.v1", @"pid":@(getpid()), @"tag":uiTag,
            @"atNativeSeconds":@(UINow()), @"commandBuffer":UIPointer(cb), @"encoder":UIPointer(encoder),
            @"descriptor":UIPointer(d), @"retainedReferences":@(cb.retainedReferences), @"statusAtBegin":@(cb.status),
            @"color":UIAttachment(d.colorAttachments[0]), @"depth":UIAttachment(d.depthAttachment),
            @"stencil":UIAttachment(d.stencilAttachment), @"extraColors":@(extraColors),
            @"sampleBuffers":@(counterCount), @"visibilityBuffer":UIPointer(d.visibilityResultBuffer),
            @"initialStrictMirrorPassGate":@(P::mirrorPass(shape)&&!extraColors),
            @"diagnosticOnly":@YES, @"shaderQueries":@NO } mutableCopy];
        f->events.reserve(P::CommandLimit);uiFrame=std::move(f);
        uiEncoder.store((uintptr_t)(__bridge void*)encoder,std::memory_order_release);uiState.store(2,std::memory_order_release);
    } @catch(NSException* exception) {(void)exception;uiState.store(4,std::memory_order_release);}
}

// args holds all eight typed payload words. Pointer arrays and by-value structs
// are copied while the original invocation's argument storage remains alive.
static void UICapture(id encoder,unsigned kind,const uint64_t* args,uint64_t generation) {
    if(uiInside||!args||uiEncoder.load(std::memory_order_acquire)!=(uintptr_t)(__bridge void*)encoder)return;
    std::lock_guard<std::mutex> lock(UIMutex());
    if(!uiFrame||uiFrame->ended||uiFrame->encoder!=encoder||(generation&&uiFrame->generation!=generation))return;
    Frame& f=*uiFrame;
    @try {
        Kind k=(Kind)kind;++f.counts[kind];
        if(f.events.size()>=P::CommandLimit){UIFail(f,@"command-limit");return;}
        Event e;e.kind=k;std::copy(args,args+8,e.values.begin());
        auto one=[&](unsigned word,unsigned objectSlot){e.objects[objectSlot]=UIObject(args[word]);return e.objects[objectSlot];};
        auto array=[&](unsigned word,unsigned rangeWord,unsigned limit,bool buffer,bool texture){
            uint64_t start=args[rangeWord],count=args[rangeWord+1];
            if(!P::bindingRange(start,count,limit)||count>e.objects.size()||(count&&!args[word])){UIFail(f,@"binding-array-bounds");return;}
            const uintptr_t* list=(const uintptr_t*)(uintptr_t)args[word];
            for(unsigned i=0;i<count;i++){id object=UIObject(list[i]);e.objects[i]=object;if(buffer)UIKeepBuffer(f,object);if(texture)UIKeepTexture(f,object);}
        };
        switch(k) {
            case Kind::Viewport: if(args[0])memcpy(&e.viewport,(const void*)(uintptr_t)args[0],sizeof(e.viewport));else UIFail(f,@"nil-viewport");break;
            case Kind::Scissor: if(args[0])memcpy(&e.scissor,(const void*)(uintptr_t)args[0],sizeof(e.scissor));else UIFail(f,@"nil-scissor");break;
            case Kind::Pipeline: {
                id pipeline=one(0,0);
                if(pipeline&&uiPipelineMetadata&&!f.pipelines[UIPointer(pipeline)]) {
                    NSDictionary* metadata=uiPipelineMetadata(pipeline);
                    f.pipelines[UIPointer(pipeline)]=metadata?:@{@"status":@"UNKNOWN"};
                }
                break; }
            case Kind::Depth:one(0,0);break;
            case Kind::VertexBuffers:case Kind::FragmentBuffers: {
                array(0,2,31,true,false);
                if(args[3]&&!args[1]){UIFail(f,@"nil-offset-array");break;}
                if(args[3]<=31&&args[3])e.bytes=[NSData dataWithBytes:(const void*)(uintptr_t)args[1] length:args[3]*sizeof(NSUInteger)];
                if(e.bytes){const NSUInteger* offsets=(const NSUInteger*)e.bytes.bytes;
                    for(unsigned i=0;i<args[3];i++)if(e.objects[i]&&!P::bufferRange(((id<MTLBuffer>)e.objects[i]).length,offsets[i],0))UIFail(f,@"buffer-offset");}
                break; }
            case Kind::VertexBuffer:case Kind::FragmentBuffer: {
                id<MTLBuffer> b=one(0,0);UIKeepBuffer(f,b);
                if(args[2]>=31||(b&&!P::bufferRange(b.length,args[1],0)))UIFail(f,@"buffer-binding-range");break; }
            case Kind::VertexTextures:case Kind::FragmentTextures:array(0,1,128,false,true);break;
            case Kind::VertexSamplers:case Kind::FragmentSamplers:array(0,1,16,false,false);break;
            case Kind::VertexTexture:case Kind::FragmentTexture:UIKeepTexture(f,one(0,0));if(args[1]>=128)UIFail(f,@"texture-index");break;
            case Kind::VertexSampler:case Kind::FragmentSampler:one(0,0);if(args[1]>=16)UIFail(f,@"sampler-index");break;
            case Kind::VertexBytes:case Kind::FragmentBytes:
                if(!args[0]||!args[1]||args[1]>4096||args[2]>=31)UIFail(f,@"inline-byte-range");
                else e.bytes=[NSData dataWithBytes:(const void*)(uintptr_t)args[0] length:args[1]];break;
            case Kind::DrawIndexed:case Kind::DrawIndexedExtended: {
                id<MTLBuffer> b=one(3,0);UIKeepBuffer(f,b);
                if(!b||!P::indexRange(b.length,args[4],args[1],(unsigned)args[2]))UIFail(f,@"index-buffer-extent");break; }
            case Kind::DrawPrimitives: if(args[0]!=MTLPrimitiveTypeTriangle||args[1]||args[2]!=3)UIFail(f,@"unexpected-background-draw");break;
            case Kind::End:case Kind::Debug:break;
            default:UIFail(f,@"unsupported-command");break;
        }
        if(e.bytes.length>256*1024-f.payloadBytes){UIFail(f,@"payload-budget");e.bytes=nil;}
        f.payloadBytes+=e.bytes.length;f.events.push_back(std::move(e));
    } @catch(NSException* exception) {UIFail(f,[NSString stringWithFormat:@"caught-sdk-exception:%@",exception.name]);}
}
extern "C" __attribute__((visibility("default"))) void ufr_ui_capture(id encoder,unsigned kind,const uint64_t* args) {
    UICapture(encoder,kind,args,0);
}
static void UIEnded(id encoder,uint64_t generation) {
    if(uiInside||uiEncoder.load(std::memory_order_acquire)!=(uintptr_t)(__bridge void*)encoder)return;
    std::unique_ptr<Frame> f;
    {std::lock_guard<std::mutex> lock(UIMutex());
        if(!uiFrame||uiFrame->encoder!=encoder||(generation&&uiFrame->generation!=generation))return;
        uiFrame->ended=true;uiEncoder.store(0);f=std::move(uiFrame);}
    // The recorder performs no GPU work; its retained resources are released
    // synchronously before returning to the real end boundary, with no late read.
    UIWrite(std::move(f));
}
extern "C" __attribute__((visibility("default"))) void ufr_ui_ended(id encoder) {UIEnded(encoder,0);}
// Correct the first scene binding from the producer's applied replacement proof
// after its original wrapper has returned; later UI textures remain unchanged.
static void UIEffectiveSpatial(id encoder,uint64_t generation) {
    std::lock_guard<std::mutex> lock(UIMutex());
    if(!uiFrame||uiFrame->encoder!=encoder||uiFrame->generation!=generation||uiFrame->effectiveSpatialBindings||uiFrame->events.empty())return;
    Frame& f=*uiFrame;Event& e=f.events.back();
    bool single=e.kind==Kind::FragmentTexture&&e.values[1]==0;
    bool array=e.kind==Kind::FragmentTextures&&e.values[1]==0&&e.values[2]==1;
    if(!single&&!array)return;
    id spatial=objc_getAssociatedObject(f.cb,uiSpatialKey);bool applied=false;
    __unsafe_unretained id output=nil;
    if(!UIField(spatial,"applied",&applied,1)||!applied||!UIField(spatial,"output",&output,sizeof(output))||!output){
        UIFail(f,@"spatial-effective-binding-unproven");return;
    }
    e.objects[0]=output;UIKeepTexture(f,output);++f.effectiveSpatialBindings;
}
static void UIUnknown(id encoder,NSString* name,uint64_t generation,NSMethodSignature* signature=nil) {
    std::lock_guard<std::mutex> lock(UIMutex());
    if(uiFrame&&uiFrame->encoder==encoder&&uiFrame->generation==generation) {
        UIFail(*uiFrame,[@"unsupported-selector:" stringByAppendingString:name]);
        if(!uiFrame->record[@"unsupportedSelectors"])uiFrame->record[@"unsupportedSelectors"]=[NSMutableArray array];
        NSMutableArray* list=uiFrame->record[@"unsupportedSelectors"];
        if(list.count<32)[list addObject:@{@"selector":name,@"arguments":@(signature.numberOfArguments),
            @"returnType":signature?[NSString stringWithUTF8String:signature.methodReturnType]:@"unknown"}];
    }
}
static void UIInvocation(NSInvocation* invocation,id encoder,uint64_t generation) {
    NSString* name=NSStringFromSelector(invocation.selector);Kind kind=Kind::Unknown;
    uint64_t a[8]{};MTLViewport viewport{};MTLScissorRect scissor{};NSRange range{};
    auto word=[&](NSUInteger index,unsigned slot){
        NSUInteger size=0;NSGetSizeAndAlignment([invocation.methodSignature getArgumentTypeAtIndex:index],&size,nullptr);
        if(size>sizeof(a[slot])){UIUnknown(encoder,@"argument-size",generation);return;}
        [invocation getArgument:&a[slot] atIndex:index];
    };
    if([name isEqualToString:@"setViewport:"]){kind=Kind::Viewport;[invocation getArgument:&viewport atIndex:2];a[0]=(uintptr_t)&viewport;}
    else if([name isEqualToString:@"setScissorRect:"]){kind=Kind::Scissor;[invocation getArgument:&scissor atIndex:2];a[0]=(uintptr_t)&scissor;}
    else if([name isEqualToString:@"setRenderPipelineState:"]){kind=Kind::Pipeline;word(2,0);}
    else if([name isEqualToString:@"setDepthStencilState:"]){kind=Kind::Depth;word(2,0);}
    else if([name isEqualToString:@"setVertexBuffers:offsets:withRange:"]||[name isEqualToString:@"setFragmentBuffers:offsets:withRange:"]){
        kind=[name hasPrefix:@"setVertex"]?Kind::VertexBuffers:Kind::FragmentBuffers;word(2,0);word(3,1);
        [invocation getArgument:&range atIndex:4];a[2]=range.location;a[3]=range.length;
    } else if([name isEqualToString:@"setVertexTextures:withRange:"]||[name isEqualToString:@"setFragmentTextures:withRange:"]||
              [name isEqualToString:@"setVertexSamplerStates:withRange:"]||[name isEqualToString:@"setFragmentSamplerStates:withRange:"]){
        bool vertex=[name hasPrefix:@"setVertex"],texture=[name containsString:@"Textures:"];
        kind=texture?(vertex?Kind::VertexTextures:Kind::FragmentTextures):(vertex?Kind::VertexSamplers:Kind::FragmentSamplers);
        word(2,0);[invocation getArgument:&range atIndex:3];a[1]=range.location;a[2]=range.length;
    } else if([name isEqualToString:@"setVertexBuffer:offset:atIndex:"]||[name isEqualToString:@"setFragmentBuffer:offset:atIndex:"]){
        kind=[name hasPrefix:@"setVertex"]?Kind::VertexBuffer:Kind::FragmentBuffer;for(unsigned i=0;i<3;i++)word(2+i,i);
    } else if([name isEqualToString:@"setVertexTexture:atIndex:"]||[name isEqualToString:@"setFragmentTexture:atIndex:"]||
              [name isEqualToString:@"setVertexSamplerState:atIndex:"]||[name isEqualToString:@"setFragmentSamplerState:atIndex:"]){
        bool vertex=[name hasPrefix:@"setVertex"],texture=[name containsString:@"Texture:"];
        kind=texture?(vertex?Kind::VertexTexture:Kind::FragmentTexture):(vertex?Kind::VertexSampler:Kind::FragmentSampler);
        word(2,0);word(3,1);
    } else if([name isEqualToString:@"setVertexBytes:length:atIndex:"]||[name isEqualToString:@"setFragmentBytes:length:atIndex:"]){
        kind=[name hasPrefix:@"setVertex"]?Kind::VertexBytes:Kind::FragmentBytes;for(unsigned i=0;i<3;i++)word(2+i,i);
    } else if([name isEqualToString:@"drawPrimitives:vertexStart:vertexCount:"]){kind=Kind::DrawPrimitives;for(unsigned i=0;i<3;i++)word(2+i,i);}
    else if([name isEqualToString:@"drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:"]){
        kind=Kind::DrawIndexed;for(unsigned i=0;i<5;i++)word(2+i,i);
    } else if([name isEqualToString:@"drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:baseVertex:baseInstance:"]){
        kind=Kind::DrawIndexedExtended;for(unsigned i=0;i<8;i++)word(2+i,i);
    } else if([name isEqualToString:@"endEncoding"])kind=Kind::End;
    else if([@[@"label",@"setLabel:",@"device",@"pushDebugGroup:",@"popDebugGroup",@"insertDebugSignpost:"] containsObject:name])kind=Kind::Debug;
    else UIUnknown(encoder,name,generation,invocation.methodSignature);
    UICapture(encoder,(unsigned)kind,a,generation);
}
} // namespace UFRUIRecordV1

@interface UFRUIEncoderProxyV1 : NSProxy {
@public __strong id<MTLRenderCommandEncoder> actual;
    uint64_t generation;
}
@end
@implementation UFRUIEncoderProxyV1
- (NSMethodSignature*)methodSignatureForSelector:(SEL)selector {return [(id)actual methodSignatureForSelector:selector];}
- (BOOL)respondsToSelector:(SEL)selector {return [(id)actual respondsToSelector:selector];}
- (BOOL)conformsToProtocol:(Protocol*)protocol {return [(id)actual conformsToProtocol:protocol];}
- (void)forwardInvocation:(NSInvocation*)invocation {
    using namespace UFRUIRecordV1;
    const bool recording=uiEncoder.load(std::memory_order_acquire)==(uintptr_t)(__bridge void*)actual;
    if(recording)@try {UIInvocation(invocation,actual,generation);}@catch(NSException* exception){UIUnknown(actual,exception.name,generation);}
    // Forward outside our recorder's exception guard: preserve original failures.
    [invocation invokeWithTarget:actual];
    if(recording){
        @try {
            if(invocation.selector==@selector(endEncoding))UIEnded(actual,generation);
            else if(invocation.selector==@selector(setFragmentTextures:withRange:)||invocation.selector==@selector(setFragmentTexture:atIndex:))UIEffectiveSpatial(actual,generation);
        }@catch(NSException* exception){UIUnknown(actual,exception.name,generation);}
    }
}
@end

namespace UFRUIRecordV1 {
static id UIWrap(id<MTLRenderCommandEncoder> encoder) {
    if(!encoder||uiEncoder.load(std::memory_order_acquire)!=(uintptr_t)(__bridge void*)encoder)return encoder;
    std::lock_guard<std::mutex> lock(UIMutex());
    if(!uiFrame||uiFrame->encoder!=encoder)return encoder;
    UFRUIEncoderProxyV1* proxy=[UFRUIEncoderProxyV1 alloc];proxy->actual=encoder;proxy->generation=uiFrame->generation;return proxy;
}
static bool UIUnityBuild() {
    constexpr uint8_t expected[][16]={
        {0x40,0xb9,0xc9,0x54,0x02,0x07,0x3f,0xd5,0x9e,0x81,0xe3,0x87,0xd0,0x87,0xd4,0x80},
        {0x0f,0x92,0x77,0x0a,0x69,0x38,0x39,0x7f,0xa0,0xf2,0x27,0x2e,0x99,0x4b,0xa2,0x86},
    };
    for(uint32_t i=0;i<_dyld_image_count();++i){
        const char* name=_dyld_get_image_name(i);if(!name||!strstr(name,"/UnityFramework.framework/UnityFramework"))continue;
        auto* h=(const mach_header_64*)_dyld_get_image_header(i);
        if(h->magic!=MH_MAGIC_64||h->cputype!=CPU_TYPE_ARM64||h->ncmds>4096||h->sizeofcmds>16*1024*1024)return false;
        const uint8_t* p=(const uint8_t*)(h+1),*end=p+h->sizeofcmds;
        for(uint32_t j=0;j<h->ncmds&&size_t(end-p)>=sizeof(load_command);++j){
            auto* c=(const load_command*)p;if(c->cmdsize<sizeof(load_command)||c->cmdsize>size_t(end-p))return false;
            if(c->cmd==LC_UUID&&c->cmdsize==sizeof(uuid_command)) {
                for(const auto& uuid:expected)if(!memcmp(((const uuid_command*)c)->uuid,uuid,sizeof(uuid)))return true;
                return false;
            }
            p+=c->cmdsize;
        }
    }return false;
}
static void UIPoll(const void* spatialKey) {
    // Existing slow main-thread maintenance tick, no render-thread file reads.
    @try {
        UIExpire(UINow());
        NSString* path=[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-ui-record.request.json"];
        int fd=open(path.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);if(fd<0)return;
        struct stat info{};char bytes[1025]{};ssize_t count=-1;
        if(!fstat(fd,&info)&&S_ISREG(info.st_mode)&&info.st_size>0&&info.st_size<=1024)count=read(fd,bytes,1024);
        close(fd);
        if(count<=0||count!=info.st_size)return;
        double age=[NSDate date].timeIntervalSince1970-double(info.st_mtimespec.tv_sec)-double(info.st_mtimespec.tv_nsec)*1.e-9;
        id request=[NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:bytes length:(NSUInteger)count] options:0 error:nullptr];
        if(![request isKindOfClass:[NSDictionary class]]||![request[@"schema"] isEqual:@"ufr.ui-record.request.v1"]||
           ![request[@"pid"] isKindOfClass:[NSNumber class]]||!P::requestIdentity([request[@"pid"] doubleValue],(uint32_t)getpid(),age)||
           !UIValidTag(request[@"tag"])||!UIUnityBuild())return;
        if(ufr_ui_arm(spatialKey,[request[@"tag"] UTF8String],6))[[NSFileManager defaultManager] removeItemAtPath:path error:nullptr];
    }@catch(NSException* exception){ULog("[UI-RECORD] poll exception: %s",exception.name.UTF8String);}
}
} // namespace UFRUIRecordV1
