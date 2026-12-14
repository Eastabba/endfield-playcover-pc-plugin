#import "../UFRShaderCache.hpp"
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include <sys/stat.h>
#import <TargetConditionals.h>

using namespace UFRShaderCacheV1;
static std::atomic<unsigned> scopeEnters{0},scopeLeaves{0},scopeErrors{0};
static thread_local unsigned observerDepth=0;
static void EnterObserver() { if(!internal)++scopeErrors;++observerDepth;++scopeEnters; }
static void LeaveObserver() { if(!internal||!observerDepth)++scopeErrors;else --observerDepth;++scopeLeaves; }
static void Check(bool value,const char* text) { if (!value) { fprintf(stderr,"FAIL %s\n",text); std::exit(1); } }
static uint64_t Number(NSDictionary* status,NSString* key) { return [status[key] unsignedLongLongValue]; }
int main(int argc,const char* argv[]) { @autoreleasepool {
    Check(argc==2,"test temporary directory supplied");
    NSString* directory=@(argv[1]);
    id<MTLDevice> device=MTLCreateSystemDefaultDevice(); Check(device!=nil,"real Metal device");
    NSError* error=nil;
    id<MTLLibrary> library=[device newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;kernel void ufr_cache_kernel(device uint* p [[buffer(0)]],uint i [[thread_position_in_grid]]) {p[i]=i+53;}\n"
        "vertex float4 ufr_cache_vertex(uint i [[vertex_id]]) {const float2 p[3]={float2(-1,-1),float2(3,-1),float2(-1,3)};return float4(p[i],0,1);}\n"
        "fragment float4 ufr_cache_fragment() {return float4(0.25,0.5,0.75,1);}\n"
        "vertex float4 libMTLHud_testVertex(uint i [[vertex_id]]) {return float4(float(i),0,0,1);}\n"
        "fragment float4 libMTLHud_testFragment() {return float4(1);}" options:nil error:&error];
    Check(library!=nil,"real shader library");
    auto descriptor=[MTLComputePipelineDescriptor new];
    descriptor.computeFunction=[library newFunctionWithName:@"ufr_cache_kernel"];
    descriptor.label=@"caller-owned-label";
    Config off; off.directory=[directory stringByAppendingPathComponent:@"disabled"];
    auto disabled=Store::Create(device,off); disabled->Wait();
    auto ignored=disabled->Prepare(descriptor);
    Check(ignored.submitted==descriptor&&!ignored.ticket,"disabled cache is exact passthrough");
    Check(![NSFileManager.defaultManager fileExistsAtPath:off.directory],"disabled cache creates no directory");

    Config guarded;guarded.enabled=true;guarded.directory=[directory stringByAppendingPathComponent:@"default-compute-guard"];
    auto guardedStore=Store::Create(device,guarded);guardedStore->Wait();
    auto guardedCompute=guardedStore->Prepare(descriptor);
    Check(guardedCompute.submitted==descriptor&&!guardedCompute.ticket,"unverified game compute functions bypass archive APIs by default");

    // Exercise the production render branch with the compute guard enabled.
    auto render=[MTLRenderPipelineDescriptor new];
    render.vertexFunction=[library newFunctionWithName:@"ufr_cache_vertex"];
    render.fragmentFunction=[library newFunctionWithName:@"ufr_cache_fragment"];
    render.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA8Unorm;
    render.vertexDescriptor=[MTLVertexDescriptor vertexDescriptor];
    render.vertexDescriptor.layouts[0].stride=16;
    MTLRenderPipelineDescriptor* diagnosticDescriptor=[render copy];
    diagnosticDescriptor.vertexFunction=[library newFunctionWithName:@"libMTLHud_testVertex"];
    diagnosticDescriptor.fragmentFunction=[library newFunctionWithName:@"libMTLHud_testFragment"];
    diagnosticDescriptor.label=@"libMTLHUD:pipelineState";
    auto diagnostic=guardedStore->Prepare(diagnosticDescriptor);
    Check(diagnostic.submitted==diagnosticDescriptor&&!diagnostic.ticket,"system Metal HUD is outside game shader archive ownership");
    auto diagnosticPSO=[device newRenderPipelineStateWithDescriptor:diagnostic.submitted error:&error];
    Check(diagnosticPSO!=nil,"excluded diagnostic pipeline still compiles normally");
    guardedStore->Complete(diagnostic,diagnosticPSO);guardedStore->Wait();
    diagnosticDescriptor.label=@"";
    auto unlabeledDiagnostic=guardedStore->Prepare(diagnosticDescriptor);
    Check(unlabeledDiagnostic.submitted==diagnosticDescriptor&&!unlabeledDiagnostic.ticket,"unlabeled Metal HUD function pair is also excluded");
    auto renderRequest=guardedStore->Prepare(render);
    Check(renderRequest.ticket!=nullptr,"default policy records actual render pipeline");
    auto renderPSO=[device newRenderPipelineStateWithDescriptor:renderRequest.submitted error:&error];
    Check(renderPSO!=nil,"real render pipeline");
    render.vertexDescriptor.layouts[0].stride=32;
    Check([(MTLRenderPipelineDescriptor*)renderRequest.ticket->descriptor vertexDescriptor].layouts[0].stride==16,"queued render descriptor snapshots nested layout state after original factory");
    guardedStore->Complete(renderRequest,renderPSO);guardedStore->Wait();
    Check(Number(guardedStore->Status(),@"archiveAddsSucceeded")==1&&Number(guardedStore->Status(),@"writesSucceeded")==1,"render archive is actually generated and persisted");
    NSArray* renderRecords=guardedStore->Status()[@"recentRecords"];
    Check(renderRecords.count==1,"archive recording retains bounded descriptor evidence");
    Check([renderRecords[0][@"vertexName"] isEqual:@"ufr_cache_vertex"]&&
        [renderRecords[0][@"fragmentName"] isEqual:@"ufr_cache_fragment"],"recording evidence identifies the actual render stages");
    guardedStore.reset();
    guarded.recordEnabled=false;
    render.vertexDescriptor.layouts[0].stride=16;
    auto renderReader=Store::Create(device,guarded);renderReader->Wait();
    auto cachedRender=renderReader->Prepare(render);
    Check(cachedRender.submitted!=render&&!cachedRender.ticket,"render-only cache loads without new recording");
    renderPSO=[device newRenderPipelineStateWithDescriptor:cachedRender.submitted error:&error];
    Check(renderPSO!=nil,"render cache keeps the original fallback behavior");
    auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:2 height:2 mipmapped:NO];
    td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageRenderTarget;
    auto color=[device newTextureWithDescriptor:td];auto renderQueue=[device newCommandQueue];auto renderCB=[renderQueue commandBuffer];
    auto pass=[MTLRenderPassDescriptor renderPassDescriptor];pass.colorAttachments[0].texture=color;
    pass.colorAttachments[0].loadAction=MTLLoadActionClear;pass.colorAttachments[0].storeAction=MTLStoreActionStore;
    auto re=[renderCB renderCommandEncoderWithDescriptor:pass];[re setRenderPipelineState:renderPSO];
    [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[re endEncoding];
    [renderCB commit];[renderCB waitUntilCompleted];Check(renderCB.status==MTLCommandBufferStatusCompleted,"cached render GPU completion");
    uint8_t pixels[16]={};[color getBytes:pixels bytesPerRow:8 fromRegion:MTLRegionMake2D(0,0,2,2) mipmapLevel:0];
    for(size_t i=0;i<16;++i)Check(std::abs((int)pixels[i]-(int)(i%4==0?64:i%4==1?128:i%4==2?191:255))<=1,"cached render pixel equality");

    Config config; config.enabled=true; config.directory=[directory stringByAppendingPathComponent:@"cache"];
    config.allowCompute=true; // explicitly qualified, source-owned fixture
    config.enterObserverScope=EnterObserver;config.leaveObserverScope=LeaveObserver;
    config.verifyLoaded=true; config.maxPending=2; config.maxRecords=16;
    auto first=Store::Create(device,config); first->Wait();
    auto failed=first->Prepare(descriptor); first->Complete(failed,nil); first->Wait();
    Check(Number(first->Status(),@"failedFactoriesSkipped")==1,"failed factory does not populate archive");
    auto prepared=first->Prepare(descriptor);
    Check(prepared.submitted==descriptor,"new archive preserves caller descriptor identity");
    id<MTLComputePipelineState> pipeline=[device newComputePipelineStateWithDescriptor:prepared.submitted options:0 reflection:nil error:&error];
    Check(pipeline!=nil,"original pipeline succeeds");
    first->Complete(prepared,pipeline); first->Complete(prepared,pipeline); first->Wait();
    NSDictionary* recorded=first->Status();
    Check(Number(recorded,@"archiveAddsSucceeded")==1,"completion is consumed once");
    Check(Number(recorded,@"writesSucceeded")==1,"archive actually persisted");
    Check(Number(recorded,@"archiveBytes")>0,"persisted archive has bytes");
    Check(descriptor.binaryArchives.count==0&&[descriptor.label isEqual:@"caller-owned-label"],"record leaves original descriptor unchanged");

    auto reader=Store::Create(device,config);reader->Wait();
    Check(![reader->Status()[@"writable"] boolValue],"concurrent cache store cannot take the writer lock");
    Check([reader->Status()[@"loadedArchive"] boolValue],"concurrent store can still load the published archive");
    reader.reset(); first.reset();

    auto second=Store::Create(device,config); second->Wait();
    Check([second->Status()[@"loadedArchive"] boolValue],"new store reloads actual disk archive");
    auto cached=second->Prepare(descriptor);
    Check(cached.submitted!=descriptor,"loaded archive attaches to a descriptor copy");
    Check([(MTLComputePipelineDescriptor*)cached.submitted binaryArchives].count==1,"copy contains local archive");
    Check(descriptor.binaryArchives.count==0,"caller archive list is not mutated");
    auto otherArchive=[device newBinaryArchiveWithDescriptor:[MTLBinaryArchiveDescriptor new] error:&error];
    Check(otherArchive!=nil,"independent caller archive");
    MTLComputePipelineDescriptor* callerDescriptor=[descriptor copy];callerDescriptor.binaryArchives=@[otherArchive];
    auto noCallback=second->Prepare(callerDescriptor,false);
    Check(!noCallback.ticket,"nil completion does not queue unverifiable cache recording");
    auto archives=[(MTLComputePipelineDescriptor*)noCallback.submitted binaryArchives];
    Check(archives.count==2&&archives[0]==otherArchive,"caller archive order is preserved");
    Check(callerDescriptor.binaryArchives.count==1,"caller archive list is unchanged");
    Config readOnly=config;readOnly.recordEnabled=false;readOnly.verifyLoaded=false;
    auto loadOnly=Store::Create(device,readOnly);loadOnly->Wait();
    auto loadOnlyRequest=loadOnly->Prepare(descriptor);
    Check(loadOnlyRequest.submitted!=descriptor&&!loadOnlyRequest.ticket,"load-only mode attaches archive without recording");
    Check(![loadOnly->Status()[@"writable"] boolValue]&&Number(loadOnly->Status(),@"writesSucceeded")==0,"load-only mode cannot write archive");
    Config missingReadOnly=readOnly;missingReadOnly.directory=[directory stringByAppendingPathComponent:@"absent-readonly"];
    auto missingReader=Store::Create(device,missingReadOnly);missingReader->Wait();
    Check(missingReader->Prepare(descriptor).submitted==descriptor,"missing read-only archive passes original descriptor");
    Check(![NSFileManager.defaultManager fileExistsAtPath:missingReadOnly.directory],"read-only mode does not create directories");
    auto unsupported=[NSObject new];
    Check(second->Prepare(unsupported).submitted==unsupported,"unsupported input is an exact passthrough");
    auto cachedPipeline=[device newComputePipelineStateWithDescriptor:cached.submitted options:0 reflection:nil error:&error];
    Check(cachedPipeline!=nil,"cached pipeline retains normal fallback behavior");
    second->Complete(cached,cachedPipeline); second->Wait();
    auto queue=[device newCommandQueue]; auto cb=[queue commandBuffer];
    auto output=[device newBufferWithLength:16*sizeof(uint32_t) options:MTLResourceStorageModeShared];
    auto encoder=[cb computeCommandEncoder]; [encoder setComputePipelineState:cachedPipeline];
    [encoder setBuffer:output offset:0 atIndex:0];
    [encoder dispatchThreads:MTLSizeMake(16,1,1) threadsPerThreadgroup:MTLSizeMake(16,1,1)];
    [encoder endEncoding]; [cb commit]; [cb waitUntilCompleted];
    Check(cb.status==MTLCommandBufferStatusCompleted,"actual cached/fallback pipeline GPU completes");
    for (uint32_t i=0;i<16;++i) Check(((uint32_t*)output.contents)[i]==i+53,"GPU output remains exact");
    NSDictionary* reloaded=second->Status();
    NSArray* probes=reloaded[@"strictProbes"];
    Check(probes.count==1&&[probes[0][@"computeName"] isEqual:@"ufr_cache_kernel"],"strict probe evidence identifies the tested function");
    Check([probes[0][@"hit"] boolValue]==(Number(reloaded,@"strictProbeHits")==1),"strict probe evidence agrees with the observed result");
    Check(Number(reloaded,@"strictProbeHits")+Number(reloaded,@"strictProbeMisses")==1,"archive verification reports an observed result");
    if (!TARGET_OS_MACCATALYST) Check(Number(reloaded,@"strictProbeHits")==1,"native archive strict probe actually hits");

    Config limited=config; limited.directory=[directory stringByAppendingPathComponent:@"limited"];
    limited.maxPending=1; limited.maxRecords=1;
    auto bounds=Store::Create(device,limited); bounds->Wait();
    auto one=bounds->Prepare(descriptor); auto two=bounds->Prepare(descriptor);
    Check(one.ticket&&!two.ticket,"pending and record bounds reject extra work");
    Check(two.submitted==descriptor,"rejected cache work preserves factory input");
    bounds->Complete(one,nil); bounds->Wait();
    Check(Number(bounds->Status(),@"recordsRejected")>=1,"bounded rejection is visible");

    Config tiny=config; tiny.directory=[directory stringByAppendingPathComponent:@"tiny"]; tiny.maxArchiveBytes=1024;
    auto sizeLimit=Store::Create(device,tiny); sizeLimit->Wait();
    auto large=sizeLimit->Prepare(descriptor); sizeLimit->Complete(large,pipeline); sizeLimit->Wait();
    Check(Number(sizeLimit->Status(),@"writesRejectedSize")==1,"oversized archive is not published");
    Check(![NSFileManager.defaultManager fileExistsAtPath:sizeLimit->ArchivePath()],"oversized final archive is absent");

    Config denied=config;denied.directory=[directory stringByAppendingPathComponent:@"write-denied"];
    auto writeFailure=Store::Create(device,denied);writeFailure->Wait();
    Check(chmod(denied.directory.fileSystemRepresentation,0500)==0,"make owned fixture directory read-only");
    auto deniedRequest=writeFailure->Prepare(descriptor);writeFailure->Complete(deniedRequest,pipeline);writeFailure->Wait();
    Check(chmod(denied.directory.fileSystemRepresentation,0700)==0,"restore owned fixture permissions");
    Check(Number(writeFailure->Status(),@"writesFailed")>0,"real serializer write failure is observed");
    Check([writeFailure->Status()[@"recordingStoppedForStorage"] boolValue],"serializer failure suspends further recording");
    Check(!writeFailure->Prepare(descriptor).ticket,"failed serializer cannot queue repeated work");

    NSString* badDirectory=[directory stringByAppendingPathComponent:@"corrupt"];
    [NSFileManager.defaultManager createDirectoryAtPath:badDirectory withIntermediateDirectories:YES attributes:nil error:nil];
    [@"invalid archive" writeToFile:[badDirectory stringByAppendingPathComponent:@"pipelines.binary.metallib"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
    Config corrupt=config; corrupt.directory=badDirectory;
    auto recovery=Store::Create(device,corrupt); recovery->Wait();
    Check(![recovery->Status()[@"loadedArchive"] boolValue],"invalid archive is rejected");
    Check(recovery->Prepare(descriptor).submitted==descriptor,"invalid cache preserves normal pipeline path");
    Check([recovery->Status()[@"loadError"] length]>0,"load failure evidence is retained");
    Check(scopeEnters.load()>0&&scopeEnters.load()==scopeLeaves.load()&&scopeErrors.load()==0,"background Metal work has balanced observer scope on success and failure");
    NSData* result=[NSJSONSerialization dataWithJSONObject:@{@"recorded":recorded,@"reloaded":reloaded,@"catalyst":@(TARGET_OS_MACCATALYST!=0),@"gpuOutputMatched":@YES} options:NSJSONWritingSortedKeys error:nil];
    fwrite(result.bytes,1,result.length,stdout); fputc('\n',stdout);
    fprintf(stdout,"shader cache tests passed\n");
    return 0;
} }
