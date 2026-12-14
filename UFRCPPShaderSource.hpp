// Shader-source capture and compile-result evidence helpers.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <mutex>
#include <unistd.h>

// Included after Foundation, objc runtime/message, and CommonCrypto imports.
// Wrappers supply the actual adjusted factory inputs and actual returned
// objects. This header installs no hook and creates or queries no GPU resource.
#define UFR_CPP_SHADER_SOURCE_API 1
#define UFR_CPP_SHADER_BINARY_API 1
static dispatch_queue_t ufr_diagnostics_queue(void);
static constexpr unsigned UFRCPPShaderMaxSources = 1024;
static constexpr unsigned UFRCPPShaderMaxFunctions = 4096;
static constexpr NSUInteger UFRCPPShaderMaxUTF16 = 262144;
static constexpr NSUInteger UFRCPPShaderMaxUTF8 = 1024 * 1024;
static constexpr uint64_t UFRCPPShaderMaxRetainedBytes = 32ULL * 1024 * 1024;
static constexpr unsigned UFRCPPShaderMaxExports = 32;
static constexpr uint64_t UFRCPPShaderMaxExportBytes = 16ULL * 1024 * 1024;
static constexpr NSUInteger UFRCPPShaderMaxMacros = 64;
static constexpr NSUInteger UFRCPPShaderMaxName = 256;
static char g_ufr_cpp_shader_library_key, g_ufr_cpp_shader_function_key, g_ufr_cpp_shader_pipeline_key;
static std::atomic<bool> g_ufr_cpp_shader_active{false};
static std::atomic<unsigned> g_ufr_cpp_shader_sources{0}, g_ufr_cpp_shader_functions{0};
static std::atomic<uint64_t> g_ufr_cpp_shader_retained_bytes{0};
static std::atomic<bool> g_ufr_cpp_shader_source_consumed[UFRCPPShaderMaxSources]{};
static std::atomic<bool> g_ufr_cpp_shader_function_consumed[UFRCPPShaderMaxFunctions]{};

static bool ufr_cpp_shader_gate()
{ return !g_probeInternal && !ufr_runtime_stopping() && g_ufr_cpp_shader_active.load(std::memory_order_acquire); }
static unsigned ufr_cpp_shader_admit(std::atomic<unsigned>& counter, unsigned limit)
{
    unsigned count = counter.load(std::memory_order_relaxed);
    do { if (count >= limit) return 0; }
    while (!counter.compare_exchange_weak(count, count + 1, std::memory_order_relaxed));
    return count + 1;
}
static bool ufr_cpp_shader_bytes(uint64_t amount)
{
    uint64_t count = g_ufr_cpp_shader_retained_bytes.load(std::memory_order_relaxed);
    do { if (amount > UFRCPPShaderMaxRetainedBytes - count) return false; }
    while (!g_ufr_cpp_shader_retained_bytes.compare_exchange_weak(count, count + amount, std::memory_order_relaxed));
    return true; // Admissions, including failed originals, are never refunded.
}
static std::mutex& ufr_cpp_shader_association_mutex()
{
    // Deliberately process-lifetime, like the root diagnostics queue. No static
    // C++/Objective-C owner is destroyed during Unity's concurrent termination.
    static auto* mutex = new std::mutex;
    return *mutex;
}
static NSString* ufr_cpp_shader_pointer(id object)
{ return [NSString stringWithFormat:@"0x%llx", (unsigned long long)(uintptr_t)(__bridge void*)object]; }
static NSDictionary* ufr_cpp_shader_limits()
{
    return @{@"sourceAdmissions": @(UFRCPPShaderMaxSources), @"functionAdmissions": @(UFRCPPShaderMaxFunctions),
             @"sourceUTF16": @(UFRCPPShaderMaxUTF16), @"sourceUTF8": @(UFRCPPShaderMaxUTF8),
             @"retainedByteAdmissions": @(UFRCPPShaderMaxRetainedBytes), @"exportUniqueSHA": @(UFRCPPShaderMaxExports),
             @"exportBytes": @(UFRCPPShaderMaxExportBytes), @"coverage": @"bounded; all shaders are not covered"};
}
static NSDictionary* ufr_cpp_shader_token(NSString* kind, unsigned ordinal, NSDictionary* identity, NSData* payload)
{
    NSMutableDictionary* token = [@{@"schema": @"ufr.cpp-shader-token.v1", @"kind": kind,
                                     @"ordinal": @(ordinal), @"identity": identity} mutableCopy];
    if (payload) token[@"payload"] = payload;
    return [token copy];
}
static bool ufr_cpp_shader_token_is(id token, NSString* kind)
{
    return [token isKindOfClass:[NSDictionary class]] && [token[@"schema"] isEqual:@"ufr.cpp-shader-token.v1"] &&
           [token[@"kind"] isEqual:kind] && [token[@"identity"] isKindOfClass:[NSDictionary class]];
}
static id ufr_cpp_shader_unknown(NSString* kind, unsigned ordinal, NSString* reason)
{
    bool source = [kind isEqual:@"source"];
    NSMutableDictionary* identity = [@{@"schema": @"ufr.cpp-shader-source.v1", @"status": @"UNKNOWN", @"reason": reason,
        @"boundary": source ? @"before-original-library-source-factory" : @"UNKNOWN",
        @"gpuSemantics": @"UNVERIFIED", @"limits": ufr_cpp_shader_limits()} mutableCopy];
    identity[source ? @"sourceAdmissionOrdinal" : @"functionAdmissionOrdinal"] = @(ordinal);
    if (!source) identity[@"functionBoundary"] = @"before-original-function-factory";
    return ufr_cpp_shader_token(kind, ordinal, [identity copy], nil);
}

// Construct concrete immutable strings; NSString/NSNumber subclass copy may
// return self, so it must never carry a mutable or resource-owning input forward.
static NSString* ufr_cpp_shader_string(id value, NSUInteger limit, bool* truncated = nullptr)
{
    if (![value isKindOfClass:[NSString class]] || limit > 4096) return nil;
    NSUInteger full = [(NSString*)value length], length = std::min(full, limit);
    if (truncated) *truncated = full > length;
    if (length && length < full) {
        unichar end = [(NSString*)value characterAtIndex:length - 1];
        if (end >= 0xD800 && end <= 0xDBFF) --length;
    }
    unichar buffer[4096];
    [(NSString*)value getCharacters:buffer range:NSMakeRange(0, length)];
    return [[NSString alloc] initWithCharacters:buffer length:length];
}
static NSNumber* ufr_cpp_shader_number(NSNumber* value)
{
    if ([value isKindOfClass:[NSDecimalNumber class]]) {
        NSDecimal decimal = value.decimalValue;
        return NSDecimalIsNotANumber(&decimal) ? nil : [NSDecimalNumber decimalNumberWithDecimal:decimal];
    }
    const char* type = value.objCType;
    if (!type) return nil;
    switch (*type) {
        case 'B': return @([value boolValue]);
        case 'c': case 's': case 'i': case 'l': case 'q': return @([value longLongValue]);
        case 'C': case 'S': case 'I': case 'L': case 'Q': return @([value unsignedLongLongValue]);
        case 'f': case 'd': {
            double number = [value doubleValue]; return std::isfinite(number) ? @(number) : nil;
        }
        default: return nil;
    }
}
static NSDictionary* ufr_cpp_shader_options(id actual)
{
    if (!actual) return @{@"status": @"NIL_ARGUMENT", @"values": @{},
                           @"coverage": @"nil factory argument captured; effective compiler defaults unknown"};
    NSMutableDictionary* values = [NSMutableDictionary dictionary];
    NSMutableArray* missing = [NSMutableArray array], *failures = [NSMutableArray array];
    const char* boolFields[] = {"fastMathEnabled", "preserveInvariance", "allowReferencingUndefinedSymbols", "enableLogging"};
    const char* integerFields[] = {"languageVersion", "libraryType", "optimizationLevel", "compileSymbolVisibility",
        "maxTotalThreadsPerThreadgroup", "mathMode", "mathFloatingPointFunctions", "floatingPointConversionRoundingMode"};
    for (unsigned group = 0; group < 2; ++group) {
        unsigned count = group ? 8 : 4;
        for (unsigned i = 0; i < count; ++i) {
            const char* spelling = group ? integerFields[i] : boolFields[i];
            NSString* field = [NSString stringWithUTF8String:spelling]; SEL selector = sel_registerName(spelling);
            @try {
                if (![actual respondsToSelector:selector]) { [missing addObject:field]; continue; }
                values[field] = group ? @(((NSUInteger(*)(id, SEL))objc_msgSend)(actual, selector)) :
                    @(((BOOL(*)(id, SEL))objc_msgSend)(actual, selector));
            } @catch (NSException*) { [failures addObject:field]; }
        }
    }
    bool installTruncated = false;
    @try {
        SEL selector = sel_registerName("installName");
        if ([actual respondsToSelector:selector]) {
            id install = ((id(*)(id, SEL))objc_msgSend)(actual, selector);
            NSString* copied = ufr_cpp_shader_string(install, 4096, &installTruncated);
            if (!install || copied) values[@"installName"] = copied ?: (id)[NSNull null];
            else [failures addObject:@"installName-unsupported-type"];
        } else [missing addObject:@"installName"];
    } @catch (NSException*) { [failures addObject:@"installName"]; }
    NSUInteger unsupported = 0, stringRefusals = 0; bool macroLimit = false;
    @try {
        if (![actual respondsToSelector:@selector(preprocessorMacros)]) [missing addObject:@"preprocessorMacros"];
        else {
            id macros = ((id(*)(id, SEL))objc_msgSend)(actual, @selector(preprocessorMacros));
            if (!macros) values[@"preprocessorMacros"] = [NSNull null];
            else if (![macros isKindOfClass:[NSDictionary class]]) [failures addObject:@"preprocessorMacros-unsupported-type"];
            else {
                NSMutableDictionary* copied = [NSMutableDictionary dictionary]; NSUInteger visited = 0;
                for (id key in (NSDictionary*)macros) {
                    if (visited++ >= UFRCPPShaderMaxMacros) { macroLimit = true; break; }
                    @try {
                        bool keyTruncated = false, valueTruncated = false;
                        NSString* copiedKey = ufr_cpp_shader_string(key, 256, &keyTruncated);
                        if (!copiedKey || keyTruncated) { ++unsupported; if (keyTruncated) ++stringRefusals; continue; }
                        id original = macros[key], primitive = nil;
                        if ([original isKindOfClass:[NSString class]]) primitive = ufr_cpp_shader_string(original, 4096, &valueTruncated);
                        else if ([original isKindOfClass:[NSNumber class]]) primitive = ufr_cpp_shader_number(original);
                        if (!primitive || valueTruncated) { ++unsupported; if (valueTruncated) ++stringRefusals; continue; }
                        copied[copiedKey] = primitive;
                    } @catch (NSException*) { ++unsupported; }
                }
                values[@"preprocessorMacros"] = [copied copy];
            }
        }
    } @catch (NSException*) { [failures addObject:@"preprocessorMacros"]; }
    return @{@"status": @"PARTIAL", @"values": [values copy], @"unsupportedGetters": [missing copy],
             @"getterFailures": [failures copy], @"unsupportedMacroEntries": @(unsupported),
             @"macroStringsRefused": @(stringRefusals), @"macroEntriesTruncated": @(macroLimit),
             @"installNameTruncated": @(installTruncated), @"macroEntryLimit": @(UFRCPPShaderMaxMacros),
             @"unqueriedFields": @[@"libraries", @"requiredThreadsPerThreadgroup"],
             @"coverage": @"public cached primitive inputs only; resource arrays/struct field and unsupported types remain unknown"};
}
static NSString* ufr_cpp_shader_hash(NSData* bytes)
{
    unsigned char digest[CC_SHA256_DIGEST_LENGTH]; CC_SHA256(bytes.bytes, (CC_LONG)bytes.length, digest);
    char hex[CC_SHA256_DIGEST_LENGTH * 2 + 1];
    for (unsigned i = 0; i < CC_SHA256_DIGEST_LENGTH; ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    return [NSString stringWithUTF8String:hex];
}
static id ufr_cpp_shader_source_snapshot(NSString* source, id actualOptions, bool requested)
{
    if (!requested || g_probeInternal || ufr_runtime_stopping()) return nil;
    g_ufr_cpp_shader_active.store(true, std::memory_order_release);
    unsigned ordinal = ufr_cpp_shader_admit(g_ufr_cpp_shader_sources, UFRCPPShaderMaxSources);
    UFRProbeScope internal;
    @try {
        if (!ordinal) return ufr_cpp_shader_unknown(@"source", 0, @"source-admission-limit");
        if (g_ufr_cpp_shader_retained_bytes.load(std::memory_order_relaxed) >= UFRCPPShaderMaxRetainedBytes)
            return ufr_cpp_shader_unknown(@"source", ordinal, @"retained-byte-limit");
        if (![source isKindOfClass:[NSString class]]) return ufr_cpp_shader_unknown(@"source", ordinal, @"source-unsupported-or-nil");
        NSUInteger utf16 = source.length;
        if (utf16 > UFRCPPShaderMaxUTF16) return ufr_cpp_shader_unknown(@"source", ordinal, @"source-utf16-limit");
        NSData* encoded = [source dataUsingEncoding:NSUTF8StringEncoding allowLossyConversion:NO];
        if (!encoded) return ufr_cpp_shader_unknown(@"source", ordinal, @"source-utf8-unavailable");
        NSUInteger count = encoded.length;
        if (count > UFRCPPShaderMaxUTF8) return ufr_cpp_shader_unknown(@"source", ordinal, @"source-utf8-limit");
        if (!ufr_cpp_shader_bytes(count)) return ufr_cpp_shader_unknown(@"source", ordinal, @"retained-byte-limit");
        NSData* payload = [[NSData alloc] initWithBytes:encoded.bytes length:count];
        if (ufr_runtime_stopping()) return nil;
        NSDictionary* compileOptions = ufr_cpp_shader_options(actualOptions);
        NSString* hash = ufr_cpp_shader_hash(payload);
        NSString* artifact = [NSTemporaryDirectory() stringByAppendingPathComponent:
            [NSString stringWithFormat:@"ufr-cpp-shader-%d-%@.metal", getpid(), hash]];
        NSMutableDictionary* identity = [@{@"schema": @"ufr.cpp-shader-source.v1", @"status": @"CAPTURED",
            @"sourceAdmissionOrdinal": @(ordinal), @"boundary": @"before-original-library-source-factory",
            @"sourceSHA256": hash, @"sourceByteCount": @(count), @"sourceUTF16Count": @(utf16),
            @"sourceObject": ufr_cpp_shader_pointer(source),
            @"optionsObject": actualOptions ? ufr_cpp_shader_pointer(actualOptions) : (id)[NSNull null],
            @"compileOptions": compileOptions, @"sourceArtifact": artifact, @"sourceArtifactState": @"suggested-unverified",
            @"gpuSemantics": @"UNVERIFIED", @"scope": @"CPU factory inputs and actual returned-object associations; GPU execution and quality unverified",
            @"limits": ufr_cpp_shader_limits()} mutableCopy];
        // Charge copied UTF-8 payload plus serialized primitive metadata and a
        // fixed margin. This is an admission budget, not an allocator/RSS claim;
        // Objective-C bookkeeping is additionally bounded by lifetime counts.
        NSData* metadata = [NSJSONSerialization dataWithJSONObject:identity options:0 error:nil];
        uint64_t charge = metadata.length + 64;
        if (!metadata || !ufr_cpp_shader_bytes(charge)) return ufr_cpp_shader_unknown(@"source", ordinal, @"retained-byte-limit");
        identity[@"retainedByteAdmission"] = @(count + charge);
        if (ufr_runtime_stopping()) return nil;
        return ufr_cpp_shader_token(@"source", ordinal, [identity copy], payload);
    } @catch (NSException*) { return ufr_cpp_shader_unknown(@"source", ordinal, @"source-getter-exception"); }
}
static void ufr_cpp_shader_library_created(id actualLibrary, id token)
{
    if (!actualLibrary || !token || !ufr_cpp_shader_gate()) return;
    UFRProbeScope internal;
    @try {
        if (!ufr_cpp_shader_token_is(token, @"source")) return;
        unsigned ordinal = [token[@"ordinal"] unsignedIntValue];
        if (!ordinal || ordinal > UFRCPPShaderMaxSources || g_ufr_cpp_shader_source_consumed[ordinal - 1].exchange(true)) return;
        std::lock_guard<std::mutex> lock(ufr_cpp_shader_association_mutex());
        if (ufr_runtime_stopping() || objc_getAssociatedObject(actualLibrary, &g_ufr_cpp_shader_library_key)) return;
        NSMutableDictionary* identity = [token[@"identity"] mutableCopy]; identity[@"libraryObject"] = ufr_cpp_shader_pointer(actualLibrary);
        id associated = ufr_cpp_shader_token(@"library", ordinal, [identity copy], token[@"payload"]);
        if (!ufr_runtime_stopping()) objc_setAssociatedObject(actualLibrary, &g_ufr_cpp_shader_library_key, associated, OBJC_ASSOCIATION_RETAIN);
    } @catch (NSException*) {} // Never change the real original result/error.
}
// Capture the actual immutable dispatch-data input only on the explicit source
// research launch. A binary is not MSL source and keeps UNKNOWN shader semantics.
static id ufr_cpp_shader_binary_snapshot(dispatch_data_t input, bool requested)
{
    if (!requested || g_probeInternal || ufr_runtime_stopping()) return nil;
    g_ufr_cpp_shader_active.store(true, std::memory_order_release);
    unsigned ordinal = ufr_cpp_shader_admit(g_ufr_cpp_shader_sources, UFRCPPShaderMaxSources);
    UFRProbeScope internal;
    const auto unknown = [&](NSString* reason) {
        return ufr_cpp_shader_token(@"source", ordinal, @{@"schema": @"ufr.cpp-shader-source.v1", @"status": @"UNKNOWN",
            @"reason": reason, @"boundary": @"before-original-library-data-factory", @"libraryFactory": @"newLibraryWithData:error:",
            @"inputKind": @"METALLIB_BYTES", @"binaryAdmissionOrdinal": @(ordinal), @"gpuSemantics": @"UNVERIFIED",
            @"limits": ufr_cpp_shader_limits()}, nil);
    };
    @try {
        if (!ordinal) return unknown(@"source-admission-limit");
        if (!input) return unknown(@"binary-input-nil");
        size_t size = dispatch_data_get_size(input);
        if (!size || size > UFRCPPShaderMaxUTF8) return unknown(@"binary-input-byte-limit");
        if (!ufr_cpp_shader_bytes(size)) return unknown(@"retained-byte-limit");
        const void* mapped = nullptr; size_t mappedSize = 0;
        dispatch_data_t mapping __attribute__((objc_precise_lifetime)) = dispatch_data_create_map(input, &mapped, &mappedSize);
        if (!mapping || !mapped || mappedSize != size) return unknown(@"binary-input-map-failed");
        NSData* payload = [[NSData alloc] initWithBytes:mapped length:size];
        NSString* hash = ufr_cpp_shader_hash(payload);
        NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:
            [NSString stringWithFormat:@"ufr-cpp-shader-%d-%@.metallib", getpid(), hash]];
        NSDictionary* identity = @{@"schema": @"ufr.cpp-shader-source.v1", @"status": @"UNKNOWN", @"reason": @"library-binary-input",
            @"boundary": @"before-original-library-data-factory", @"libraryFactory": @"newLibraryWithData:error:",
            @"inputKind": @"METALLIB_BYTES", @"binaryAdmissionOrdinal": @(ordinal), @"binaryInputByteCount": @(size),
            @"binaryInputSHA256": hash, @"binaryArtifact": path, @"binaryArtifactState": @"suggested-unverified",
            @"gpuSemantics": @"UNVERIFIED", @"scope": @"actual input bytes; MSL source and GPU semantics unknown",
            @"limits": ufr_cpp_shader_limits()};
        NSData* metadata = [NSJSONSerialization dataWithJSONObject:identity options:0 error:nil];
        if (!metadata || !ufr_cpp_shader_bytes(metadata.length + 64)) return unknown(@"retained-byte-limit");
        if (ufr_runtime_stopping()) return nil;
        return ufr_cpp_shader_token(@"source", ordinal, identity, payload);
    } @catch (NSException*) { return unknown(@"binary-input-exception"); }
}
static id ufr_cpp_shader_function_snapshot(id actualLibrary, NSString* requestedName, NSString* factory, bool requested)
{
    if (!requested || !factory || g_probeInternal || ufr_runtime_stopping()) return nil;
    g_ufr_cpp_shader_active.store(true, std::memory_order_release);
    unsigned ordinal = ufr_cpp_shader_admit(g_ufr_cpp_shader_functions, UFRCPPShaderMaxFunctions);
    UFRProbeScope internal;
    @try {
        if (!ordinal) return ufr_cpp_shader_unknown(@"function-request", 0, @"function-admission-limit");
        bool nameTruncated = false, factoryTruncated = false;
        NSString* name = ufr_cpp_shader_string(requestedName, UFRCPPShaderMaxName, &nameTruncated);
        NSString* copiedFactory = ufr_cpp_shader_string(factory, 128, &factoryTruncated);
        if (!copiedFactory.length) return nil;
        id libraryToken = actualLibrary ? objc_getAssociatedObject(actualLibrary, &g_ufr_cpp_shader_library_key) : nil;
        bool linked = ufr_cpp_shader_token_is(libraryToken, @"library");
        NSMutableDictionary* identity = linked ? [libraryToken[@"identity"] mutableCopy] :
            [@{@"schema": @"ufr.cpp-shader-source.v1", @"status": @"UNKNOWN", @"reason": @"library-provenance-missing",
               @"boundary": @"before-original-library-source-factory", @"gpuSemantics": @"UNVERIFIED", @"limits": ufr_cpp_shader_limits()} mutableCopy];
        identity[@"libraryObject"] = actualLibrary ? ufr_cpp_shader_pointer(actualLibrary) : (id)[NSNull null];
        identity[@"functionAdmissionOrdinal"] = @(ordinal); identity[@"functionBoundary"] = @"before-original-function-factory";
        identity[@"requestedName"] = name ?: (id)[NSNull null]; identity[@"requestedNameKnown"] = @(name != nil);
        identity[@"requestedNameTruncated"] = @(nameTruncated); identity[@"factory"] = copiedFactory;
        identity[@"factoryTruncated"] = @(factoryTruncated);
        NSData* metadata = [NSJSONSerialization dataWithJSONObject:identity options:0 error:nil];
        if (!metadata || !ufr_cpp_shader_bytes(metadata.length + 64)) return ufr_cpp_shader_unknown(@"function-request", ordinal, @"retained-byte-limit");
        if (ufr_runtime_stopping()) return nil;
        return ufr_cpp_shader_token(@"function-request", ordinal, [identity copy], linked ? libraryToken[@"payload"] : nil);
    } @catch (NSException*) { return ufr_cpp_shader_unknown(@"function-request", ordinal, @"function-input-exception"); }
}
static void ufr_cpp_shader_function_created(id actualFunction, id token)
{
    if (!actualFunction || !token || !ufr_cpp_shader_gate()) return;
    UFRProbeScope internal;
    @try {
        if (!ufr_cpp_shader_token_is(token, @"function-request")) return;
        unsigned ordinal = [token[@"ordinal"] unsignedIntValue];
        if (!ordinal || ordinal > UFRCPPShaderMaxFunctions || g_ufr_cpp_shader_function_consumed[ordinal - 1].exchange(true)) return;
        std::lock_guard<std::mutex> lock(ufr_cpp_shader_association_mutex());
        if (ufr_runtime_stopping() || objc_getAssociatedObject(actualFunction, &g_ufr_cpp_shader_function_key)) return;
        NSMutableDictionary* identity = [token[@"identity"] mutableCopy]; identity[@"functionObject"] = ufr_cpp_shader_pointer(actualFunction);
        id associated = ufr_cpp_shader_token(@"function", ordinal, [identity copy], token[@"payload"]);
        if (!ufr_runtime_stopping()) objc_setAssociatedObject(actualFunction, &g_ufr_cpp_shader_function_key, associated, OBJC_ASSOCIATION_RETAIN);
    } @catch (NSException*) {}
}

enum UFRCPPShaderWriteStatus : unsigned { UFRCPPShaderQueued = 1, UFRCPPShaderWritten, UFRCPPShaderFailed, UFRCPPShaderStopped, UFRCPPShaderException };
struct UFRCPPShaderExports {
    std::mutex mutex;
    __strong NSMutableDictionary* receipts = [NSMutableDictionary dictionary];
    unsigned admitted = 0;
    uint64_t bytes = 0;
    std::atomic<unsigned> status[UFRCPPShaderMaxExports]{};
};
static std::atomic<UFRCPPShaderExports*> g_ufr_cpp_shader_exports{nullptr};
static UFRCPPShaderExports* ufr_cpp_shader_export_state()
{
    auto* state = g_ufr_cpp_shader_exports.load(std::memory_order_acquire);
    if (state) return state;
    std::lock_guard<std::mutex> lock(ufr_cpp_shader_association_mutex());
    state = g_ufr_cpp_shader_exports.load(std::memory_order_relaxed);
    if (!state && !ufr_runtime_stopping()) {
        state = new UFRCPPShaderExports;
        g_ufr_cpp_shader_exports.store(state, std::memory_order_release);
    }
    return state; // Process-lifetime CPU metadata only; no destructor is registered.
}
static NSDictionary* ufr_cpp_shader_export_identity(NSString* hash)
{
    auto* state = g_ufr_cpp_shader_exports.load(std::memory_order_acquire);
    if (!state || !hash) return @{@"status": @"UNOBSERVED", @"reason": @"pipeline-export-not-observed"};
    std::lock_guard<std::mutex> lock(state->mutex);
    NSDictionary* receipt = state->receipts[hash];
    if (!receipt) return @{@"status": @"UNOBSERVED", @"reason": @"pipeline-export-not-observed"};
    unsigned ordinal = [receipt[@"exportOrdinal"] unsignedIntValue];
    if (!ordinal) return receipt;
    switch (state->status[ordinal - 1].load(std::memory_order_acquire)) {
        case UFRCPPShaderWritten: return @{@"status": @"WRITTEN_UNVERIFIED", @"reason": @"atomic-write-completed; runtime hash and GPU semantics unverified", @"exportOrdinal": @(ordinal)};
        case UFRCPPShaderFailed: return @{@"status": @"FAILED", @"reason": @"write-failed", @"exportOrdinal": @(ordinal)};
        case UFRCPPShaderStopped: return @{@"status": @"SKIPPED_STOPPING", @"reason": @"queued-write-stopping", @"exportOrdinal": @(ordinal)};
        case UFRCPPShaderException: return @{@"status": @"FAILED", @"reason": @"write-exception", @"exportOrdinal": @(ordinal)};
        default: return @{@"status": @"QUEUED", @"reason": @"file-success-unverified", @"exportOrdinal": @(ordinal)};
    }
}
static NSDictionary* ufr_cpp_shader_function_identity(id actualFunction)
{
    if (!actualFunction || !ufr_cpp_shader_gate()) return nil;
    UFRProbeScope internal;
    @try {
        id token = objc_getAssociatedObject(actualFunction, &g_ufr_cpp_shader_function_key);
        if (!ufr_cpp_shader_token_is(token, @"function")) return nil;
        NSMutableDictionary* identity = [token[@"identity"] mutableCopy];
        identity[@"sourceExport"] = ufr_cpp_shader_export_identity(identity[@"sourceSHA256"]);
        if (identity[@"binaryInputSHA256"]) identity[@"binaryExport"] = ufr_cpp_shader_export_identity(identity[@"binaryInputSHA256"]);
        return [identity copy]; // Never return payload or call a GPU object's getter.
    } @catch (NSException*) { return nil; }
}
static id ufr_cpp_shader_function_capture(id actualFunction)
{
    if (!actualFunction || !ufr_cpp_shader_gate()) return nil;
    UFRProbeScope internal;
    @try {
        id token = objc_getAssociatedObject(actualFunction, &g_ufr_cpp_shader_function_key);
        return ufr_cpp_shader_token_is(token, @"function") ? token : nil;
    } @catch (NSException*) { return nil; }
}
static void ufr_cpp_shader_pipeline_sources_created(id actualPipeline, NSArray* tokens)
{
    if (!actualPipeline || !tokens || !ufr_cpp_shader_gate()) return;
    UFRProbeScope internal;
    @try {
        if (![tokens isKindOfClass:[NSArray class]]) return;
        NSMutableArray* accepted = [NSMutableArray arrayWithCapacity:2]; bool any = false;
        for (NSUInteger i = 0; i < std::min<NSUInteger>(tokens.count, 2); ++i) {
            id token = tokens[i]; bool valid = ufr_cpp_shader_token_is(token, @"function");
            [accepted addObject:valid ? token : (id)[NSNull null]]; any |= valid;
        }
        if (!any) return;
        std::lock_guard<std::mutex> lock(ufr_cpp_shader_association_mutex());
        if (!ufr_runtime_stopping() && !objc_getAssociatedObject(actualPipeline, &g_ufr_cpp_shader_pipeline_key))
            objc_setAssociatedObject(actualPipeline, &g_ufr_cpp_shader_pipeline_key, [accepted copy], OBJC_ASSOCIATION_RETAIN);
    } @catch (NSException*) {}
}
static void ufr_cpp_shader_pipeline_export(id actualPipeline)
{
    if (!actualPipeline || !ufr_cpp_shader_gate()) return;
    UFRProbeScope internal;
    @try {
        NSArray* tokens = objc_getAssociatedObject(actualPipeline, &g_ufr_cpp_shader_pipeline_key);
        if (![tokens isKindOfClass:[NSArray class]]) return;
        for (id token in tokens) {
            if (!ufr_cpp_shader_token_is(token, @"function")) continue;
            NSDictionary* identity = token[@"identity"]; NSData* payload = token[@"payload"];
            NSString* hash = identity[@"sourceSHA256"] ?: identity[@"binaryInputSHA256"];
            NSString* path = identity[@"sourceArtifact"] ?: identity[@"binaryArtifact"];
            if (![payload isKindOfClass:[NSData class]] || ![hash isKindOfClass:[NSString class]] || ![path isKindOfClass:[NSString class]]) continue;
            if (ufr_runtime_stopping()) return;
            auto* state = ufr_cpp_shader_export_state(); if (!state) return;
            unsigned ordinal = 0;
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                if (ufr_runtime_stopping() || state->receipts[hash]) continue;
                NSString* refused = nil;
                if (state->admitted >= UFRCPPShaderMaxExports) refused = @"export-sha-limit";
                else if (payload.length > UFRCPPShaderMaxExportBytes - state->bytes) refused = @"export-byte-limit";
                if (state->receipts.count >= UFRCPPShaderMaxSources) continue;
                if (refused) { state->receipts[hash] = @{@"status": @"REFUSED", @"reason": refused}; continue; }
                ordinal = ++state->admitted; state->bytes += payload.length;
                state->status[ordinal - 1].store(UFRCPPShaderQueued, std::memory_order_release);
                state->receipts[hash] = @{@"status": @"QUEUED", @"exportOrdinal": @(ordinal)};
            }
            if (ufr_runtime_stopping()) { state->status[ordinal - 1].store(UFRCPPShaderStopped); return; }
            // The block retains immutable CPU bytes/path only, never the actual
            // pipeline, function, library, source NSString, or compile options.
            dispatch_async(ufr_diagnostics_queue(), ^{
                if (ufr_runtime_stopping() || g_probeInternal) {
                    state->status[ordinal - 1].store(UFRCPPShaderStopped, std::memory_order_release); return;
                }
                UFRProbeScope writeScope;
                @autoreleasepool { @try {
                    if (ufr_runtime_stopping()) { state->status[ordinal - 1].store(UFRCPPShaderStopped, std::memory_order_release); return; }
                    BOOL saved = [payload writeToFile:path options:NSDataWritingAtomic error:nil];
                    state->status[ordinal - 1].store(saved ? UFRCPPShaderWritten : UFRCPPShaderFailed, std::memory_order_release);
                } @catch (NSException*) { state->status[ordinal - 1].store(UFRCPPShaderException, std::memory_order_release); } }
            });
        }
    } @catch (NSException*) {}
}
