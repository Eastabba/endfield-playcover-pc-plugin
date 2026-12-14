#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <TargetConditionals.h>

static NSString *ErrorText(NSError *error) { return error.localizedDescription ?: @""; }

static NSDictionary *RunCase(id<MTLDevice> device, NSString *kind, BOOL before, id<MTLLibrary> library, NSString *directory) {
    NSString *name = [NSString stringWithFormat:@"%@-%@", kind, before ? @"before" : @"after"];
    NSMutableDictionary *row = [@{@"case": name, @"fixture": kind, @"archiveStage": before ? @"beforePSO" : @"afterPSO"} mutableCopy];
    NSError *error = nil;
    id<MTLBinaryArchive> archive = nil;
    MTLBinaryArchiveDescriptor *archiveDescriptor = [MTLBinaryArchiveDescriptor new];
    archive = [device newBinaryArchiveWithDescriptor:archiveDescriptor error:&error];
    if (!archive) { row[@"archiveCreated"] = @NO; row[@"archiveCreateError"] = ErrorText(error); return row; }
    MTLRenderPipelineDescriptor *p = [MTLRenderPipelineDescriptor new];
    p.vertexFunction = [library newFunctionWithName:[kind isEqual:@"rasterization-disabled-vertex-only"] ? @"probe_vertex_void" : @"probe_vertex"];
    if ([kind isEqual:@"normal"]) {
        p.fragmentFunction = [library newFunctionWithName:@"probe_fragment"];
        p.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    } else if ([kind isEqual:@"depth-only"]) {
        p.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    } else {
        p.rasterizationEnabled = NO;
    }
    row[@"vertexFunctionPresent"] = @(p.vertexFunction != nil);
    row[@"fragmentFunctionPresent"] = @(p.fragmentFunction != nil);
    row[@"rasterizationEnabled"] = @(p.rasterizationEnabled);
    row[@"archiveCreated"] = @YES;
    BOOL addOK = NO;
    NSError *addError = nil;
    id<MTLRenderPipelineState> pipeline = nil;
    NSError *pipelineError = nil;
    @try {
        if (before) {
            addOK = [archive addRenderPipelineFunctionsWithDescriptor:p error:&addError];
            pipeline = [device newRenderPipelineStateWithDescriptor:p error:&pipelineError];
        } else {
            pipeline = [device newRenderPipelineStateWithDescriptor:p error:&pipelineError];
            if (pipeline) addOK = [archive addRenderPipelineFunctionsWithDescriptor:p error:&addError];
        }
    } @catch (NSException *exception) {
        row[@"exception"] = [NSString stringWithFormat:@"%@:%@", exception.name, exception.reason ?: @""];
    }
    row[@"originalPSOSucceeded"] = @(pipeline != nil);
    row[@"pipelineError"] = ErrorText(pipelineError);
    row[@"archiveAddSucceeded"] = @(addOK);
    row[@"archiveAddError"] = ErrorText(addError);
    NSString *url = [directory stringByAppendingPathComponent:[name stringByAppendingString:@".metallib"]];
    NSError *serializeError = nil;
    BOOL serializeOK = NO;
    @try { serializeOK = [archive serializeToURL:[NSURL fileURLWithPath:url] error:&serializeError]; }
    @catch (NSException *exception) {
        row[@"serializeException"] = [NSString stringWithFormat:@"%@:%@", exception.name, exception.reason ?: @""];
    }
    row[@"serializeSucceeded"] = @(serializeOK);
    row[@"serializeError"] = ErrorText(serializeError);
    NSDictionary *attrs = [NSFileManager.defaultManager attributesOfItemAtPath:url error:nil];
    row[@"archiveBytes"] = attrs ? attrs[NSFileSize] : @0;
    return row;
}

int main(int argc, const char **argv) { @autoreleasepool {
    if (argc != 2) return 64;
    NSString *directory = @(argv[1]);
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device) { puts("{\"error\":\"no Metal device\"}"); return 2; }
    NSError *error = nil;
    NSString *source = @"#include <metal_stdlib>\nusing namespace metal;\n"
        "vertex float4 probe_vertex(uint i [[vertex_id]]) { const float2 p[3]={float2(-1,-1),float2(3,-1),float2(-1,3)}; return float4(p[i],0,1); }\n"
        "vertex void probe_vertex_void(uint i [[vertex_id]]) { }\n"
        "fragment float4 probe_fragment() { return float4(1,0,0,1); }\n";
    id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:&error];
    if (!library) { NSDictionary *out=@{@"error":ErrorText(error)}; NSData *data=[NSJSONSerialization dataWithJSONObject:out options:NSJSONWritingSortedKeys error:nil]; puts([[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding].UTF8String); return 3; }
    NSMutableArray *rows = [NSMutableArray array];
    for (NSString *kind in @[@"normal", @"depth-only", @"rasterization-disabled-vertex-only"]) {
        [rows addObject:RunCase(device, kind, YES, library, directory)];
        [rows addObject:RunCase(device, kind, NO, library, directory)];
    }
    NSDictionary *output = @{@"target": TARGET_OS_MACCATALYST ? @"macCatalyst" : @"macOS", @"device": device.name ?: @"", @"os": NSProcessInfo.processInfo.operatingSystemVersionString, @"cases": rows};
    NSData *data = [NSJSONSerialization dataWithJSONObject:output options:NSJSONWritingSortedKeys error:nil];
    puts([[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding].UTF8String);
    return 0;
} }
