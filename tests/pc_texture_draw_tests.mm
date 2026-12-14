#import "../UFRPCTextureDraw.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>
using namespace UFRPCTextureDrawV1;

static void Check(bool ok,const char* message) {
    if(!ok){fprintf(stderr,"FAIL %s\n",message);std::exit(1);}
}
static uint64_t Count(const std::shared_ptr<Record>& record,NSString* key) {
    NSNumber* value=Snapshot(record)[key];Check(value!=nil,key.UTF8String);
    return value.unsignedLongLongValue;
}
static void Finish(id<MTLCommandBuffer> cb) {
    dispatch_semaphore_t sem=dispatch_semaphore_create(0);
    [cb addCompletedHandler:^(id<MTLCommandBuffer>){dispatch_semaphore_signal(sem);}];
    [cb commit];
    Check(dispatch_semaphore_wait(sem,dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC))==0,"GPU completion timeout");
    [cb waitUntilCompleted];Check(cb.status==MTLCommandBufferStatusCompleted,"real command buffer completed");
}
struct Fixture {
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();
    id<MTLCommandQueue> queue;
    id<MTLRenderPipelineState> pipeline;
    id<MTLTexture> input,other,output;
    Fixture() {
        Check(device!=nil,"Metal device");queue=[device newCommandQueue];
        NSError* error=nil;
        NSString* source=@"#include <metal_stdlib>\nusing namespace metal;\n"
            "vertex float4 vertex_main(uint v [[vertex_id]]) {\n"
            "const float2 p[3]={float2(-1,-1),float2(3,-1),float2(-1,3)};return float4(p[v],0,1);}\n"
            "fragment float4 fragment_main(float4 p [[position]],texture2d<float> t [[texture(0)]]) {\n"
            "constexpr sampler s(coord::normalized,filter::nearest,address::clamp_to_edge);return t.sample(s,p.xy/float2(2));}\n";
        id<MTLLibrary> library=[device newLibraryWithSource:source options:nil error:&error];
        if(!library)fprintf(stderr,"%s\n",error.localizedDescription.UTF8String);
        Check(library!=nil,"compile actual texture sampling shader");
        MTLRenderPipelineDescriptor* p=[MTLRenderPipelineDescriptor new];
        p.vertexFunction=[library newFunctionWithName:@"vertex_main"];
        p.fragmentFunction=[library newFunctionWithName:@"fragment_main"];
        p.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA8Unorm;
        pipeline=[device newRenderPipelineStateWithDescriptor:p error:&error];Check(pipeline!=nil,"render pipeline");
        auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:2 height:2 mipmapped:NO];
        d.storageMode=MTLStorageModeShared;d.usage=MTLTextureUsageShaderRead;
        input=[device newTextureWithDescriptor:d];other=[device newTextureWithDescriptor:d];
        const uint8_t pixels[16]={255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255};
        [input replaceRegion:MTLRegionMake2D(0,0,2,2) mipmapLevel:0 withBytes:pixels bytesPerRow:8];
        const uint8_t otherPixels[16]={0,0,0,255,0,0,0,255,0,0,0,255,0,0,0,255};
        [other replaceRegion:MTLRegionMake2D(0,0,2,2) mipmapLevel:0 withBytes:otherPixels bytesPerRow:8];
        d.usage=MTLTextureUsageRenderTarget;output=[device newTextureWithDescriptor:d];
        Check(input&&other&&output,"real Metal textures");
    }
    id<MTLRenderCommandEncoder> BeginPass(id<MTLCommandBuffer> cb) {
        auto pass=[MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture=output;
        pass.colorAttachments[0].loadAction=MTLLoadActionClear;
        pass.colorAttachments[0].storeAction=MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc=[cb renderCommandEncoderWithDescriptor:pass];
        Check(enc!=nil,"render encoder");[enc setRenderPipelineState:pipeline];
        Begin(cb,enc,pass);return enc;
    }
    void Bind(id<MTLRenderCommandEncoder> enc,id<MTLTexture> texture,NSUInteger slot=0) {
        [enc setFragmentTexture:texture atIndex:slot];Fragment(enc,texture,slot);
    }
    void DrawVertices(id<MTLRenderCommandEncoder> enc,NSUInteger vertices=3) {
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:vertices];Draw(enc,vertices!=0);
    }
    void EndPass(id<MTLRenderCommandEncoder> enc) {[enc endEncoding];End(enc);}
};

int main(){@autoreleasepool{
    Fixture f;
    // Regression: encoding a binding or ending a pass must never count as GPU completion.
    auto r=Register(f.input,@"sample-pattern");Check(r!=nullptr,"Register returns record");
    Check(!Register(nil,@"nil"),"nil registration rejected");
    id<MTLCommandBuffer> cb=[f.queue commandBuffer];
    id<MTLRenderCommandEncoder> enc=f.BeginPass(cb);
    f.Bind(enc,f.input);f.Bind(enc,f.input,1);f.DrawVertices(enc);f.EndPass(enc);
    Check(Count(r,@"boundDraws")==1,"two slots count once per real draw");
    Check(Count(r,@"submittedDraws")==0&&Count(r,@"completedDraws")==0,"uncommitted draw has no submission or completion");
    Check(cb.status==MTLCommandBufferStatusNotEnqueued,"observer never commits");
    Commit(cb);Commit(cb);
    Check(Count(r,@"submittedDraws")==1&&Count(r,@"submittedCommandBuffers")==1,"submission is idempotent");
    Check(Count(r,@"completedDraws")==0,"Commit observation alone is not GPU completion");
    Finish(cb);
    Check(Count(r,@"completedDraws")==1&&Count(r,@"completedCommandBuffers")==1,"GPU completion counts once");
    uint8_t actual[16]={};[f.output getBytes:actual bytesPerRow:8 fromRegion:MTLRegionMake2D(0,0,2,2) mipmapLevel:0];
    const uint8_t expected[16]={255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255};
    Check(std::memcmp(actual,expected,16)==0,"standalone GPU render sampled exact 2x2 RGBA pattern");
    NSDictionary* snapshot=Snapshot(r);NSArray* colors=snapshot[@"colorAttachments"];
    Check(colors.count==1&&[colors[0][@"width"] unsignedIntegerValue]==2&&
        [colors[0][@"height"] unsignedIntegerValue]==2&&
        [colors[0][@"pixelFormat"] unsignedIntegerValue]==MTLPixelFormatRGBA8Unorm,"actual color attachment dimensions and format");
    Check([snapshot[@"name"] isEqual:@"sample-pattern"]&&[snapshot[@"nativeId"] length]>0,"record identity and name");
    Check([snapshot[@"lastCommandBufferStatus"] unsignedIntegerValue]==4,"completed only on status 4");
    Check([snapshot[@"gpuEndTime"] doubleValue]>=[snapshot[@"gpuStartTime"] doubleValue],"GPU timestamp interval");
    Check([snapshot[@"interpretation"] containsString:@"bound-texture draw completion"]&&
          ![snapshot[@"shaderSamplingVerified"] boolValue]&&![snapshot[@"renderedImprovementVerified"] boolValue],"observer makes no shader or quality claim");
    fprintf(stdout,"PASS standalone sample texture -> 2x2 RGBA GPU readback and completed observer draw\n");

    // Regression: stale single and bulk slot bindings create false positives.
    cb=[f.queue commandBuffer];enc=f.BeginPass(cb);
    f.Bind(enc,f.input);f.DrawVertices(enc,0);f.Bind(enc,f.other);f.DrawVertices(enc);
    f.Bind(enc,f.input,1);f.Bind(enc,nil,1);f.DrawVertices(enc);
    id<MTLTexture> __unsafe_unretained textures[2]={f.input,f.input};
    [enc setFragmentTextures:textures withRange:NSMakeRange(0,2)];Fragments(enc,textures,NSMakeRange(0,2));
    f.DrawVertices(enc);textures[0]=f.other;textures[1]=nil;
    [enc setFragmentTextures:textures withRange:NSMakeRange(0,2)];Fragments(enc,textures,NSMakeRange(0,2));
    f.DrawVertices(enc);f.EndPass(enc);Commit(cb);Finish(cb);
    Check(Count(r,@"completedDraws")==2,"replacement, nil clear, bulk overwrite, and empty draw excluded");
    Check(Count(r,@"completedCommandBuffers")==2,"one record per participating command buffer");
    fprintf(stdout,"PASS single/bulk slot overwrites, nil clear, zero draw, duplicate slots\n");

    // Regression: last pass's bindings or a different CB must not leak into this pass.
    cb=[f.queue commandBuffer];enc=f.BeginPass(cb);f.Bind(enc,f.input);f.DrawVertices(enc);f.EndPass(enc);
    enc=f.BeginPass(cb);f.Bind(enc,f.other);f.DrawVertices(enc);f.EndPass(enc);
    id<MTLCommandBuffer> unrelated=[f.queue commandBuffer];enc=f.BeginPass(unrelated);f.Bind(enc,f.other);f.DrawVertices(enc);f.EndPass(enc);
    Commit(unrelated);Finish(unrelated);Check(Count(r,@"completedDraws")==2,"cross-CB isolation");
    Commit(cb);Finish(cb);Check(Count(r,@"completedDraws")==3,"cross-pass isolation");
    fprintf(stdout,"PASS render pass and command buffer isolation\n");

    // Unknown indirect work is observable, but never reported as a proven nonzero draw.
    cb=[f.queue commandBuffer];enc=f.BeginPass(cb);f.Bind(enc,f.input);
    const MTLDrawPrimitivesIndirectArguments args={0,1,0,0};
    id<MTLBuffer> indirect=[f.device newBufferWithBytes:&args length:sizeof(args) options:MTLResourceStorageModeShared];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle indirectBuffer:indirect indirectBufferOffset:0];DrawIndirect(enc);
    f.EndPass(enc);Commit(cb);Finish(cb);
    Check(Count(r,@"completedDraws")==3&&Count(r,@"completedIndirectDraws")==1,"indirect unknown work is separate");
    fprintf(stdout,"PASS unknown indirect work is separate from proven nonzero draws\n");

    // A real GPU wait keeps completion pending. Unregister must keep in-flight data safe.
    id<MTLSharedEvent> gate=[f.device newSharedEvent];Check(gate!=nil,"GPU wait gate");
    cb=[f.queue commandBuffer];[cb encodeWaitForEvent:gate value:1];
    enc=f.BeginPass(cb);f.Bind(enc,f.input);f.DrawVertices(enc);f.EndPass(enc);Commit(cb);
    dispatch_semaphore_t done=dispatch_semaphore_create(0);
    [cb addCompletedHandler:^(id<MTLCommandBuffer>){dispatch_semaphore_signal(done);}];[cb commit];
    Check(Count(r,@"completedDraws")==3,"GPU pending draw not complete");
    Unregister(r);gate.signaledValue=1;
    Check(dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC))==0,"in-flight completion after unregister");
    [cb waitUntilCompleted];Check(Count(r,@"completedDraws")==4,"in-flight record remains valid after unregister");
    Check(![Snapshot(r)[@"registered"] boolValue],"unregistered snapshot remains available");
    cb=[f.queue commandBuffer];enc=f.BeginPass(cb);f.Bind(enc,f.input);f.DrawVertices(enc);f.EndPass(enc);Commit(cb);Finish(cb);
    Check(Count(r,@"submittedDraws")==4&&Count(r,@"completedDraws")==4,"unregister stops future observation");
    fprintf(stdout,"PASS GPU pending status, unregister and in-flight lifetime\n");

    // Abandoning a never committed CB must not retain the record through a block cycle.
    std::weak_ptr<Record> weak;
    @autoreleasepool {
        auto temporary=Register(f.input,@"abandoned");weak=temporary;
        id<MTLCommandBuffer> abandoned=[f.queue commandBuffer];auto e=f.BeginPass(abandoned);
        f.Bind(e,f.input);f.DrawVertices(e);f.EndPass(e);Commit(abandoned);
        Unregister(temporary);temporary.reset();e=nil;abandoned=nil;
    }
    Check(weak.expired(),"abandoned CB releases in-flight state");
    fprintf(stdout,"PASS never committed command buffer releases captured records\n");

    // Registry readers race with unregister; snapshots race with completion.
    auto concurrent=Register(f.input,@"concurrent");
    std::thread writer([&]{@autoreleasepool{for(int i=0;i<200;++i){auto t=Register(f.other,@"churn");Unregister(t);}}});
    for(int i=0;i<20;++i){
        @autoreleasepool {
            auto b=[f.queue commandBuffer];auto e=f.BeginPass(b);f.Bind(e,f.input);f.DrawVertices(e);f.EndPass(e);Commit(b);
            std::thread reader([&]{@autoreleasepool{for(int j=0;j<100;++j)Check(Snapshot(concurrent)!=nil,"concurrent snapshot");}});
            Finish(b);reader.join();
        }
    }
    writer.join();Check(Count(concurrent,@"completedDraws")==20,"concurrent registry changes preserve tracked draws");
    Unregister(concurrent);Unregister(concurrent);Unregister({});
    fprintf(stdout,"PASS concurrent registry changes, completion, and snapshots\n");
    // Unregister can happen after a binding while this pass is still open.
    // Earlier encoded work stays observable; later draws must not be counted.
    auto removed=Register(f.input,@"unregister-mid-pass");
    auto keepActive=Register(f.other,@"other-active-record");
    cb=[f.queue commandBuffer];enc=f.BeginPass(cb);f.Bind(enc,f.input);f.DrawVertices(enc);
    Unregister(removed);f.DrawVertices(enc);f.EndPass(enc);Commit(cb);Finish(cb);
    Check(Count(removed,@"completedDraws")==1,"unregister stops later work in an existing encoder");
    Unregister(keepActive);
    fprintf(stdout,"PASS unregister during existing pass excludes subsequent draws\n");
    // Unity may bind a texture view of the same native allocation. The parent
    // and view have different ObjC identities but the GPU samples the view.
    auto viewRecord=Register(f.input,@"texture-view-parent");
    id<MTLTexture> view=[f.input newTextureViewWithPixelFormat:f.input.pixelFormat];
    Check(view&&view!=f.input&&view.parentTexture==f.input,"real Metal texture view identity");
    cb=[f.queue commandBuffer];enc=f.BeginPass(cb);f.Bind(enc,view);f.DrawVertices(enc);f.EndPass(enc);Commit(cb);Finish(cb);
    Check(Count(viewRecord,@"completedDraws")==1,"texture view of registered parent counts completed draw");
    Unregister(viewRecord);Check(!HasRegistrations(),"unregister removes the last parent/view registration");
    fprintf(stdout,"Scope: bound-texture draw completion does not prove shader sampling or visual improvement; only this standalone fixture proves sampling.\n");
    return 0;
}}
