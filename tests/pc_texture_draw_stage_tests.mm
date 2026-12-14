#define main pc_draw_base_fixture_main
#include "pc_texture_draw_tests.mm"
#undef main

static id<MTLRenderPipelineState> StagePipeline(Fixture& f,bool argument,id<MTLFunction>* fragment=nullptr) {
    NSString* source=@"#include <metal_stdlib>\nusing namespace metal;\n"
        "struct V { float4 p [[position]]; float4 c; };\n"
        "struct Args { texture2d<float> t [[id(0)]]; };\n"
        "vertex V vertex_texture(uint i [[vertex_id]],texture2d<float> t [[texture(0)]]) {\n"
        "const float2 p[3]={float2(-1,-1),float2(3,-1),float2(-1,3)}; V v;v.p=float4(p[i],0,1);v.c=t.read(uint2(0));return v;}\n"
        "vertex float4 vertex_plain(uint i [[vertex_id]]) {const float2 p[3]={float2(-1,-1),float2(3,-1),float2(-1,3)};return float4(p[i],0,1);}\n"
        "fragment float4 fragment_vertex(V v [[stage_in]]) {return v.c;}\n"
        "fragment float4 fragment_argument(float4 p [[position]],constant Args& a [[buffer(0)]]) {\n"
        "constexpr sampler s(coord::normalized,filter::nearest,address::clamp_to_edge);return a.t.sample(s,p.xy/float2(2));}\n";
    NSError* error=nil;auto library=[f.device newLibraryWithSource:source options:nil error:&error];
    if(!library)fprintf(stderr,"%s\n",error.localizedDescription.UTF8String);
    Check(library!=nil,"actual stage shader library");
    auto descriptor=[MTLRenderPipelineDescriptor new];
    descriptor.vertexFunction=[library newFunctionWithName:argument?@"vertex_plain":@"vertex_texture"];
    descriptor.fragmentFunction=[library newFunctionWithName:argument?@"fragment_argument":@"fragment_vertex"];
    descriptor.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA8Unorm;
    if(fragment)*fragment=descriptor.fragmentFunction;
    auto pipeline=[f.device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    Check(pipeline!=nil,"actual stage pipeline");return pipeline;
}
static void ExactPixels(Fixture& f,const uint8_t* expected,const char* message) {
    uint8_t actual[16]={};[f.output getBytes:actual bytesPerRow:8 fromRegion:MTLRegionMake2D(0,0,2,2) mipmapLevel:0];
    Check(!memcmp(actual,expected,sizeof(actual)),message);
}
int main(){@autoreleasepool{
    Fixture f;auto record=Register(f.input,@"vertex-stage");auto originalPipeline=f.pipeline;
    f.pipeline=StagePipeline(f,false);
    auto cb=[f.queue commandBuffer];auto enc=f.BeginPass(cb);
    [enc setVertexTexture:f.input atIndex:0];Vertex(enc,f.input,0);f.DrawVertices(enc);f.EndPass(enc);Commit(cb);Finish(cb);
    Check(Count(record,@"completedDraws")==1,"vertex-only texture binding counts actual completed draw");
    const uint8_t red[16]={255,0,0,255,255,0,0,255,255,0,0,255,255,0,0,255};
    ExactPixels(f,red,"actual vertex shader samples registered texture into output pixels");
    f.pipeline=originalPipeline;
    cb=[f.queue commandBuffer];enc=f.BeginPass(cb);f.Bind(enc,f.input);
    [enc setVertexTexture:f.input atIndex:0];Vertex(enc,f.input,0);f.DrawVertices(enc);f.EndPass(enc);Commit(cb);Finish(cb);
    Check(Count(record,@"completedDraws")==2,"same texture in vertex and fragment counts once per draw");
    cb=[f.queue commandBuffer];enc=f.BeginPass(cb);f.Bind(enc,f.other);
    id<MTLTexture> __unsafe_unretained vertexTextures[2]={f.input,f.input};
    [enc setVertexTextures:vertexTextures withRange:NSMakeRange(0,2)];Vertices(enc,vertexTextures,NSMakeRange(0,2));
    Vertex(enc,nil,0);vertexTextures[0]=nil;vertexTextures[1]=nil;
    [enc setVertexTextures:vertexTextures withRange:NSMakeRange(0,2)];Vertices(enc,vertexTextures,NSMakeRange(0,2));
    f.DrawVertices(enc);f.EndPass(enc);Commit(cb);Finish(cb);
    Check(Count(record,@"completedDraws")==2,"single/bulk vertex clear removes later observation");
    Unregister(record);

    id<MTLFunction> fragment=nil;f.pipeline=StagePipeline(f,true,&fragment);
    auto argumentEncoder=[fragment newArgumentEncoderWithBufferIndex:0];Check(argumentEncoder!=nil,"actual argument encoder");
    auto arguments=[f.device newBufferWithLength:argumentEncoder.encodedLength options:MTLResourceStorageModeShared];
    [argumentEncoder setArgumentBuffer:arguments offset:0];[argumentEncoder setTexture:f.input atIndex:0];
    record=Register(f.input,@"indirect-declaration");
    cb=[f.queue commandBuffer];enc=f.BeginPass(cb);[enc setFragmentBuffer:arguments offset:0 atIndex:0];
    [enc useResource:f.input usage:MTLResourceUsageRead stages:MTLRenderStageFragment];
    Resource(enc,f.input,MTLResourceUsageRead,MTLRenderStageFragment);
    Resource(enc,f.input,MTLResourceUsageRead,MTLRenderStageFragment);
    id<MTLResource> __unsafe_unretained duplicated[2]={f.input,f.input};
    Resources(enc,duplicated,2,MTLResourceUsageRead,MTLRenderStageFragment);
    f.DrawVertices(enc,0);f.DrawVertices(enc);f.EndPass(enc);Commit(cb);
    Check(Count(record,@"completedDeclaredResourceDraws")==0,"declared work remains pending before GPU completion");Finish(cb);
    Check(Count(record,@"completedDeclaredResourceDraws")==1&&Count(record,@"completedDraws")==0,
          "duplicate resource declarations count once and stay separate from explicit bindings");
    Check(Count(record,@"completedCommandBuffers")==0&&Count(record,@"completedDeclaredResourceCommandBuffers")==1,
          "declaration-only completion does not inflate explicit command buffer counts");
    const uint8_t pattern[16]={255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255};
    ExactPixels(f,pattern,"standalone argument-buffer shader samples exact texture pattern");
    cb=[f.queue commandBuffer];enc=f.BeginPass(cb);[enc setFragmentBuffer:arguments offset:0 atIndex:0];
    [enc useResource:f.input usage:MTLResourceUsageRead stages:MTLRenderStageFragment];
    Resource(enc,f.input,MTLResourceUsageRead,0);Resource(enc,f.input,MTLResourceUsageWrite,MTLRenderStageFragment);
    Resource(enc,arguments,MTLResourceUsageRead,MTLRenderStageFragment);Resource(enc,f.other,MTLResourceUsageRead,MTLRenderStageFragment);
    Resources(enc,duplicated,4097,MTLResourceUsageRead,MTLRenderStageFragment);
    f.DrawVertices(enc);f.EndPass(enc);Commit(cb);Finish(cb);
    Check(Count(record,@"completedDeclaredResourceDraws")==1,"no-stage/write-only/buffer/wrong/oversized declarations excluded");
    cb=[f.queue commandBuffer];enc=f.BeginPass(cb);[enc setFragmentBuffer:arguments offset:0 atIndex:0];
    [enc useResource:f.input usage:MTLResourceUsageRead stages:MTLRenderStageFragment];
    Resource(enc,f.input,MTLResourceUsageRead,MTLRenderStageFragment);Resource(enc,f.input,MTLResourceUsageWrite,MTLRenderStageFragment);
    f.DrawVertices(enc);f.EndPass(enc);Commit(cb);Finish(cb);
    Check(Count(record,@"completedDeclaredResourceDraws")==1,"declaration reconfiguration removes future read observation");
    cb=[f.queue commandBuffer];enc=f.BeginPass(cb);[enc setFragmentBuffer:arguments offset:0 atIndex:0];
    [enc useResource:f.input usage:MTLResourceUsageRead stages:MTLRenderStageFragment];
    Resource(enc,f.input,MTLResourceUsageRead,MTLRenderStageFragment);
    const MTLDrawPrimitivesIndirectArguments zero={0,1,0,0};auto indirect=[f.device newBufferWithBytes:&zero length:sizeof(zero) options:MTLResourceStorageModeShared];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle indirectBuffer:indirect indirectBufferOffset:0];DrawIndirect(enc);
    f.EndPass(enc);Commit(cb);Finish(cb);
    Check(Count(record,@"completedDeclaredResourceDraws")==1&&Count(record,@"completedDeclaredResourceIndirectDraws")==1,
          "unknown indirect resource work is never a proven nonzero draw");
    cb=[f.queue commandBuffer];enc=f.BeginPass(cb);[enc setFragmentBuffer:arguments offset:0 atIndex:0];
    [enc useResource:f.input usage:MTLResourceUsageRead stages:MTLRenderStageFragment];
    Resource(enc,f.input,MTLResourceUsageRead,MTLRenderStageFragment);f.DrawVertices(enc);f.EndPass(enc);
    enc=f.BeginPass(cb);[enc setFragmentBuffer:arguments offset:0 atIndex:0];
    [enc useResource:f.input usage:MTLResourceUsageRead stages:MTLRenderStageFragment];f.DrawVertices(enc);f.EndPass(enc);Commit(cb);Finish(cb);
    Check(Count(record,@"completedDeclaredResourceDraws")==2,"declarations do not leak into another render pass in same CB");
    auto gate=[f.device newSharedEvent];Check(gate!=nil,"resource evidence GPU wait gate");
    cb=[f.queue commandBuffer];[cb encodeWaitForEvent:gate value:1];enc=f.BeginPass(cb);
    [enc setFragmentBuffer:arguments offset:0 atIndex:0];[enc useResource:f.input usage:MTLResourceUsageRead stages:MTLRenderStageFragment];
    Resource(enc,f.input,MTLResourceUsageRead,MTLRenderStageFragment);f.DrawVertices(enc);f.EndPass(enc);Commit(cb);
    dispatch_semaphore_t done=dispatch_semaphore_create(0);
    [cb addCompletedHandler:^(id<MTLCommandBuffer>){dispatch_semaphore_signal(done);}];[cb commit];
    Check(Count(record,@"completedDeclaredResourceDraws")==2,"declaration counters wait for actual GPU completion");
    Unregister(record);gate.signaledValue=1;
    Check(dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC))==0,"declared resource completion survives unregister");
    [cb waitUntilCompleted];Check(Count(record,@"completedDeclaredResourceDraws")==3,"in-flight declaration retains record exactly through completion");
    Check(!HasRegistrations(),"all stage/resource observers disabled after unregister");
    Check(![Snapshot(record)[@"shaderSamplingVerified"] boolValue],"generic observer makes no shader sampling claim");
    fprintf(stdout,"PASS real vertex sampling and argument-buffer pixels; explicit/declaration/indirect counters isolated\n");return 0;
}}
