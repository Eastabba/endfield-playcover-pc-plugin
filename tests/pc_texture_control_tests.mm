#define main pc_ids_fixture_main
#include "pc_texture_property_id_tests.mm"
#undef main

// This fixture starts from an already initialized managed runtime; satisfy the
// optional embedded pack references without linking the production 1.9GB pack.
#define EMPTY_PART(N) \
    extern "C" const unsigned char ufr_pc_texture_blob_part_##N[]={0}; \
    extern "C" const unsigned char ufr_pc_texture_blob_part_##N##_end[]={0};
EMPTY_PART(0) EMPTY_PART(1) EMPTY_PART(2) EMPTY_PART(3)
EMPTY_PART(4) EMPTY_PART(5) EMPTY_PART(6) EMPTY_PART(7)
#undef EMPTY_PART

static void Request(NSString* action,NSString* token,NSNumber* pid=nil,NSString* name=@"T_actor_endminf_cloth_04_D") {
    NSDictionary* request=@{@"schema":@"ufr.pc-textures.request.v1",@"pid":pid?:@(getpid()),
        @"action":action,@"token":token,@"name":name};
    NSData* json=[NSJSONSerialization dataWithJSONObject:request options:0 error:nullptr];
    Check([json writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-pc-textures.request.json"] atomically:YES],"write fixture-owned request");
}
#ifndef UFR_PC_CONTROL_FIXTURE_ONLY
int main(){@autoreleasepool{
    setenv("UFR_PC_TEXTURES","2",1);setenv("UFR_PC_TEXTURE_DRAW_AUDIT","0",1);
    setenv("UFR_PC_TEXTURE_ONLY","T_actor_endminf_cloth_04_D",1);
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();Check(device!=nil,"real Metal device");
    Setup(device);initialized=ready=true;items.front().queued=true;items.front().gpu=@{@"matched":@YES,@"gpuCompleted":@YES};
    Bind(items.front());Check(items.front().bindings==1,"initial bind");
    Request(@"restore",@"restore-1");Tick();
    Check(material.slots[textureID]==&original&&!items.front().originalRoot,"main-thread request restores exact selected material");
    for(unsigned i=0;i<20;++i)Tick();
    Check(material.slots[textureID]==&original,"restored selection stays suppressed across automatic bind ticks");
    Request(@"bind",@"bind-wrong-pid",@(getpid()+1));Tick();
    Check(material.slots[textureID]==&original,"foreign-process request rejected");
    Request(@"bind",@"bind-other-name",nil,@"another-texture");Tick();
    Check(material.slots[textureID]==&original,"request cannot select outside configured name");
    Request(@"bind",@"bind-1");Tick();
    Check(material.slots[textureID]==&replacement&&items.front().bindings==1,"explicit request rebinds verified selected texture");
    failRestore=true;Request(@"restore",@"restore-retry");Tick();
    Check(items.front().originalRoot&&material.slots[textureID]==&replacement,"restore failure keeps roots and suppression");
    failRestore=false;Tick();Check(!items.front().originalRoot&&material.slots[textureID]==&original,"pending restore retries on later main-thread tick");
    items.front().gpu=@{@"matched":@NO,@"gpuCompleted":@YES};Request(@"bind",@"bad-gpu");Tick();
    Check(material.slots[textureID]==&original,"request cannot bypass GPU byte verification");
    Request(@"snapshot",@"snapshot-1");Tick();
    NSData* data=[NSData dataWithContentsOfFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-pc-textures.status.json"]];
    NSDictionary* status=data?[NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr]:nil;
    Check([status[@"lastControlRequest"][@"token"] isEqual:@"snapshot-1"]&&[status[@"lastControlRequest"][@"pid"] intValue]==getpid(),"snapshot acknowledges process-scoped request token");
    items.front().gpu=@{@"matched":@YES,@"gpuCompleted":@YES};
    Request(@"bind",@"repaired-token",@(getpid()+1));Tick();Request(@"bind",@"repaired-token");Tick();
    Check(material.slots[textureID]==&replacement,"invalid foreign request cannot poison a later valid operation token");
    Request(@"restore",@"restore-before-capture");Tick();
    g_precisionCppResearchPersistent.store(true);g_ufr_cpp_spatial_generation.store(51);
    const uint64_t beforeFX=g_ufr_cpp_spatial_generation.load();
    Request(@"capture",@"pc-mobile-a");Tick();
    Check(g_ufr_cpp_evidence_generation.load()!=0&&g_ufr_cpp_spatial_generation.load()==beforeFX&&g_precisionCppResearchPersistent.load(),
          "pixel capture arms existing persistent MetalFX without changing scale or helper generation");
    items.front().gpu=@{@"matched":@YES,@"gpuCompleted":@YES};setenv("UFR_OBSERVE_ONLY","1",1);
    Request(@"bind",@"observe-bind");Tick();Check(material.slots[textureID]==&original,"observe mode cannot bind via request");
    fprintf(stdout,"PC selected-texture runtime control: request/restore/retry/suppression/gates: PASS\n");return 0;
}}
#endif
