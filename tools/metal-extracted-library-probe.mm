// metal-extracted-library-probe.mm
// Read-only runtime probe. Loads extracted AIR metallibs and original-archive arch
// slices via newLibraryWithData:, enumerates functionNames, resolves each function and
// records functionType. Attempts up to 2 render PSOs per run using saved descriptor
// values from extracted airp/mtlp JSON. No game attach, no cache mutation.
// Usage: probe <tag> <lib1.metallib> [<lib2...> ...]; env ARCH_SLICE=<slice path>
// Output: JSON on stdout.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <dispatch/dispatch.h>

static id<MTLLibrary> LibraryFromData(id<MTLDevice> device, NSData *data, NSError **err) {
    __block NSData *keep = data;
    dispatch_data_t dd = dispatch_data_create(data.bytes, data.length,
        dispatch_get_main_queue(), ^{ (void)keep; });
    id<MTLLibrary> lib = [device newLibraryWithData:dd error:err];
    return lib;
}

static NSString *FnTypeName(id<MTLFunction> fn) {
    switch (fn.functionType) {
        case MTLFunctionTypeVertex: return @"vertex";
        case MTLFunctionTypeFragment: return @"fragment";
        case MTLFunctionTypeKernel: return @"kernel";
        default: return [NSString stringWithFormat:@"other(%lu)", (unsigned long)fn.functionType];
    }
}

static NSMutableDictionary *ProbeLibrary(id<MTLDevice> device, NSString *path) {
    NSMutableDictionary *r = [NSMutableDictionary dictionary];
    r[@"path"] = path;
    NSError *readE = nil;
    NSData *data = [NSData dataWithContentsOfFile:path options:0 error:&readE];
    if (!data) { r[@"readError"] = readE.localizedDescription ?: @"read failed"; return r; }
    r[@"bytes"] = @(data.length);
    NSError *err = nil;
    id<MTLLibrary> lib = LibraryFromData(device, data, &err);
    if (!lib) {
        r[@"newLibraryWithData"] = @"FAIL";
        r[@"error"] = [NSString stringWithFormat:@"%@ domain=%@ code=%ld",
                       err.localizedDescription, err.domain, (long)err.code];
        return r;
    }
    r[@"newLibraryWithData"] = @"OK";
    NSMutableArray *fns = [NSMutableArray array];
    for (NSString *name in lib.functionNames) {
        NSMutableDictionary *f = [NSMutableDictionary dictionary];
        f[@"name"] = name;
        id<MTLFunction> fn = [lib newFunctionWithName:name];
        if (fn) { f[@"newFunctionWithName"] = @"OK"; f[@"functionType"] = FnTypeName(fn); }
        else { f[@"newFunctionWithName"] = @"FAIL(nil)"; }
        [fns addObject:f];
    }
    r[@"functionNames"] = fns;
    return r;
}

int main(int argc, const char **argv) {
    @autoreleasepool {
        NSString *tag = argc > 1 ? [NSString stringWithUTF8String:argv[1]] : @"run";
        NSMutableDictionary *out = [NSMutableDictionary dictionary];
        out[@"tag"] = tag;
        out[@"os"] = [[NSProcessInfo processInfo] operatingSystemVersionString];
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        out[@"device"] = device.name ?: @"none";
        out[@"gpuFamilyMetal3"] = device ? @([device supportsFamily:MTLGPUFamilyMetal3]) : @(-1);

        NSMutableArray *libs = [NSMutableArray array];
        for (int i = 2; i < argc; i++)
            [libs addObject:ProbeLibrary(device, [NSString stringWithUTF8String:argv[i]])];
        out[@"libraryProbes"] = libs;

        NSMutableArray *psoAttempts = [NSMutableArray array];
        const char *asEnv = getenv("ARCH_SLICE");
        NSString *archSlice = asEnv ? [NSString stringWithUTF8String:asEnv] : nil;
        NSError *aerr = nil;
        NSData *ad = archSlice.length ? [NSData dataWithContentsOfFile:archSlice] : nil;
        id<MTLLibrary> alib = ad ? LibraryFromData(device, ad, &aerr) : nil;
        if (alib) {
            NSMutableDictionary *ar = [NSMutableDictionary dictionary];
            ar[@"archiveSlice"] = archSlice.lastPathComponent;
            ar[@"loaded"] = @"OK";
            NSMutableArray *tn = [NSMutableArray array];
            NSString *vs = nil, *fs = nil;
            for (NSString *n in alib.functionNames) {
                id<MTLFunction> fn = [alib newFunctionWithName:n];
                NSString *t = fn ? FnTypeName(fn) : @"nil";
                [tn addObject:@{@"name": n, @"type": t}];
                if (fn && fn.functionType == MTLFunctionTypeVertex && !vs) vs = n;
                if (fn && fn.functionType == MTLFunctionTypeFragment && !fs) fs = n;
            }
            ar[@"functions"] = tn;
            ar[@"vertexFunction"] = vs ?: @"none";
            ar[@"fragmentFunction"] = fs ?: @"none";
            [psoAttempts addObject:ar];

            if (vs && fs) {
                id<MTLFunction> vfn = [alib newFunctionWithName:vs];
                id<MTLFunction> ffn = [alib newFunctionWithName:fs];
                struct { const char *name; MTLPixelFormat att; BOOL blend; MTLPixelFormat depth; BOOL hasVd; } cfgs[2] = {
                    {"pso-A-bgra8-blend-depth", MTLPixelFormatBGRA8Unorm, YES, MTLPixelFormatDepth32Float_Stencil8, YES},
                    {"pso-B-rg11b10", MTLPixelFormatRG11B10Float, NO, MTLPixelFormatInvalid, NO},
                };
                for (int i = 0; i < 2; i++) {
                    NSMutableDictionary *p = [NSMutableDictionary dictionary];
                    p[@"attempt"] = @(i + 1);
                    p[@"config"] = [NSString stringWithUTF8String:cfgs[i].name];
                    p[@"vertexFunction"] = vs; p[@"fragmentFunction"] = fs;
                    MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
                    d.vertexFunction = vfn;
                    d.fragmentFunction = ffn;
                    d.colorAttachments[0].pixelFormat = cfgs[i].att;
                    d.colorAttachments[0].blendingEnabled = cfgs[i].blend;
                    if (cfgs[i].blend) {
                        d.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorOne;
                        d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
                        d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
                        d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
                    }
                    d.depthAttachmentPixelFormat = cfgs[i].depth;
                    d.stencilAttachmentPixelFormat = cfgs[i].depth;
                    if (cfgs[i].hasVd) {
                        MTLVertexDescriptor *vdesc = [[MTLVertexDescriptor alloc] init];
                        vdesc.attributes[0].format = MTLVertexFormatFloat3;
                        vdesc.attributes[0].offset = 0;
                        vdesc.attributes[0].bufferIndex = 5;
                        vdesc.attributes[1].format = MTLVertexFormatUChar4Normalized;
                        vdesc.attributes[1].offset = 12;
                        vdesc.attributes[1].bufferIndex = 5;
                        vdesc.attributes[2].format = MTLVertexFormatFloat4;
                        vdesc.attributes[2].offset = 16;
                        vdesc.attributes[2].bufferIndex = 5;
                        vdesc.layouts[5].stride = 32;
                        vdesc.layouts[5].stepFunction = MTLVertexStepFunctionPerVertex;
                        d.vertexDescriptor = vdesc;
                    }
                    NSError *e2 = nil;
                    id<MTLRenderPipelineState> pso = [device newRenderPipelineStateWithDescriptor:d error:&e2];
                    p[@"result"] = pso ? @"OK" : @"FAIL";
                    if (e2) p[@"error"] = [NSString stringWithFormat:@"%@ domain=%@ code=%ld",
                                           e2.localizedDescription, e2.domain, (long)e2.code];
                    [psoAttempts addObject:p];
                    if (!pso && e2) break; // stop on Metal error per scope limit
                }
            } else {
                [psoAttempts addObject:@{@"skipped": @"no distinct vertex+fragment pair identified"}];
            }
        } else if (archSlice.length) {
            [psoAttempts addObject:@{@"archiveSlice": archSlice.lastPathComponent,
                                     @"loaded": @"FAIL",
                                     @"error": aerr.localizedDescription ?: @"load failed"}];
        }
        out[@"psoAttempts"] = psoAttempts;

        NSData *j = [NSJSONSerialization dataWithJSONObject:out options:NSJSONWritingPrettyPrinted error:nil];
        write(STDOUT_FILENO, j.bytes, j.length);
        return 0;
    }
}

