#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <TargetConditionals.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static NSDictionary *Run(id<MTLDevice> device, NSString *root, BOOL isolated) {
    NSMutableArray *steps=[NSMutableArray array];
    NSMutableArray *retainedArchives=[NSMutableArray array];
    NSMutableArray *retainedDescriptors=[NSMutableArray array];
    NSMutableArray *archivePaths=[NSMutableArray array];
    NSError *error=nil;
    NSString *vs=@"#include <metal_stdlib>\nusing namespace metal;\nvertex float4 xlatMtlMain(uint i [[vertex_id]]) { const float2 p[3]={float2(-1,-1),float2(3,-1),float2(-1,3)}; return float4(p[i],0,1); }\n";
    id<MTLLibrary> vertex=[device newLibraryWithSource:vs options:nil error:&error];
    if(!vertex)return @{@"phase":@"vertex-library",@"error":error.localizedDescription?:@""};
    NSString *fs[3]={
        @"#include <metal_stdlib>\nusing namespace metal;\nfragment float4 xlatMtlMain() { return float4(0.25,0.5,0.75,1); }\n",
        @"#include <metal_stdlib>\nusing namespace metal;\nfragment float4 xlatMtlMain() { return float4(0.75,0.25,0.5,1); }\n",
        @"#include <metal_stdlib>\nusing namespace metal;\nfragment float4 xlatMtlMain() { return float4(0.5,0.75,0.25,1); }\n"};
    id<MTLBinaryArchive> archive=nil;
    if(!isolated) archive=[device newBinaryArchiveWithDescriptor:[MTLBinaryArchiveDescriptor new] error:&error];
    if(!isolated&&!archive)return @{@"phase":@"archive-create",@"error":error.localizedDescription?:@""};
    for(NSUInteger i=0;i<3;++i) {
        error=nil; id<MTLLibrary> fragment=[device newLibraryWithSource:fs[i] options:nil error:&error];
        NSMutableDictionary *row=[@{@"variant":@(i),@"fragmentLibraryCreated":@(fragment!=nil),@"fragmentLibraryError":error.localizedDescription?:@""} mutableCopy];
        if(!fragment){[steps addObject:row];break;}
        auto d=[MTLRenderPipelineDescriptor new];
        d.vertexFunction=[vertex newFunctionWithName:@"xlatMtlMain"];
        d.fragmentFunction=[fragment newFunctionWithName:@"xlatMtlMain"];
        d.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm;
        error=nil;id pso=[device newRenderPipelineStateWithDescriptor:d error:&error];
        row[@"vertexFunctionName"]=d.vertexFunction.name?:@"";row[@"fragmentFunctionName"]=d.fragmentFunction.name?:@"";
        row[@"pipelineSucceeded"]=@(pso!=nil);row[@"pipelineError"]=error.localizedDescription?:@"";
        if(isolated) {
            archive=[device newBinaryArchiveWithDescriptor:[MTLBinaryArchiveDescriptor new] error:&error];
            row[@"freshArchiveCreated"]=@(archive!=nil);
            row[@"freshArchiveError"]=error.localizedDescription?:@"";
            if(!archive){[steps addObject:row];break;}
        }
        error=nil;BOOL added=pso&&[archive addRenderPipelineFunctionsWithDescriptor:d error:&error];
        row[@"archiveAddSucceeded"]=@(added);row[@"archiveAddError"]=error.localizedDescription?:@"";
        [steps addObject:row];if(!added)break;
        NSString *path=[root stringByAppendingPathComponent:[NSString stringWithFormat:@"%@-%lu.metallib",isolated?@"isolated":@"accumulated",(unsigned long)i+1]];
        if(isolated) {
            MTLRenderPipelineDescriptor *strict=[d copy];strict.binaryArchives=@[archive];
            error=nil;id hit=[device newRenderPipelineStateWithDescriptor:strict options:MTLPipelineOptionFailOnBinaryArchiveMiss reflection:nil error:&error];
            row[@"preSerializeStrictLookupSucceeded"]=@(hit!=nil);
            row[@"preSerializeStrictLookupError"]=error.localizedDescription?:@"";
        }
        error=nil;BOOL saved=[archive serializeToURL:[NSURL fileURLWithPath:path] error:&error];
        row[@"serializeAfterAddSucceeded"]=@(saved);row[@"serializeError"]=error.localizedDescription?:@"";
        if(!saved)break;
        if(isolated) {
            [retainedArchives addObject:archive];
            [retainedDescriptors addObject:[d copy]];
            [archivePaths addObject:path];
            MTLBinaryArchiveDescriptor *loadDescriptor=[MTLBinaryArchiveDescriptor new];loadDescriptor.url=[NSURL fileURLWithPath:path];
            error=nil;id<MTLBinaryArchive> loaded=[device newBinaryArchiveWithDescriptor:loadDescriptor error:&error];
            row[@"reloadSucceeded"]=@(loaded!=nil);row[@"reloadError"]=error.localizedDescription?:@"";
            if(loaded) {
                MTLRenderPipelineDescriptor *strict=[d copy];strict.binaryArchives=@[loaded];
                error=nil;id hit=[device newRenderPipelineStateWithDescriptor:strict options:MTLPipelineOptionFailOnBinaryArchiveMiss reflection:nil error:&error];
                row[@"postReloadStrictLookupSucceeded"]=@(hit!=nil);
                row[@"postReloadStrictLookupError"]=error.localizedDescription?:@"";
            }
            if(!loaded){[steps addObject:row];break;}
        }
    }
    NSMutableArray *multiReloads=[NSMutableArray array];
    if(isolated && retainedArchives.count==3) {
        NSMutableArray *loadedArchives=[NSMutableArray array];
        for(NSUInteger i=0;i<archivePaths.count;++i) {
            MTLBinaryArchiveDescriptor *loadDescriptor=[MTLBinaryArchiveDescriptor new];loadDescriptor.url=[NSURL fileURLWithPath:archivePaths[i]];
            error=nil;id<MTLBinaryArchive> loaded=[device newBinaryArchiveWithDescriptor:loadDescriptor error:&error];
            [multiReloads addObject:@{@ "variant":@(i),@"reloadSucceeded":@(loaded!=nil),@"reloadError":error.localizedDescription?:@""}];
            if(!loaded)break;
            [loadedArchives addObject:loaded];
        }
        if(loadedArchives.count==3) {
            for(NSUInteger i=0;i<retainedDescriptors.count;++i) {
                MTLRenderPipelineDescriptor *strict=[retainedDescriptors[i] copy];strict.binaryArchives=loadedArchives;
                error=nil;id hit=[device newRenderPipelineStateWithDescriptor:strict options:MTLPipelineOptionFailOnBinaryArchiveMiss reflection:nil error:&error];
                [multiReloads addObject:@{@ "variant":@(i),@"strictLookupSucceeded":@(hit!=nil),@"strictLookupError":error.localizedDescription?:@""}];
            }
            NSString *controlSource=@"#include <metal_stdlib>\nusing namespace metal;\nfragment float4 xlatMtlMain() { return float4(0.125,0.375,0.625,1); }\n";
            error=nil;id<MTLLibrary> controlLibrary=[device newLibraryWithSource:controlSource options:nil error:&error];
            NSMutableDictionary *control=[@{@ "case":@"unrecorded-fourth-fragment-control",@"fragmentLibraryCreated":@(controlLibrary!=nil),@"fragmentLibraryError":error.localizedDescription?:@""} mutableCopy];
            if(controlLibrary) {
                MTLRenderPipelineDescriptor *controlDescriptor=[retainedDescriptors[0] copy];
                controlDescriptor.fragmentFunction=[controlLibrary newFunctionWithName:@"xlatMtlMain"];
                controlDescriptor.binaryArchives=loadedArchives;
                error=nil;id controlHit=[device newRenderPipelineStateWithDescriptor:controlDescriptor options:MTLPipelineOptionFailOnBinaryArchiveMiss reflection:nil error:&error];
                control[@"strictLookupSucceeded"]=@(controlHit!=nil);control[@"strictLookupError"]=error.localizedDescription?:@"";
            }
            [multiReloads addObject:control];
        }
    }
    return @{@"target":TARGET_OS_MACCATALYST?@"macCatalyst":@"macOS",@"device":device.name?:@"",@"os":NSProcessInfo.processInfo.operatingSystemVersionString,@"functionName":@"xlatMtlMain",@"archiveMode":isolated?@"one-fresh-archive-per-PSO-with-multi-archive-reload":@"accumulated-single-archive",@"libraryLayout":@"one vertex MTLLibrary and separate fragment MTLLibrary per variant",@"steps":steps,@"multiArchiveReloadAndLookup":multiReloads};
}
int main(int argc,const char**argv){@autoreleasepool{
    if(argc!=3)return 64;id<MTLDevice>d=MTLCreateSystemDefaultDevice();
    BOOL isolated=!strcmp(argv[1],"isolated");
    NSDictionary*out=d?Run(d,@(argv[2]),isolated):@{@"error":@"no Metal device"};
    NSData*j=[NSJSONSerialization dataWithJSONObject:out options:NSJSONWritingSortedKeys error:nil];puts([[NSString alloc]initWithData:j encoding:NSUTF8StringEncoding].UTF8String);
    return d?0:2;
}}
