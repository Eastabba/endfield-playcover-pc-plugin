#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#import <objc/message.h>
#import <CommonCrypto/CommonDigest.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>
#include <unistd.h>

// CPU-only factory contracts: no Metal device, shader compilation, reflection,
// real library/function/pipeline, or command encoding is created here.
static std::atomic<bool> g_test_stopping{false};
static thread_local unsigned g_probeInternal = 0;
struct UFRProbeScope { UFRProbeScope() { ++g_probeInternal; } ~UFRProbeScope() { --g_probeInternal; } };
static bool ufr_runtime_stopping() { return g_test_stopping.load(); }
static dispatch_queue_t ufr_diagnostics_queue()
{
    static dispatch_queue_t queue = dispatch_queue_create("ufr.cpp-shader-source-test", DISPATCH_QUEUE_SERIAL);
    return queue;
}

#if defined(UFR_CPP_SHADER_SOURCE_RED_BASELINE) || !__has_include("../UFRCPPShaderSource.hpp")
// Reproducible missing-helper RED: contracts compile but no source association
// exists. The immutable-before-original test must fail on missing provenance.
static id ufr_cpp_shader_source_snapshot(NSString*, id, bool) { return nil; }
static void ufr_cpp_shader_library_created(id, id) {}
static id ufr_cpp_shader_function_snapshot(id, NSString*, NSString*, bool) { return nil; }
static void ufr_cpp_shader_function_created(id, id) {}
static NSDictionary* ufr_cpp_shader_function_identity(id) { return nil; }
static id ufr_cpp_shader_function_capture(id) { return nil; }
static void ufr_cpp_shader_pipeline_sources_created(id, NSArray*) {}
static void ufr_cpp_shader_pipeline_export(id) {}
#else
#include "../UFRCPPShaderSource.hpp"
#endif

#ifndef UFR_CPP_SHADER_BINARY_API
static id ufr_cpp_shader_binary_snapshot(dispatch_data_t, bool) { return nil; }
#endif

static void require(bool condition, const char* message)
{ if (!condition) { fprintf(stderr, "FAIL: %s\n", message); exit(1); } }
static void drain() { dispatch_sync(ufr_diagnostics_queue(), ^{}); }
static std::atomic<unsigned> g_source_reads{0}, g_options_reads{0};

@interface CSSOptions : NSObject
@property(nonatomic) BOOL fastMathEnabled;
@property(nonatomic) NSUInteger languageVersion;
@property(nonatomic) BOOL preserveInvariance;
@property(nonatomic, strong) NSDictionary* preprocessorMacros;
@property(nonatomic) BOOL throwMacros;
@end
@implementation CSSOptions
@synthesize fastMathEnabled = _fastMathEnabled, languageVersion = _languageVersion;
@synthesize preserveInvariance = _preserveInvariance, preprocessorMacros = _preprocessorMacros;
- (BOOL)fastMathEnabled { ++g_options_reads; return _fastMathEnabled; }
- (NSUInteger)languageVersion { ++g_options_reads; return _languageVersion; }
- (BOOL)preserveInvariance { ++g_options_reads; return _preserveInvariance; }
- (NSDictionary*)preprocessorMacros
{
    ++g_options_reads;
    if (self.throwMacros) @throw [NSException exceptionWithName:@"CSSMacroFailure" reason:@"test" userInfo:nil];
    return _preprocessorMacros;
}
@end

@interface CSSString : NSString
@property(nonatomic, strong) NSString* backing;
@property(nonatomic) BOOL hostile;
@property(nonatomic) BOOL invalidEncoding;
@property(nonatomic, strong) NSData* encodingOverride;
@end
@implementation CSSString
- (NSUInteger)length
{
    ++g_source_reads;
    if (self.hostile) @throw [NSException exceptionWithName:@"CSSStringFailure" reason:@"test" userInfo:nil];
    return self.backing.length;
}
- (unichar)characterAtIndex:(NSUInteger)index { return [self.backing characterAtIndex:index]; }
- (void)getCharacters:(unichar*)buffer range:(NSRange)range { [self.backing getCharacters:buffer range:range]; }
- (NSData*)dataUsingEncoding:(NSStringEncoding)encoding allowLossyConversion:(BOOL)lossy
{
    ++g_source_reads;
    if (self.hostile) @throw [NSException exceptionWithName:@"CSSStringFailure" reason:@"test" userInfo:nil];
    if (self.invalidEncoding) return nil;
    return self.encodingOverride ?: [self.backing dataUsingEncoding:encoding allowLossyConversion:lossy];
}
@end

@interface CSSHostileObject : NSObject @end
@implementation CSSHostileObject
- (BOOL)isKindOfClass:(Class)type
{ (void)type; ++g_options_reads; @throw [NSException exceptionWithName:@"CSSHostileType" reason:@"test" userInfo:nil]; }
- (BOOL)respondsToSelector:(SEL)selector
{ (void)selector; ++g_options_reads; @throw [NSException exceptionWithName:@"CSSHostile" reason:@"test" userInfo:nil]; }
@end

static NSString* sha(NSData* data)
{
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(data.bytes, (CC_LONG)data.length, digest);
    char hex[CC_SHA256_DIGEST_LENGTH * 2 + 1];
    for (unsigned i = 0; i < CC_SHA256_DIGEST_LENGTH; ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    return [NSString stringWithUTF8String:hex];
}
static NSString* pointer(id value)
{ return [NSString stringWithFormat:@"0x%llx", (unsigned long long)(uintptr_t)(__bridge void*)value]; }
static CSSString* counted(NSString* value)
{ CSSString* string = [CSSString new]; string.backing = value; return string; }
static CSSOptions* options()
{
    CSSOptions* value = [CSSOptions new]; value.fastMathEnabled = NO;
    value.languageVersion = 196608; value.preserveInvariance = YES;
    value.preprocessorMacros = @{@"FLAG": @7}; return value;
}
static NSObject* linked(NSString* source, NSString* name = @"xlatMtlMain")
{
    id token = ufr_cpp_shader_source_snapshot(source, options(), true);
    NSObject* library = [NSObject new]; ufr_cpp_shader_library_created(library, token);
    id functionToken = ufr_cpp_shader_function_snapshot(library, name, @"newFunctionWithName:", true);
    NSObject* function = [NSObject new]; ufr_cpp_shader_function_created(function, functionToken);
    return function;
}
static NSObject* pipeline(id function)
{
    NSObject* value = [NSObject new];
    id token = ufr_cpp_shader_function_capture(function);
    ufr_cpp_shader_pipeline_sources_created(value, token ? @[token] : @[]);
    return value;
}
static bool fileExists(NSString* path) { return [[NSFileManager defaultManager] fileExistsAtPath:path]; }
static NSArray* artifacts()
{
    NSString* prefix = [NSString stringWithFormat:@"ufr-cpp-shader-%d-", getpid()];
    NSMutableArray* result = [NSMutableArray array];
    for (NSString* file in [[NSFileManager defaultManager] contentsOfDirectoryAtPath:NSTemporaryDirectory() error:nil])
        if ([file hasPrefix:prefix] && [file hasSuffix:@".metal"]) [result addObject:file];
    return result;
}
static NSString* largeSource(unsigned ordinal)
{
    NSMutableString* value = [NSMutableString stringWithCapacity:262144];
    for (unsigned i = 0; i < 262140; ++i) [value appendString:@"中"];
    [value appendFormat:@"%04u", ordinal]; return value;
}

static void immutableBeforeOriginal()
{
    NSMutableString* source = [NSMutableString stringWithString:@"vertex float4 xlatMtlMain(){return float4(1);}"];
    NSData* original = [source dataUsingEncoding:NSUTF8StringEncoding];
    CSSOptions* actual = options();
    NSMutableString* macro = [NSMutableString stringWithString:@"before"];
    NSMutableDictionary* macros = [NSMutableDictionary dictionaryWithDictionary:@{@"TEXT": macro, @"N": @42}];
    actual.preprocessorMacros = macros;
    id token = ufr_cpp_shader_source_snapshot(source, actual, true);
    [source setString:@"mutated after snapshot"]; [macro setString:@"after"];
    macros[@"N"] = @99; actual.fastMathEnabled = YES; actual.languageVersion = 123;
    NSObject* library = [NSObject new]; ufr_cpp_shader_library_created(library, token);
    NSMutableString* name = [NSMutableString stringWithString:@"xlatMtlMain"];
    NSMutableString* factory = [NSMutableString stringWithString:@"newFunctionWithName:"];
    id functionToken = ufr_cpp_shader_function_snapshot(library, name, factory, true);
    [name setString:@"changed"]; [factory setString:@"changed:"];
    NSObject* function = [NSObject new]; ufr_cpp_shader_function_created(function, functionToken);
    NSDictionary* identity = ufr_cpp_shader_function_identity(function);
    require(identity != nil, "actual returned function must carry before-original source provenance");
    require([identity[@"status"] isEqual:@"CAPTURED"], "valid source and actual objects are captured");
    require([identity[@"sourceSHA256"] isEqual:sha(original)], "hash represents original immutable UTF-8 bytes");
    require([identity[@"sourceByteCount"] unsignedIntegerValue] == original.length, "actual source byte count");
    require([identity[@"requestedName"] isEqual:@"xlatMtlMain"] && [identity[@"factory"] isEqual:@"newFunctionWithName:"], "name and selector copied before function factory");
    NSDictionary* values = identity[@"compileOptions"][@"values"];
    require([values[@"fastMathEnabled"] isEqual:@NO] && [values[@"languageVersion"] isEqual:@196608], "actual adjusted scalar options copied");
    require([values[@"preprocessorMacros"][@"TEXT"] isEqual:@"before"] && [values[@"preprocessorMacros"][@"N"] isEqual:@42], "macro dictionary deep copies primitive values");
    require([identity[@"libraryObject"] isEqual:pointer(library)] && [identity[@"functionObject"] isEqual:pointer(function)], "actual returned objects supply identity");
    require([identity[@"boundary"] isEqual:@"before-original-library-source-factory"], "capture boundary explicit");
    require(identity[@"payload"] == nil && identity[@"source"] == nil, "identity excludes full source payload");
    require([[NSJSONSerialization dataWithJSONObject:identity options:0 error:nil] length] > 0, "identity is primitive JSON metadata");
    require([ufr_cpp_shader_function_capture(function)[@"payload"] isEqual:original], "CPU capture retains original source bytes");
    require(![token isKindOfClass:[NSMutableDictionary class]] && ![token[@"payload"] isKindOfClass:[NSMutableData class]], "source token and copied byte payload are immutable");
}
static void realOptions()
{
    MTLCompileOptions* actual = [MTLCompileOptions new];
    ((void(*)(id, SEL, BOOL))objc_msgSend)(actual, sel_registerName("setFastMathEnabled:"), NO);
    actual.languageVersion = MTLLanguageVersion2_4; actual.preserveInvariance = YES;
    NSMutableString* macro = [NSMutableString stringWithString:@"actual"];
    NSDecimalNumber* decimal = [NSDecimalNumber decimalNumberWithString:@"12345678901234567890.123456789"];
    actual.preprocessorMacros = @{@"ACTUAL": macro, @"INTEGER": @17, @"DECIMAL": decimal};
    id token = ufr_cpp_shader_source_snapshot(@"fragment real options", actual, true);
    [macro setString:@"mutated"]; actual.languageVersion = MTLLanguageVersion2_3;
    NSDictionary* compile = token[@"identity"][@"compileOptions"], *values = compile[@"values"];
    require([values[@"languageVersion"] unsignedIntegerValue] == MTLLanguageVersion2_4 && [values[@"preserveInvariance"] boolValue], "real MTLCompileOptions public cached scalars copied");
    require([values[@"preprocessorMacros"][@"ACTUAL"] isEqual:@"actual"], "real macro inputs copied before original");
    require([[values[@"preprocessorMacros"][@"DECIMAL"] stringValue] isEqual:decimal.stringValue], "supported NSNumber decimal macro keeps exact value");
    require([compile[@"unqueriedFields"] containsObject:@"libraries"], "resource option arrays explicitly outside CPU capture scope");
    id nilOptions = ufr_cpp_shader_source_snapshot(@"nil options", nil, true);
    require([nilOptions[@"identity"][@"compileOptions"][@"status"] isEqual:@"NIL_ARGUMENT"], "nil options preserve actual argument, not invented defaults");
}
static void disabledGates()
{
    CSSString* string = counted(@"s"); string.hostile = YES;
    CSSHostileObject* hostile = [CSSHostileObject new];
    require(ufr_cpp_shader_source_snapshot(string, hostile, false) == nil, "unrequested source excluded");
    require(ufr_cpp_shader_function_snapshot(hostile, string, string, false) == nil, "unrequested function excluded");
    require(ufr_cpp_shader_function_identity(hostile) == nil && ufr_cpp_shader_function_capture(hostile) == nil, "default off cache reads inert");
    ufr_cpp_shader_library_created(hostile, hostile); ufr_cpp_shader_function_created(hostile, hostile);
    ufr_cpp_shader_pipeline_sources_created(hostile, (NSArray*)hostile); ufr_cpp_shader_pipeline_export(hostile);
    for (unsigned mode = 0; mode < 2; ++mode) {
        g_test_stopping = (mode == 0); g_probeInternal = (mode == 1);
        require(ufr_cpp_shader_source_snapshot(string, hostile, true) == nil, "stop/internal source gate before getters");
        require(ufr_cpp_shader_function_snapshot(hostile, string, string, true) == nil, "stop/internal function gate before getters");
        ufr_cpp_shader_library_created(hostile, hostile); ufr_cpp_shader_function_created(hostile, hostile);
        require(ufr_cpp_shader_function_identity(hostile) == nil && ufr_cpp_shader_function_capture(hostile) == nil, "stop/internal cache reads excluded");
        ufr_cpp_shader_pipeline_sources_created(hostile, (NSArray*)hostile); ufr_cpp_shader_pipeline_export(hostile);
    }
    g_test_stopping = false; g_probeInternal = 0;
    require(g_source_reads == 0 && g_options_reads == 0, "excluded APIs perform no hostile getter work");
    require(artifacts().count == 0, "excluded APIs write no artifacts");
}
static void missingAndNil()
{
    id sourceToken = ufr_cpp_shader_source_snapshot(@"s", nil, true);
    ufr_cpp_shader_library_created(nil, sourceToken);
    NSObject* unobserved = [NSObject new];
    id unknown = ufr_cpp_shader_function_snapshot(unobserved, @"xlatMtlMain", @"newFunctionWithName:", true);
    NSObject* function = [NSObject new]; ufr_cpp_shader_function_created(function, unknown);
    NSDictionary* identity = ufr_cpp_shader_function_identity(function);
    require([identity[@"status"] isEqual:@"UNKNOWN"] && [identity[@"reason"] isEqual:@"library-provenance-missing"], "missing library association stays explicit UNKNOWN");
    ufr_cpp_shader_function_created(nil, unknown);
    require(ufr_cpp_shader_function_identity([NSObject new]) == nil, "unassociated actual function stays missing");
    require(ufr_cpp_shader_function_snapshot(unobserved, @"name", nil, true) == nil, "nil function factory cannot produce an association token");
    NSObject* second = [NSObject new]; ufr_cpp_shader_function_created(second, nil);
    require(ufr_cpp_shader_function_identity(second) == nil, "nil token has no association");
    NSObject* emptyPipeline = [NSObject new]; ufr_cpp_shader_pipeline_sources_created(emptyPipeline, @[[NSNull null]]);
    ufr_cpp_shader_pipeline_export(emptyPipeline); drain(); require(artifacts().count == 0, "unknown and nil inputs do not dump");
}
static void binaryInput()
{
    const unsigned char first[] = {'M','T','L','B',0,1,2,3}, second[] = {9,8,7,6,5};
    dispatch_data_t left = dispatch_data_create(first, sizeof(first), nullptr, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
    dispatch_data_t right = dispatch_data_create(second, sizeof(second), nullptr, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
    dispatch_data_t input = dispatch_data_create_concat(left, right);
    NSMutableData* expected = [NSMutableData dataWithBytes:first length:sizeof(first)]; [expected appendBytes:second length:sizeof(second)];
    require(ufr_cpp_shader_binary_snapshot(input, false) == nil, "unrequested binary factory does not map inputs");
    g_probeInternal = 1; require(ufr_cpp_shader_binary_snapshot(input, true) == nil, "internal binary factory is excluded");
    g_probeInternal = 0; g_test_stopping = true; require(ufr_cpp_shader_binary_snapshot(input, true) == nil, "stopping binary factory is excluded"); g_test_stopping = false;
    id snapshot = ufr_cpp_shader_binary_snapshot(input, true);
    require([snapshot[@"identity"][@"status"] isEqual:@"UNKNOWN"] &&
            [snapshot[@"identity"][@"reason"] isEqual:@"library-binary-input"] &&
            [snapshot[@"identity"][@"binaryInputSHA256"] isEqual:sha(expected)] &&
            [snapshot[@"identity"][@"binaryInputByteCount"] unsignedIntegerValue] == expected.length &&
            snapshot[@"identity"][@"sourceSHA256"] == nil && [snapshot[@"payload"] isEqual:expected],
            "actual mapped binary input is immutable evidence, never invented MSL source provenance");
    NSObject* library = [NSObject new]; ufr_cpp_shader_library_created(library, snapshot);
    id requested = ufr_cpp_shader_function_snapshot(library, @"xlatMtlMain", @"newFunctionWithName:", true);
    NSObject* function = [NSObject new]; ufr_cpp_shader_function_created(function, requested);
    NSDictionary* identity = ufr_cpp_shader_function_identity(function);
    require([identity[@"status"] isEqual:@"UNKNOWN"] && [identity[@"binaryInputSHA256"] isEqual:sha(expected)] &&
            [identity[@"libraryObject"] isEqual:pointer(library)], "binary input links to the actual returned function with explicit unknown semantics");
    NSObject* p = pipeline(function); ufr_cpp_shader_pipeline_export(p); drain();
    identity = ufr_cpp_shader_function_identity(function);
    NSString* path = identity[@"binaryArtifact"];
    require([path hasSuffix:@".metallib"] && [[NSData dataWithContentsOfFile:path] isEqual:expected] &&
            [identity[@"binaryExport"][@"status"] isEqual:@"WRITTEN_UNVERIFIED"] &&
            [identity[@"sourceExport"][@"status"] isEqual:@"UNOBSERVED"], "binary export preserves exact bytes and stays separate from source export");
    require([ufr_cpp_shader_binary_snapshot(nullptr, true)[@"identity"][@"reason"] isEqual:@"binary-input-nil"], "nil binary input remains explicit unknown");
    NSMutableData* tooLarge = [NSMutableData dataWithLength:1024*1024+1];
    dispatch_data_t oversized = dispatch_data_create(tooLarge.bytes, tooLarge.length, nullptr, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
    id refused = ufr_cpp_shader_binary_snapshot(oversized, true);
    require([refused[@"identity"][@"reason"] isEqual:@"binary-input-byte-limit"] && refused[@"payload"] == nil,
            "oversized binary input is refused before mapping and retaining payload");
}
static void liveGates()
{
    NSObject* function = linked(@"live gate source"); NSObject* p = pipeline(function);
    id cpuToken = ufr_cpp_shader_function_capture(function);
    NSObject* excludedPipeline = [NSObject new];
    CSSString* hostileString = counted(@"s"); hostileString.hostile = YES;
    CSSHostileObject* hostile = [CSSHostileObject new];
    g_source_reads = 0; g_options_reads = 0;
    for (unsigned mode = 0; mode < 2; ++mode) {
        g_test_stopping = (mode == 0); g_probeInternal = (mode == 1);
        require(ufr_cpp_shader_source_snapshot(hostileString, hostile, true) == nil, "enabled stop/internal source has no getter work");
        require(ufr_cpp_shader_function_snapshot(hostile, hostileString, hostileString, true) == nil, "enabled stop/internal function has no getter work");
        ufr_cpp_shader_library_created(hostile, hostile); ufr_cpp_shader_function_created(hostile, hostile);
        require(ufr_cpp_shader_function_identity(function) == nil && ufr_cpp_shader_function_capture(function) == nil, "enabled cached API obeys stop/internal gate");
        ufr_cpp_shader_pipeline_sources_created(excludedPipeline, @[cpuToken]);
        ufr_cpp_shader_pipeline_export(p);
    }
    g_test_stopping = false; g_probeInternal = 0;
    ufr_cpp_shader_pipeline_export(excludedPipeline); drain();
    require(g_source_reads == 0 && g_options_reads == 0 && artifacts().count == 0, "enabled excluded APIs neither associate nor export nor read getters");
    require(ufr_cpp_shader_function_identity(function) != nil, "CPU association survives excluded observations");
}
static void sameName()
{
    NSObject* a = linked(@"vertex a"); NSObject* b = linked(@"fragment b");
    NSDictionary* ia = ufr_cpp_shader_function_identity(a), *ib = ufr_cpp_shader_function_identity(b);
    require([ia[@"requestedName"] isEqual:ib[@"requestedName"]], "test has same-name actual functions");
    require(![ia[@"sourceSHA256"] isEqual:ib[@"sourceSHA256"]], "same name never selects another library's source");
    require(![ia[@"functionObject"] isEqual:ib[@"functionObject"]], "actual function objects remain distinct");
    require(ufr_cpp_shader_function_capture([NSObject new]) == nil, "new object cannot inherit a prior raw-address cache");
}
static void lifetime()
{
    __weak id weakSource, weakOptions, weakLibrary, weakFunction;
    NSObject* retainedPipeline = [NSObject new];
    @autoreleasepool {
        CSSString* source = counted(@"fragment test"); CSSOptions* actual = options();
        weakSource = source; weakOptions = actual;
        id sourceToken = ufr_cpp_shader_source_snapshot(source, actual, true);
        NSObject* library = [NSObject new]; weakLibrary = library; ufr_cpp_shader_library_created(library, sourceToken);
        id functionToken = ufr_cpp_shader_function_snapshot(library, @"xlatMtlMain", @"newFunctionWithName:", true);
        NSObject* function = [NSObject new]; weakFunction = function; ufr_cpp_shader_function_created(function, functionToken);
        source = nil; actual = nil; library = nil;
        require(weakLibrary == nil, "function CPU token does not retain actual library");
        ufr_cpp_shader_pipeline_sources_created(retainedPipeline, @[ufr_cpp_shader_function_capture(function)]);
        function = nil;
    }
    require(weakSource == nil && weakOptions == nil && weakLibrary == nil && weakFunction == nil, "pipeline token retains no source/options/GPU objects");
    ufr_cpp_shader_pipeline_export(retainedPipeline); drain();
    require(artifacts().count == 1, "pipeline can export CPU payload after resource objects die");
}
static void sourceBounds()
{
    CSSOptions* actual = options();
    NSString* longString = [@"x" stringByPaddingToLength:262145 withString:@"x" startingAtIndex:0];
    CSSString* source = counted(longString);
    id token = ufr_cpp_shader_source_snapshot(source, actual, true);
    require([token[@"identity"][@"reason"] isEqual:@"source-utf16-limit"], "oversized UTF-16 is explicitly refused");
    require(g_source_reads == 1 && g_options_reads == 0, "UTF-16 refusal precedes encoding and option getters");
    CSSString* encoded = counted(@"x"); encoded.encodingOverride = [NSMutableData dataWithLength:1048577];
    token = ufr_cpp_shader_source_snapshot(encoded, actual, true);
    require([token[@"identity"][@"reason"] isEqual:@"source-utf8-limit"] && token[@"payload"] == nil, "oversized encoded bytes refused");
    CSSString* invalid = counted(@"x"); invalid.invalidEncoding = YES;
    require([ufr_cpp_shader_source_snapshot(invalid, actual, true)[@"identity"][@"reason"] isEqual:@"source-utf8-unavailable"], "failed encoding explicit");
    CSSString* hostile = counted(@"x"); hostile.hostile = YES;
    require([ufr_cpp_shader_source_snapshot(hostile, actual, true)[@"identity"][@"reason"] isEqual:@"source-getter-exception"], "source exception contained");
    require(g_options_reads == 0, "refused sources never read options");
}
static void macrosAndNames()
{
    CSSOptions* actual = options(); NSObject* unsupported = [NSObject new];
    __weak id weakUnsupported = unsupported;
    actual.preprocessorMacros = @{@"S": [NSMutableString stringWithString:@"ok"], @"N": @3, @"BAD": unsupported, @4: @"bad-key", @"NAN": @(NAN)};
    id token = ufr_cpp_shader_source_snapshot(@"s", actual, true);
    NSDictionary* compile = token[@"identity"][@"compileOptions"];
    require([compile[@"unsupportedMacroEntries"] unsignedIntValue] == 3, "unsupported/nonfinite macros counted rather than retained");
    require([compile[@"values"][@"preprocessorMacros"] count] == 2, "only supported primitive macros copied");
    actual.preprocessorMacros = nil; unsupported = nil;
    require(weakUnsupported == nil, "unsupported macro object is not retained");
    actual.throwMacros = YES;
    token = ufr_cpp_shader_source_snapshot(@"s2", actual, true);
    require([token[@"identity"][@"compileOptions"][@"getterFailures"] containsObject:@"preprocessorMacros"], "macro exception records partial coverage");
    NSObject* library = [NSObject new]; ufr_cpp_shader_library_created(library, token);
    NSMutableString* longName = [NSMutableString stringWithCapacity:1024];
    for (unsigned i = 0; i < 1024; ++i) [longName appendString:@"n"];
    id ft = ufr_cpp_shader_function_snapshot(library, longName, @"newFunctionWithName:", true);
    [longName setString:@"mutated"];
    NSObject* function = [NSObject new]; ufr_cpp_shader_function_created(function, ft);
    NSDictionary* identity = ufr_cpp_shader_function_identity(function);
    require([identity[@"requestedNameTruncated"] boolValue] && [identity[@"requestedName"] length] <= 256, "names bounded and truncation explicit");
    require([identity[@"compileOptions"][@"status"] isEqual:@"PARTIAL"], "partial options never claim complete semantic coverage");
    id hostileOptions = ufr_cpp_shader_source_snapshot(@"hostile option getters", [CSSHostileObject new], true);
    require([hostileOptions[@"identity"][@"status"] isEqual:@"CAPTURED"] && [hostileOptions[@"identity"][@"compileOptions"][@"getterFailures"] count] > 0, "option selector exceptions contained without losing copied source");
    NSMutableDictionary* many = [NSMutableDictionary dictionary];
    for (unsigned i = 0; i < 80; ++i) many[[NSString stringWithFormat:@"KEY%u", i]] = @1;
    actual.throwMacros = NO; actual.preprocessorMacros = many;
    id capped = ufr_cpp_shader_source_snapshot(@"macro cap", actual, true);
    require([capped[@"identity"][@"compileOptions"][@"macroEntriesTruncated"] boolValue] &&
            [capped[@"identity"][@"compileOptions"][@"values"][@"preprocessorMacros"] count] <= 64, "macro capture bound and missing coverage explicit");
}
static void admissionCap()
{
    std::atomic<unsigned> captured{0}; std::vector<std::thread> threads;
    for (unsigned t = 0; t < 12; ++t) threads.emplace_back([&] {
        @autoreleasepool {
            for (unsigned i = 0; i < 100; ++i) {
                id token = ufr_cpp_shader_source_snapshot(counted(@"s"), options(), true);
                if ([token[@"identity"][@"status"] isEqual:@"CAPTURED"]) ++captured;
                ufr_cpp_shader_library_created(nil, token); // failed originals still spend source admission
            }
        }
    });
    for (auto& thread : threads) thread.join();
    require(captured == 1024, "concurrent source admissions capped at 1024 for process lifetime");
    unsigned sourceReads = g_source_reads, optionReads = g_options_reads;
    CSSString* hostile = counted(@"s"); hostile.hostile = YES;
    id token = ufr_cpp_shader_source_snapshot(hostile, [CSSHostileObject new], true);
    require([token[@"identity"][@"reason"] isEqual:@"source-admission-limit"], "source cap reason explicit");
    require(g_source_reads == sourceReads && g_options_reads == optionReads, "admission cap precedes expensive getters");
}
static void byteCap()
{
    uint64_t admitted = 0; bool refused = false;
    for (unsigned i = 0; i < 48; ++i) {
        unsigned optionReads = g_options_reads;
        id token = ufr_cpp_shader_source_snapshot(largeSource(i), options(), true);
        NSDictionary* identity = token[@"identity"];
        if ([identity[@"status"] isEqual:@"CAPTURED"]) admitted += [identity[@"retainedByteAdmission"] unsignedLongLongValue];
        else {
            require([identity[@"reason"] isEqual:@"retained-byte-limit"] && token[@"payload"] == nil, "retained-byte refusal has no payload");
            require(g_options_reads == optionReads, "payload admission refusal precedes option getters");
            refused = true;
        }
    }
    require(refused && admitted <= 32ULL * 1024 * 1024 && admitted >= 24ULL * 1024 * 1024, "process retained-byte admission is bounded");
}
static void functionCap()
{
    NSObject* library = [NSObject new];
    for (unsigned i = 0; i < 4096; ++i) {
        id token = ufr_cpp_shader_function_snapshot(library, @"same name", @"newFunctionWithName:", true);
        require(token != nil, "function admission available within process bound");
        ufr_cpp_shader_function_created(nil, token);
    }
    unsigned reads = g_source_reads;
    CSSString* hostile = counted(@"name"); hostile.hostile = YES;
    id refused = ufr_cpp_shader_function_snapshot(library, hostile, hostile, true);
    require([refused[@"identity"][@"reason"] isEqual:@"function-admission-limit"] && g_source_reads == reads, "function lifetime cap precedes name/factory getters");
    require(refused[@"identity"][@"sourceAdmissionOrdinal"] == nil, "function rejection never invents a source admission");
    NSObject* function = [NSObject new]; ufr_cpp_shader_function_created(function, refused);
    require(ufr_cpp_shader_function_identity(function) == nil, "unadmitted function is not cached");
}
static void exportCount()
{
    NSMutableArray* functions = [NSMutableArray array]; NSMutableArray* pipelines = [NSMutableArray array];
    for (unsigned i = 0; i < 34; ++i) {
        id function = linked([NSString stringWithFormat:@"source %u", i]); [functions addObject:function];
        id p = pipeline(function); [pipelines addObject:p];
        ufr_cpp_shader_pipeline_export(p); ufr_cpp_shader_pipeline_export(p);
    }
    drain(); require(artifacts().count == 32, "export deduplicates SHA and caps process at 32 sources");
    NSDictionary* last = ufr_cpp_shader_function_identity(functions.lastObject);
    require([last[@"sourceExport"][@"reason"] isEqual:@"export-sha-limit"], "export count refusal visible in metadata");
    NSDictionary* first = ufr_cpp_shader_function_identity(functions.firstObject);
    NSString* path = first[@"sourceArtifact"];
    require([path.lastPathComponent isEqual:[NSString stringWithFormat:@"ufr-cpp-shader-%d-%@.metal", getpid(), first[@"sourceSHA256"]]], "artifact name uses actual process and captured hash");
    NSData* data = [NSData dataWithContentsOfFile:path];
    require([sha(data) isEqual:first[@"sourceSHA256"]], "written immutable bytes reproduce captured SHA");
    require([first[@"sourceExport"][@"status"] isEqual:@"WRITTEN_UNVERIFIED"], "write completion is distinct from runtime verification");
}
static void exportBytes()
{
    NSMutableArray* functions = [NSMutableArray array];
    for (unsigned i = 0; i < 24; ++i) {
        id function = linked(largeSource(i)); [functions addObject:function];
        ufr_cpp_shader_pipeline_export(pipeline(function));
    }
    drain(); uint64_t bytes = 0;
    for (NSString* file in artifacts()) bytes += [[[NSFileManager defaultManager] attributesOfItemAtPath:[NSTemporaryDirectory() stringByAppendingPathComponent:file] error:nil][NSFileSize] unsignedLongLongValue];
    require(bytes <= 16ULL * 1024 * 1024 && bytes >= 12ULL * 1024 * 1024, "write admission total capped at 16 MiB");
    NSDictionary* last = ufr_cpp_shader_function_identity(functions.lastObject);
    require([last[@"sourceExport"][@"reason"] isEqual:@"export-byte-limit"], "export byte refusal visible");
}
static void queuedStop()
{
    NSObject* function = linked(@"queued source"); NSObject* p = pipeline(function);
    NSString* path = ufr_cpp_shader_function_identity(function)[@"sourceArtifact"];
    dispatch_semaphore_t entered = dispatch_semaphore_create(0), release = dispatch_semaphore_create(0);
    dispatch_async(ufr_diagnostics_queue(), ^{
        dispatch_semaphore_signal(entered);
        dispatch_semaphore_wait(release, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC));
    });
    require(dispatch_semaphore_wait(entered, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) == 0, "test owns blocked diagnostics queue");
    ufr_cpp_shader_pipeline_export(p); g_test_stopping = true;
    dispatch_semaphore_signal(release); drain();
    require(!fileExists(path), "queued source write skips after stop");
    g_test_stopping = false;
    require([ufr_cpp_shader_function_identity(function)[@"sourceExport"][@"status"] isEqual:@"SKIPPED_STOPPING"], "queued stop recorded through CPU state");
}
static void failedWrite()
{
    NSObject* function = linked(@"failure source"); NSObject* p = pipeline(function);
    NSString* path = ufr_cpp_shader_function_identity(function)[@"sourceArtifact"];
    require([[NSFileManager defaultManager] createDirectoryAtPath:path withIntermediateDirectories:NO attributes:nil error:nil], "test creates path collision");
    ufr_cpp_shader_pipeline_export(p); drain();
    NSDictionary* identity = ufr_cpp_shader_function_identity(function);
    require([identity[@"sourceExport"][@"status"] isEqual:@"FAILED"] && [identity[@"sourceExport"][@"reason"] isEqual:@"write-failed"], "atomic write error contained and reported");
    require([identity[@"status"] isEqual:@"CAPTURED"], "write failure does not invalidate CPU provenance or original result");
}

int main(int argc, const char* argv[])
{
    @autoreleasepool {
        require(argc == 2, "runner supplies one isolated process-lifetime case");
        NSString* name = [NSString stringWithUTF8String:argv[1]];
        if ([name isEqual:@"immutable"]) immutableBeforeOriginal();
        else if ([name isEqual:@"real-options"]) realOptions();
        else if ([name isEqual:@"disabled"]) disabledGates();
        else if ([name isEqual:@"live-gates"]) liveGates();
        else if ([name isEqual:@"missing-nil"]) missingAndNil();
        else if ([name isEqual:@"binary-input"]) binaryInput();
        else if ([name isEqual:@"same-name"]) sameName();
        else if ([name isEqual:@"lifetime"]) lifetime();
        else if ([name isEqual:@"source-bounds"]) sourceBounds();
        else if ([name isEqual:@"macros-names"]) macrosAndNames();
        else if ([name isEqual:@"admission-cap"]) admissionCap();
        else if ([name isEqual:@"byte-cap"]) byteCap();
        else if ([name isEqual:@"function-cap"]) functionCap();
        else if ([name isEqual:@"export-count"]) exportCount();
        else if ([name isEqual:@"export-bytes"]) exportBytes();
        else if ([name isEqual:@"queued-stop"]) queuedStop();
        else if ([name isEqual:@"failed-write"]) failedWrite();
        else require(false, "unknown test case");
        drain(); printf("PASS: %s (CPU only)\n", argv[1]);
    }
    return 0;
}
