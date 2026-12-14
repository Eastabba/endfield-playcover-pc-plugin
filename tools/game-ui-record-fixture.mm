#include "game-ui-replay-probe.mm"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace UFRUIRecordV1;

@interface UFRUIFixtureTargetV1 : NSObject {
@public MTLViewport seenViewport;MTLScissorRect seenScissor;
    NSInteger seenBaseVertex;NSUInteger seenBaseInstance,seenInstances;
    bool unknownForwarded;
}
- (void)setViewport:(MTLViewport)value;
- (void)setScissorRect:(MTLScissorRect)value;
- (void)drawIndexedPrimitives:(MTLPrimitiveType)type indexCount:(NSUInteger)count indexType:(MTLIndexType)indexType indexBuffer:(id<MTLBuffer>)buffer indexBufferOffset:(NSUInteger)offset instanceCount:(NSUInteger)instances baseVertex:(NSInteger)baseVertex baseInstance:(NSUInteger)baseInstance;
- (void)setCullMode:(MTLCullMode)value;
@end
@implementation UFRUIFixtureTargetV1
- (void)setViewport:(MTLViewport)value {seenViewport=value;}
- (void)setScissorRect:(MTLScissorRect)value {seenScissor=value;}
- (void)drawIndexedPrimitives:(MTLPrimitiveType)type indexCount:(NSUInteger)count indexType:(MTLIndexType)indexType indexBuffer:(id<MTLBuffer>)buffer indexBufferOffset:(NSUInteger)offset instanceCount:(NSUInteger)instances baseVertex:(NSInteger)baseVertex baseInstance:(NSUInteger)baseInstance {
    (void)type;(void)count;(void)indexType;(void)buffer;(void)offset;
    seenInstances=instances;seenBaseVertex=baseVertex;seenBaseInstance=baseInstance;
}
- (void)setCullMode:(MTLCullMode)value {unknownForwarded=value==MTLCullModeBack;}
@end

static void VerifyRequestLifecycle() {
    ufr_ui_stop();const int key=1;
    assert(UIReserveMutation(42));
    assert(!UIArmRequest(&key,@"must-not-arm-mutator",6));
    assert(!UIReserveMutation(43)&&!UIReleaseMutation(41)&&uiMutationOwner.load()==42);
    assert(UIReleaseMutation(42)&&!uiMutationOwner.load());
    assert(UIArmRequest(&key,@"valid-arm",6));
    assert(!UIReserveMutation(43));
    const double deadline=uiDeadline;const uint64_t generation=uiGeneration;
    assert(!UIArmRequest(&key,@"bad/../tag",6));
    assert(!UIArmRequest(&key,@"valid",std::numeric_limits<double>::quiet_NaN()));
    const unichar nulTag[]={'v',0,'x'};
    assert(!UIArmRequest(&key,[NSString stringWithCharacters:nulTag length:3],6));
    assert(uiState.load()==1 && [uiTag isEqual:@"valid-arm"] && uiDeadline==deadline && uiGeneration==generation);
    UIExpire(deadline+1);
    assert(uiState.load()==4 && !uiFrame && !uiEncoder.load() && !uiTag && !uiSpatialKey);
    assert(UIArmRequest(&key,@"abandoned",6));
    __weak id lifetime=nil;
    @autoreleasepool {
        id owned=[NSObject new];lifetime=owned;uiFrame=std::make_unique<Frame>();
        uiFrame->encoder=(id)owned;uiFrame->generation=uiGeneration;uiFrame->tag=uiTag;
        uiEncoder.store((uintptr_t)(__bridge void*)owned);uiState.store(2);
    }
    assert(lifetime);const uint64_t oldGeneration=uiGeneration;
    assert(!UIArmRequest(&key,@"must-not-rearm-recording",6));
    assert([uiTag isEqual:@"abandoned"] && uiGeneration==oldGeneration);
    UIExpire(uiDeadline+1);
    assert(!lifetime && !uiFrame && !uiEncoder.load() && uiState.load()==4);
    assert(UIArmRequest(&key,@"fresh-after-timeout",6));
    UIWriteComplete(oldGeneration,true);
    assert(uiState.load()==1 && [uiTag isEqual:@"fresh-after-timeout"]);
    ufr_ui_stop();
    puts("PASS: rejected rearm/NUL/NaN preserve request; armed/recording timeout releases ownership; stale writer cannot overwrite new request");
}

static void VerifyPersistedPayloads(id<MTLBuffer> buffer) {
    ufr_ui_stop();uiFrame=std::make_unique<Frame>();
    id fake=[NSObject new];uiFrame->encoder=(id)fake;uiFrame->generation=uiGeneration;
    uiFrame->tag=@"fixturePayload";uiFrame->record=[NSMutableDictionary dictionary];
    uiEncoder.store((uintptr_t)(__bridge void*)fake);uiState.store(2);
    uintptr_t buffers[2]{(uintptr_t)(__bridge void*)buffer,0};NSUInteger offsets[2]{32,64};
    uint64_t words[8]{(uintptr_t)buffers,(uintptr_t)offsets,0,2};
    ufr_ui_capture(fake,(unsigned)Kind::VertexBuffers,words);offsets[0]=999;buffers[0]=0;
    uint8_t payload[5]{0,1,2,254,255};words[0]=(uintptr_t)payload;words[1]=5;words[2]=3;
    ufr_ui_capture(fake,(unsigned)Kind::FragmentBytes,words);memset(payload,17,sizeof(payload));
    ufr_ui_ended(fake);
    NSString* path=UIRecordPath(@"fixturePayload",uiGeneration);
    NSDictionary* report=[NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:path] options:0 error:nullptr];
    assert(report && uiState.load()==3);
    NSArray* commands=report[@"commands"];
    assert(([commands[0][@"offsets"] isEqual:@[@32,@64]]));
    NSData* saved=[[NSData alloc] initWithBase64EncodedString:commands[1][@"payloadBase64"] options:0];
    const uint8_t expected[]{0,1,2,254,255};assert(saved.length==5&&!memcmp(saved.bytes,expected,5));
    assert([report[@"typedPayloadsComplete"] boolValue]);
    [[NSFileManager defaultManager] removeItemAtPath:path error:nullptr];ufr_ui_stop();
    puts("PASS: finalized JSON retains numeric buffer offsets and exact inline payload after original arrays mutate");
}

static unsigned fixtureMetadataCalls=0;
static NSDictionary* FixturePipelineMetadata(id pipeline) {
    ++fixtureMetadataCalls;
    return objc_getAssociatedObject(pipeline,&fixtureMetadataCalls);
}
static void VerifyPipelineProvenance() {
    ufr_ui_stop();uiFrame=std::make_unique<Frame>();
    id fake=[NSObject new],pipeline=[NSObject new],unknown=[NSObject new];
    NSDictionary* identity=@{@"vertexSource":@{@"sha256":@"fixture-source"},@"cpuFactorySnapshot":@YES};
    objc_setAssociatedObject(pipeline,&fixtureMetadataCalls,identity,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    uiFrame->encoder=(id)fake;uiFrame->generation=uiGeneration;uiFrame->tag=@"fixtureProvenance";
    uiFrame->record=[NSMutableDictionary dictionary];uiEncoder.store((uintptr_t)(__bridge void*)fake);uiState.store(2);
    fixtureMetadataCalls=0;uiPipelineMetadata=FixturePipelineMetadata;
    uint64_t words[8]{(uintptr_t)(__bridge void*)pipeline};
    ufr_ui_capture(fake,(unsigned)Kind::Pipeline,words);
    ufr_ui_capture(fake,(unsigned)Kind::Pipeline,words);
    words[0]=(uintptr_t)(__bridge void*)unknown;ufr_ui_capture(fake,(unsigned)Kind::Pipeline,words);
    assert(fixtureMetadataCalls==2 && uiFrame->pipelines.count==2);
    NSMethodSignature* signature=[NSMethodSignature signatureWithObjCTypes:"Q@:"];
    UIUnknown(fake,@"fixtureUnknownQuery",uiGeneration,signature);
    ufr_ui_ended(fake);
    NSString* path=UIRecordPath(@"fixtureProvenance",uiGeneration);
    NSDictionary* report=[NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:path] options:0 error:nullptr];
    assert([report[@"pipelines"][UIPointer(pipeline)] isEqual:identity]);
    assert([report[@"pipelines"][UIPointer(unknown)][@"status"] isEqual:@"UNKNOWN"]);
    assert([report[@"unsupportedSelectors"][0][@"selector"] isEqual:@"fixtureUnknownQuery"]);
    assert([report[@"unsupportedSelectors"][0][@"returnType"] isEqual:@"Q"]);
    assert([report[@"unsupportedSelectors"][0][@"arguments"] unsignedIntValue]==2);
    assert(![report[@"typedPayloadsComplete"] boolValue]);
    assert(![report[@"gpuWorkAdded"] boolValue]&&![report[@"replayed"] boolValue]);
    [[NSFileManager defaultManager] removeItemAtPath:path error:nullptr];
    uiPipelineMetadata=nullptr;ufr_ui_stop();
    puts("PASS: cached pipeline provenance persisted once per object; missing identity explicit; unsupported typed query still rejects replay");
}

static void VerifyStalePublication() {
    ufr_ui_stop();const int key=1;
    assert(UIArmRequest(&key,@"fixtureSameTag",6));
    const uint64_t oldGeneration=uiGeneration;
    auto old=std::make_unique<Frame>();old->tag=uiTag;old->generation=oldGeneration;
    old->record=[NSMutableDictionary dictionary];old->ended=true;
    uiState.store(2);UIExpire(uiDeadline+1);
    assert(UIArmRequest(&key,@"fixtureSameTag",6));
    const uint64_t newGeneration=uiGeneration;
    auto fresh=std::make_unique<Frame>();fresh->tag=uiTag;fresh->generation=newGeneration;
    fresh->record=[NSMutableDictionary dictionary];fresh->ended=true;
    uiState.store(2);UIWrite(std::move(fresh));assert(uiState.load()==3);
    UIWrite(std::move(old));assert(uiState.load()==3);
    NSString* newPath=UIRecordPath(@"fixtureSameTag",newGeneration);
    NSString* oldPath=UIRecordPath(@"fixtureSameTag",oldGeneration);
    assert(![newPath isEqual:oldPath]);
    NSDictionary* report=[NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:newPath] options:0 error:nullptr];
    assert([report[@"generation"] unsignedLongLongValue]==newGeneration);
    [[NSFileManager defaultManager] removeItemAtPath:newPath error:nullptr];
    [[NSFileManager defaultManager] removeItemAtPath:oldPath error:nullptr];ufr_ui_stop();
    puts("PASS: delayed writer and fresh same-tag generation publish to distinct files; fresh JSON and state preserved");
}

static void VerifyInvocation(id<MTLBuffer> buffer) {
    UFRUIFixtureTargetV1* target=[UFRUIFixtureTargetV1 new];
    uiFrame=std::make_unique<Frame>();uiFrame->encoder=(id)target;uiFrame->generation=uiGeneration;
    uiEncoder.store((uintptr_t)(__bridge void*)target);uiState.store(2);
    id<MTLRenderCommandEncoder> proxy=UIWrap((id)target);
    MTLViewport v{2,3,400,300,.1,.9};[proxy setViewport:v];
    assert(target->seenViewport.width==400 && uiFrame->events.back().viewport.znear==.1);
    MTLScissorRect s{4,5,200,100};[proxy setScissorRect:s];
    assert(target->seenScissor.height==100 && uiFrame->events.back().scissor.x==4);
    [proxy drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:6 indexType:MTLIndexTypeUInt16 indexBuffer:buffer indexBufferOffset:0 instanceCount:3 baseVertex:-7 baseInstance:9];
    assert(target->seenInstances==3 && target->seenBaseVertex==-7 && target->seenBaseInstance==9);
    assert((int64_t)uiFrame->events.back().values[6]==-7 && uiFrame->events.back().values[7]==9);
    assert(!uiFrame->failure);
    [proxy setCullMode:MTLCullModeBack];
    assert(target->unknownForwarded && [uiFrame->failure hasPrefix:@"unsupported-selector:"]);
    ufr_ui_stop();
    uiFrame=std::make_unique<Frame>();uiFrame->encoder=(id)target;uiFrame->generation=uiGeneration;
    uiEncoder.store((uintptr_t)(__bridge void*)target);uiState.store(2);
    [proxy setViewport:MTLViewport{0,0,77,88,0,1}];
    assert(target->seenViewport.width==77 && uiFrame->events.empty() && !uiFrame->failure);
    id<MTLRenderCommandEncoder> fresh=UIWrap((id)target);
    [fresh setViewport:MTLViewport{0,0,55,66,0,1}];
    assert(target->seenViewport.width==55 && uiFrame->events.size()==1);
    ufr_ui_stop();
}

static void VerifyGPUForwarding(id<MTLDevice> device) {
    NSString* shader=@"#include <metal_stdlib>\nusing namespace metal;\n"
        "struct V {packed_float2 p; packed_float4 c;}; struct O {float4 p [[position]]; float4 c;};\n"
        "vertex O vertexMain(uint i [[vertex_id]],const device V* v [[buffer(0)]]) {return {float4(v[i].p,0,1),float4(v[i].c)};}\n"
        "fragment float4 fragmentMain(O in [[stage_in]]) {return in.c;}\n";
    NSError* error=nil;id<MTLLibrary> library=[device newLibraryWithSource:shader options:nil error:&error];assert(library&&!error);
    MTLRenderPipelineDescriptor* pd=[MTLRenderPipelineDescriptor new];
    pd.vertexFunction=[library newFunctionWithName:@"vertexMain"];pd.fragmentFunction=[library newFunctionWithName:@"fragmentMain"];
    auto* color=pd.colorAttachments[0];color.pixelFormat=MTLPixelFormatBGRA8Unorm;color.blendingEnabled=YES;
    color.sourceRGBBlendFactor=MTLBlendFactorSourceAlpha;color.destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
    color.sourceAlphaBlendFactor=MTLBlendFactorOne;color.destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
    id<MTLRenderPipelineState> pipeline=[device newRenderPipelineStateWithDescriptor:pd error:&error];assert(pipeline&&!error);
    struct Vertex {float x,y,r,g,b,a;};
    Vertex vertices[]={{-1,-1,.1,.3,.8,1},{3,-1,.1,.3,.8,1},{-1,3,.1,.3,.8,1},
        {-.5,-.5,1,.2,.1,.45},{.5,-.5,1,.2,.1,.45},{-.5,.5,1,.2,.1,.45},{.5,.5,1,.2,.1,.45}};
    uint16_t indices[]={0,1,2,2,1,3};
    id<MTLBuffer> vb=[device newBufferWithBytes:vertices length:sizeof(vertices) options:MTLResourceStorageModeShared];
    id<MTLBuffer> ib=[device newBufferWithBytes:indices length:sizeof(indices) options:MTLResourceStorageModeShared];
    auto* td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:16 height:16 mipmapped:NO];
    td.usage=MTLTextureUsageRenderTarget;td.storageMode=MTLStorageModeShared;
    id<MTLTexture> direct=[device newTextureWithDescriptor:td],forwarded=[device newTextureWithDescriptor:td];assert(direct&&forwarded);
    id<MTLCommandQueue> queue=[device newCommandQueue];id<MTLCommandBuffer> cb=[queue commandBuffer];assert(cb);
    for(unsigned pass=0;pass<2;pass++) {
        MTLRenderPassDescriptor* d=[MTLRenderPassDescriptor renderPassDescriptor];
        d.colorAttachments[0].texture=pass?forwarded:direct;d.colorAttachments[0].loadAction=MTLLoadActionClear;
        d.colorAttachments[0].storeAction=MTLStoreActionStore;d.colorAttachments[0].clearColor=MTLClearColorMake(0,0,0,1);
        id<MTLRenderCommandEncoder> actual=[cb renderCommandEncoderWithDescriptor:d],encoder=actual;
        if(pass) {
            uiFrame=std::make_unique<Frame>();uiFrame->cb=cb;uiFrame->encoder=actual;uiFrame->descriptor=[d copy];
            uiFrame->record=[@{@"schema":@"ufr.ui-record.fixture.v1",@"ownFixture":@YES} mutableCopy];
            uiTag=@"fixtureGPU";uiFrame->tag=uiTag;uiFrame->generation=uiGeneration;
            uiEncoder.store((uintptr_t)(__bridge void*)actual);uiState.store(2);encoder=UIWrap(actual);
        }
        [encoder setViewport:MTLViewport{0,0,16,16,0,1}];[encoder setScissorRect:MTLScissorRect{0,0,16,16}];
        [encoder setRenderPipelineState:pipeline];
        id<MTLBuffer> __unsafe_unretained buffers[]={vb};NSUInteger offsets[]={0};
        [encoder setVertexBuffers:buffers offsets:offsets withRange:NSMakeRange(0,1)];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder setVertexBuffer:vb offset:3*sizeof(Vertex) atIndex:0];
        [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:6 indexType:MTLIndexTypeUInt16 indexBuffer:ib indexBufferOffset:0 instanceCount:1 baseVertex:0 baseInstance:2];
        [encoder endEncoding];
    }
    [cb commit];[cb waitUntilCompleted];assert(cb.status==MTLCommandBufferStatusCompleted&&!cb.error);
    uint8_t a[16*16*4]{},b[16*16*4]{};[direct getBytes:a bytesPerRow:64 fromRegion:MTLRegionMake2D(0,0,16,16) mipmapLevel:0];
    [forwarded getBytes:b bytesPerRow:64 fromRegion:MTLRegionMake2D(0,0,16,16) mipmapLevel:0];
    assert(!memcmp(a,b,sizeof(a)) && uiState.load()==3);
    NSString* path=UIRecordPath(@"fixtureGPU",uiGeneration);
    NSData* bytes=[NSData dataWithContentsOfFile:path];NSDictionary* report=bytes?[NSJSONSerialization JSONObjectWithData:bytes options:0 error:nullptr]:nil;
    assert(report && report[@"failure"]==[NSNull null] && [report[@"ended"] boolValue]);
    assert([report[@"commands"] count]==8);
    [[NSFileManager defaultManager] removeItemAtPath:path error:nullptr];ufr_ui_stop();
    puts("PASS: original-vs-NSProxy owned Metal GPU composite byte-identical (1024 bytes), Completed/error-null; 8 complete recorded commands");
}

int main(int argc,char**) { @autoreleasepool {
    VerifyRequestLifecycle();
    VerifyStalePublication();
    VerifyPipelineProvenance();
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();assert(device);
    id<MTLBuffer> buffer=[device newBufferWithLength:4096 options:MTLResourceStorageModeShared];assert(buffer);
    VerifyPersistedPayloads(buffer);
    if(argc>1)return 0;
    auto* d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:16 height:16 mipmapped:NO];
    d.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;
    id<MTLTexture> texture=[device newTextureWithDescriptor:d];assert(texture);
    NSDictionary* meta=UITexture(texture);
    assert([meta[@"width"] unsignedIntValue]==16 && ![meta[@"framebufferOnly"] boolValue]);
    // No encoder/GPU work is needed to exercise transport and immediate copying.
    id fake=[NSObject new];uiFrame=std::make_unique<Frame>();uiFrame->encoder=(id)fake;uiFrame->generation=uiGeneration;
    uiEncoder.store((uintptr_t)(__bridge void*)fake);uiState.store(2);
    uint64_t words[8]{};MTLViewport viewport{1,2,16,17,0,1};words[0]=(uintptr_t)&viewport;
    ufr_ui_capture(fake,(unsigned)Kind::Viewport,words);viewport.width=99;
    assert(uiFrame->events.back().viewport.width==16);
    MTLScissorRect scissor{3,4,5,6};words[0]=(uintptr_t)&scissor;
    ufr_ui_capture(fake,(unsigned)Kind::Scissor,words);scissor.width=99;
    assert(uiFrame->events.back().scissor.width==5);
    uintptr_t buffers[2]{(uintptr_t)(__bridge void*)buffer,0};NSUInteger offsets[2]{32,64};
    words[0]=(uintptr_t)buffers;words[1]=(uintptr_t)offsets;words[2]=0;words[3]=2;
    ufr_ui_capture(fake,(unsigned)Kind::VertexBuffers,words);buffers[0]=0;offsets[0]=99;
    const Event& copied=uiFrame->events.back();assert(copied.objects[0]==buffer);
    assert(((const NSUInteger*)copied.bytes.bytes)[0]==32);
    uint64_t draw[8]{3,6,0,(uintptr_t)(__bridge void*)buffer,0,4,(uint64_t)(int64_t)-7,9};
    ufr_ui_capture(fake,(unsigned)Kind::DrawIndexedExtended,draw);draw[6]=0;draw[7]=0;
    assert((int64_t)uiFrame->events.back().values[6]==-7);
    assert(uiFrame->events.back().values[7]==9 && !uiFrame->failure);
    words[0]=(uintptr_t)buffers;words[1]=(uintptr_t)offsets;words[2]=UINT64_MAX;words[3]=2;
    ufr_ui_capture(fake,(unsigned)Kind::VertexBuffers,words);
    assert([uiFrame->failure isEqualToString:@"binding-array-bounds"]);
    uiFrame->failure=nil;ufr_ui_capture(fake,0,words);
    assert([uiFrame->failure isEqualToString:@"unsupported-command"]);
    ufr_ui_stop();assert(!uiFrame && !uiEncoder.load());
    VerifyInvocation(buffer);
    VerifyGPUForwarding(device);
    puts("PASS: SDK framebuffer getter, viewport/scissor/arrays copied immediately, full signed extended draw, unsupported/bounds rejection");
} }
