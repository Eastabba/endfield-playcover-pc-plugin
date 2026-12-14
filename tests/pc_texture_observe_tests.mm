#define UFR_PC_CONTROL_FIXTURE_ONLY 1
#include "pc_texture_control_tests.mm"

static NSDictionary* ObserveStatus() {
    NSData* bytes=[NSData dataWithContentsOfFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-pc-textures.status.json"]];
    return bytes?[NSJSONSerialization JSONObjectWithData:bytes options:0 error:nullptr]:nil;
}
static NSDictionary* CandidateNamed(NSArray* rows,NSString* name) {
    for(NSDictionary* row in rows)if([row[@"name"] isEqual:name])return row;
    return nil;
}
static void SceneTexture(Managed& texture,const char* name,id<MTLDevice> device) {
    texture={};const std::string utf8(name);texture.name.assign(utf8.begin(),utf8.end());
    auto descriptor=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:2 height:2 mipmapped:NO];
    texture.texture=[device newTextureWithDescriptor:descriptor];
}
static void SampleOriginal(id<MTLDevice> device,id<MTLTexture> texture,bool stopPending=false) {
    NSError* error=nil;
    NSString* source=@"#include <metal_stdlib>\nusing namespace metal;\n"
        "vertex float4 ov(uint v [[vertex_id]]){const float2 p[3]={float2(-1,-1),float2(3,-1),float2(-1,3)};return float4(p[v],0,1);}\n"
        "fragment float4 of(texture2d<float> t [[texture(0)]]){return t.read(uint2(0));}\n";
    id<MTLLibrary> lib=[device newLibraryWithSource:source options:nil error:&error];
    Check(lib!=nil,"compile real original-observation shader");
    MTLRenderPipelineDescriptor* descriptor=[MTLRenderPipelineDescriptor new];
    descriptor.vertexFunction=[lib newFunctionWithName:@"ov"];descriptor.fragmentFunction=[lib newFunctionWithName:@"of"];
    descriptor.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA8Unorm;
    id<MTLRenderPipelineState> pipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    Check(pipeline!=nil,"real original-observation pipeline");
    const uint8_t red[16]={255,0,0,255,255,0,0,255,255,0,0,255,255,0,0,255};
    [texture replaceRegion:MTLRegionMake2D(0,0,2,2) mipmapLevel:0 withBytes:red bytesPerRow:8];
    auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:2 height:2 mipmapped:NO];
    d.usage=MTLTextureUsageRenderTarget;d.storageMode=MTLStorageModeShared;
    id<MTLTexture> output=[device newTextureWithDescriptor:d];
    auto pass=[MTLRenderPassDescriptor renderPassDescriptor];pass.colorAttachments[0].texture=output;
    pass.colorAttachments[0].loadAction=MTLLoadActionClear;pass.colorAttachments[0].storeAction=MTLStoreActionStore;
    id<MTLCommandQueue> queue=[device newCommandQueue];id<MTLCommandBuffer> cb=[queue commandBuffer];
    id<MTLSharedEvent> gate=stopPending?[device newSharedEvent]:nil;
    if(gate)[cb encodeWaitForEvent:gate value:1];
    id<MTLRenderCommandEncoder> enc=[cb renderCommandEncoderWithDescriptor:pass];
    [enc setRenderPipelineState:pipeline];UFRPCTextureDrawV1::Begin(cb,enc,pass);
    [enc setFragmentTexture:texture atIndex:0];UFRPCTextureDrawV1::Fragment(enc,texture,0);
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];UFRPCTextureDrawV1::Draw(enc,true);
    [enc endEncoding];UFRPCTextureDrawV1::End(enc);UFRPCTextureDrawV1::Commit(cb);
    dispatch_semaphore_t done=dispatch_semaphore_create(0);
    [cb addCompletedHandler:^(id<MTLCommandBuffer>){dispatch_semaphore_signal(done);}];[cb commit];
    if(stopPending) {
        StopOriginalObservation(@"stopped-with-pending-gpu");
        Check(!UFRPCTextureDrawV1::Lookup(texture),"stop immediately unregisters pending original");
        gate.signaledValue=1;
    }
    Check(dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC))==0,"observation fixture GPU completion");
    [cb waitUntilCompleted];Check(cb.status==MTLCommandBufferStatusCompleted,"observation fixture actual GPU completed");
    uint8_t pixels[16]={};[output getBytes:pixels bytesPerRow:8 fromRegion:MTLRegionMake2D(0,0,2,2) mipmapLevel:0];
    Check(!memcmp(pixels,red,16),"real GPU samples original into exact red pixels");
    if(stopPending) {
        Tick();Request(@"snapshot",@"settled-gpu-after-stop");Tick();
        NSArray* rows=ObserveStatus()[@"originalObservation"][@"candidates"];
        Check([CandidateNamed(rows,@"T_actor_endminf_cloth_04_D")[@"gpuDrawEvidence"][@"completedDraws"] intValue]==1,
              "stopped observation refreshes final evidence after in-flight GPU completion");
    }
}

int main(){@autoreleasepool{
    setenv("UFR_PC_TEXTURES","2",1);setenv("UFR_PC_TEXTURE_DRAW_AUDIT","1",1);
    setenv("UFR_PC_TEXTURE_ONLY","T_actor_endminf_cloth_04_D",1);
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();Check(device!=nil,"real Metal device");
    Setup(device);initialized=ready=true;items.front().queued=true;items.front().phase=@"gpu-bytes-verified-render-binding-unverified";items.front().controlRestoreRequested=true;
    items.front().gpu=@{@"matched":@YES,@"gpuCompleted":@YES};
    other.name=u"T_actor_fixture_cloth_01_D";secondMaterial.slots[textureID]=&other;
    materialArray.length=2;materialArray.data.objects[1]=O(&secondMaterial);
    propertyArray.length=2;propertyArray.data.ids[1]=0;material.slots[0]=&original;
    pack.entries=@[items.front().entry,@{@"name":@"T_actor_fixture_cloth_01_D",@"linear":@NO},
        @{@"name":@"T_actor_fixture_cloth_01_N",@"linear":@YES}];
    Request(@"observe",@"foreign-observe",@(getpid()+1));Tick();
    Check(![ObserveStatus()[@"originalObservation"][@"active"] boolValue],"foreign PID cannot start original observation");
    Request(@"observe",@"observe-originals");Tick();
    Check([ObserveStatus()[@"lastControlRequest"][@"result"] isEqual:@"original-observation-started"],
          "read-only original observation request acknowledged");
    const double expires=[ObserveStatus()[@"originalObservation"][@"expires"] doubleValue];
    Request(@"observe",@"observe-originals");Tick();
    Check(originalObservation.expires==expires,"replayed token cannot extend observation lifetime");
    for(unsigned i=0;i<30;++i)Tick();
    Request(@"snapshot",@"observed-scan");Tick();
    NSDictionary* observation=ObserveStatus()[@"originalObservation"];NSArray* rows=observation[@"candidates"];
    Check(rows.count==2&&CandidateNamed(rows,@"T_actor_fixture_cloth_01_D"),"actual sliced material scan finds other PC diffuse originals and deduplicates slots");
    Check(materialIndexMatches==1&&materialTextureNames.count("T_actor_fixture_cloth_01_D")==0,
          "observation does not widen selected replacement binding index");
    Check(!idWrites&&material.slots[textureID]==&original&&original.flags==0&&roots.size()==1,
          "observation preserves exact materials, flags and managed ownership");
    SampleOriginal(device,original.texture);Request(@"snapshot",@"observed-gpu");Tick();
    rows=ObserveStatus()[@"originalObservation"][@"candidates"];
    Check([CandidateNamed(rows,@"T_actor_endminf_cloth_04_D")[@"gpuDrawEvidence"][@"completedDraws"] intValue]==1&&
          [CandidateNamed(rows,@"T_actor_fixture_cloth_01_D")[@"gpuDrawEvidence"][@"completedDraws"] intValue]==0,
          "actual completed original draw is attributed independently per candidate");
    Request(@"bind",@"bind-during-observation");Tick();
    Check(!idWrites&&material.slots[textureID]==&original,"binding cannot mutate materials while original observation is active");
    Request(@"observe-stop",@"stop-observation");Tick();
    Check(!originalObservation.active&&!UFRPCTextureDrawV1::Lookup(original.texture)&&!UFRPCTextureDrawV1::Lookup(other.texture),
          "stop releases observation-owned registrations");
    rows=ObserveStatus()[@"originalObservation"][@"candidates"];
    Check(rows.count==2&&[CandidateNamed(rows,@"T_actor_endminf_cloth_04_D")[@"gpuDrawEvidence"][@"completedDraws"] intValue]==1,
          "stop retains plain final evidence after native ownership release");
    items.front().controlRestoreRequested=false;Request(@"observe",@"unsafe-observe");Tick();
    Check(!originalObservation.active,"selected auto-binding must be suppressed before read-only observation");
    items.front().controlRestoreRequested=true;
    auto borrowed=UFRPCTextureDrawV1::Register(original.texture,@"preexisting-owner");
    Request(@"observe",@"observe-borrowed");Tick();
    TextureSlot slot;slot.id=textureID;slot.byID=true;
    ObserveOriginalCandidate(O(&original),@"T_actor_endminf_cloth_04_D",O(&material),slot);
    StopOriginalObservation(@"fixture-stop");
    Check(UFRPCTextureDrawV1::Lookup(original.texture)==borrowed,"stop never unregisters another owner's observation");
    UFRPCTextureDrawV1::Unregister(borrowed);
    // Leave the pending scan bounded and complete it before a new request.
    for(unsigned i=0;i<30;++i)Tick();
    Request(@"observe",@"observe-expiry");Tick();
    Check(originalObservation.active,"new bounded observation can start after stopping");
    ObserveOriginalCandidate(O(&original),@"T_actor_endminf_cloth_04_D",O(&material),slot);
    originalObservation.expires=since_start()-1;Tick();
    Check(!originalObservation.active&&!UFRPCTextureDrawV1::Lookup(original.texture)&&
          [ObserveStatus()[@"originalObservation"][@"phase"] isEqual:@"expired"],"expiry releases natives and immediately publishes final status");
    for(unsigned i=0;i<30;++i)Tick();
    Request(@"observe",@"observe-cap");Tick();
    for(unsigned i=0;i<129;++i) {
        Managed texture;std::string name="T_actor_cap_"+std::to_string(i)+"_D";
        texture.name=std::u16string(name.begin(),name.end());
        auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:2 height:2 mipmapped:NO];
        texture.texture=[device newTextureWithDescriptor:d];originalObservation.wanted.emplace(name);
        ObserveOriginalCandidate(O(&texture),@(name.c_str()),O(&material),slot);
    }
    Check(originalObservation.candidates.size()==128&&originalObservation.limitReached,"observation never owns more than 128 native candidates");
    StopOriginalObservation(@"fixture-complete");
    for(unsigned i=0;i<30;++i)Tick();
    Request(@"observe",@"observe-pending-gpu");Tick();
    ObserveOriginalCandidate(O(&original),@"T_actor_endminf_cloth_04_D",O(&material),slot);
    SampleOriginal(device,original.texture,true);
    Check(!idWrites&&material.slots[textureID]==&original,"all observation paths leave material untouched");

    // Scene observation: strict T_prop_*_D names outside the embedded pack.
    for(unsigned i=0;i<30;++i)Tick();
    Managed sceneValid,sceneActor,sceneNormal,sceneLower,sceneEmpty;
    SceneTexture(sceneValid,"T_prop_carpet_01_D",device);
    SceneTexture(sceneActor,"T_actor_carpet_01_D",device);
    SceneTexture(sceneNormal,"T_prop_carpet_01_N",device);
    SceneTexture(sceneLower,"t_prop_carpet_01_D",device);
    SceneTexture(sceneEmpty,"T_prop__D",device);
    secondMaterial={};secondMaterial.name=u"scene carpet";secondShader.name=u"HGRP/Scene";secondMaterial.shader=&secondShader;
    secondPropertyArray={};secondPropertyArray.length=5;
    for(int32_t i=0;i<5;++i)secondPropertyArray.data.ids[i]=101+i;
    secondMaterial.slots[101]=&sceneValid;secondMaterial.slots[102]=&sceneActor;
    secondMaterial.slots[103]=&sceneNormal;secondMaterial.slots[104]=&sceneLower;
    secondMaterial.slots[105]=&sceneEmpty;
    materialArray.length=2;materialArray.data.objects[1]=O(&secondMaterial);
    materialIndexReady=false;materialIndexRefreshRequested=false;materialIndexNextRefresh=-1000;
    Request(@"observe-scene",@"observe-scene-1");Tick();
    Check([ObserveStatus()[@"lastControlRequest"][@"result"] isEqual:@"original-observation-started"]&&
          [ObserveStatus()[@"originalObservation"][@"kind"] isEqual:@"scene-prop-diffuse"],
          "scene observation starts with an explicit kind");
    const double sceneExpires=[ObserveStatus()[@"originalObservation"][@"expires"] doubleValue];
    Request(@"observe",@"mutual-observe");Tick();
    Check([ObserveStatus()[@"lastControlRequest"][@"result"] isEqual:@"original-observation-already-active"]&&
          originalObservation.expires==sceneExpires,"default and scene observations are mutually exclusive");
    for(unsigned i=0;i<30;++i)Tick();
    Request(@"snapshot",@"scene-observed");Tick();
    NSArray* sceneRows=ObserveStatus()[@"originalObservation"][@"candidates"];
    NSDictionary* sceneRow=CandidateNamed(sceneRows,@"T_prop_carpet_01_D");
    bool sceneInPack=false;for(NSDictionary* entry in pack.entries)
        if([entry[@"name"] isEqual:@"T_prop_carpet_01_D"])sceneInPack=true;
    Check(sceneRow&&sceneRows.count==1&&!sceneInPack,
          "scene candidate outside the pack is collected exactly once");
    Check(!CandidateNamed(sceneRows,@"T_actor_carpet_01_D")&&!CandidateNamed(sceneRows,@"T_prop_carpet_01_N")&&
          !CandidateNamed(sceneRows,@"t_prop_carpet_01_D")&&!CandidateNamed(sceneRows,@"T_prop__D")&&
          !CandidateNamed(sceneRows,@"T_actor_endminf_cloth_04_D"),
          "scene mode rejects actor, normal, wrong-case, empty-body and pack names");
    Check([sceneRow[@"mapping"][@"material"] isEqual:@"scene carpet"]&&
          [sceneRow[@"mapping"][@"shader"] isEqual:@"HGRP/Scene"]&&
          [sceneRow[@"mapping"][@"propertyID"] intValue]==101&&[sceneRow[@"mapping"][@"slot"] isEqual:@""]&&
          [sceneRow[@"mapping"][@"scope"] isEqual:@"current process diagnostic only"],
          "scene candidate records material, shader, property ID, slot and process scope");
    Check([sceneRow[@"unityLayout"][@"width"] intValue]==2&&[sceneRow[@"unityLayout"][@"height"] intValue]==2&&
          [sceneRow[@"unityLayout"][@"mipCount"] intValue]==1&&[sceneRow[@"unityLayout"][@"format"] intValue]==1&&
          [sceneRow[@"metal"][@"width"] intValue]==2&&[sceneRow[@"metal"][@"height"] intValue]==2&&
          [sceneRow[@"metal"][@"mipCount"] intValue]==1,
          "scene candidate records UnityTexture2D and Metal layout facts");
    SampleOriginal(device,sceneValid.texture);Request(@"snapshot",@"scene-gpu");Tick();
    sceneRow=CandidateNamed(ObserveStatus()[@"originalObservation"][@"candidates"],@"T_prop_carpet_01_D");
    Check([sceneRow[@"gpuDrawEvidence"][@"completedDraws"] intValue]==1,
          "scene candidate completes a real Metal draw");
    NSDictionary* sceneCoverage=ObserveStatus()[@"originalObservation"][@"coverage"];
    Check([sceneCoverage[@"scanStarted"] boolValue]&&[sceneCoverage[@"currentSnapshotComplete"] boolValue]&&
          [sceneCoverage[@"materialCursor"] unsignedLongLongValue]==[sceneCoverage[@"materialCount"] unsignedLongLongValue]&&
          [sceneCoverage[@"completedSnapshotScans"] unsignedLongLongValue]>=1,
          "coverage reports a completed in-window scan without widening its claim");
    Request(@"observe-stop",@"stop-scene");Tick();
    Check(!originalObservation.active&&!UFRPCTextureDrawV1::Lookup(sceneValid.texture),
          "scene stop releases observation-owned registrations");
    sceneRows=ObserveStatus()[@"originalObservation"][@"candidates"];
    Check([CandidateNamed(sceneRows,@"T_prop_carpet_01_D")[@"gpuDrawEvidence"][@"completedDraws"] intValue]==1,
          "scene stop retains final draw evidence");

    // Default observation must not widen to scene-only names.
    for(unsigned i=0;i<30;++i)Tick();
    Request(@"observe",@"default-after-scene");Tick();
    for(unsigned i=0;i<30;++i)Tick();
    Request(@"snapshot",@"default-not-widened");Tick();
    NSArray* defaultRows=ObserveStatus()[@"originalObservation"][@"candidates"];
    Check(CandidateNamed(defaultRows,@"T_actor_endminf_cloth_04_D")&&
          !CandidateNamed(defaultRows,@"T_prop_carpet_01_D"),
          "default observation keeps its pack-wanted scope after scene support");
    Request(@"observe-stop",@"stop-default");Tick();

    // Coverage freezes on stop even while the background scan completes.
    for(unsigned i=0;i<30;++i)Tick();
    for(unsigned i=0;i<100;++i)materialArray.data.objects[i]=O(&secondMaterial);
    materialArray.length=100;materialIndexReady=false;materialIndexRefreshRequested=false;materialIndexNextRefresh=-1000;
    Request(@"observe-scene",@"coverage-partial");Tick();
    for(unsigned i=0;i<30&&!(materialScanInProgress&&originalObservation.coverageMaterialCursor>0);++i)Tick();
    Check(originalObservation.active&&materialScanInProgress&&
          originalObservation.coverageScanStarted&&!originalObservation.coverageCurrentSnapshotComplete&&
          originalObservation.coverageMaterialCursor<100,
          "coverage exposes a partial snapshot instead of claiming completion");
    const uintptr_t partialCursor=originalObservation.coverageMaterialCursor;
    const uint64_t partialScans=originalObservation.coverageCompletedSnapshotScans;
    Request(@"observe-stop",@"stop-partial-coverage");Tick();
    for(unsigned i=0;i<300&&materialScanInProgress;++i)Tick();
    Request(@"snapshot",@"coverage-frozen");Tick();
    sceneCoverage=ObserveStatus()[@"originalObservation"][@"coverage"];
    Check(![sceneCoverage[@"currentSnapshotComplete"] boolValue]&&
          [sceneCoverage[@"materialCursor"] unsignedLongLongValue]==partialCursor&&
          [sceneCoverage[@"completedSnapshotScans"] unsignedLongLongValue]==partialScans,
          "stop freezes partial coverage even when the background scan completes");
    for(unsigned i=0;i<30;++i)Tick();
    materialArray.length=2;materialIndexReady=false;materialIndexRefreshRequested=false;materialIndexNextRefresh=-1000;
    Request(@"observe-scene",@"coverage-complete");Tick();
    for(unsigned i=0;i<30;++i)Tick();
    Request(@"snapshot",@"coverage-complete");Tick();
    sceneCoverage=ObserveStatus()[@"originalObservation"][@"coverage"];
    fprintf(stderr,"coverage debug result=%s active=%d phase=%s started=%d complete=%d cursor=%llu count=%llu scans=%llu\n",
        [ObserveStatus()[@"lastControlRequest"][@"result"] UTF8String],originalObservation.active,
        originalObservation.phase.UTF8String,
        [sceneCoverage[@"scanStarted"] boolValue],[sceneCoverage[@"currentSnapshotComplete"] boolValue],
        [sceneCoverage[@"materialCursor"] unsignedLongLongValue],[sceneCoverage[@"materialCount"] unsignedLongLongValue],
        [sceneCoverage[@"completedSnapshotScans"] unsignedLongLongValue]);
    Check([sceneCoverage[@"currentSnapshotComplete"] boolValue]&&
          [sceneCoverage[@"materialCursor"] unsignedLongLongValue]==[sceneCoverage[@"materialCount"] unsignedLongLongValue]&&
          [sceneCoverage[@"completedSnapshotScans"] unsignedLongLongValue]>=1,
          "a later complete scan is reported as complete in the new observation window");
    StopOriginalObservation(@"fixture-scene-complete");
    fprintf(stdout,"PC original observation: actual request/index/GPU pixels, isolation, dedup, lifetime, cap and scene mode: PASS\n");return 0;
}}
