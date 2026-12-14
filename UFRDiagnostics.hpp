// Runtime diagnostics, status snapshots, and bounded evidence output.
#pragma once
#include "UFRMemorySnapshot.hpp"

#ifndef UFR_BUILD_SOURCE_SHA
#define UFR_BUILD_SOURCE_SHA "unrecorded"
#endif

static NSString* ufr_disk_sha256(NSString* path)
{
    FILE* file = fopen(path.fileSystemRepresentation, "rb");
    if (!file) return @"unreadable";
    CC_SHA256_CTX context;
    CC_SHA256_Init(&context);
    std::vector<uint8_t> buffer(262144);
    size_t length;
    while ((length = fread(buffer.data(), 1, buffer.size(), file)) != 0)
        CC_SHA256_Update(&context, buffer.data(), (CC_LONG)length);
    bool failed = ferror(file);
    fclose(file);
    if (failed) return @"read-error";
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256_Final(digest, &context);
    char hex[CC_SHA256_DIGEST_LENGTH * 2 + 1];
    for (unsigned i = 0; i < sizeof(digest); ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    return [NSString stringWithUTF8String:hex];
}

static void ufr_bundle_version(NSString* path, const char* label)
{
    NSDictionary* info = [NSDictionary dictionaryWithContentsOfFile:[path stringByAppendingPathComponent:@"Info.plist"]];
    ULog("[BASELINE] %s version=%s build=%s", label,
        [[info[@"CFBundleShortVersionString"] description] UTF8String] ?: "unknown",
        [[info[@"CFBundleVersion"] description] UTF8String] ?: "unknown");
}

static void ufr_log_baseline(void)
{
    UFRProbeScope internal;
    NSBundle* game = [NSBundle mainBundle];
    ULog("[BASELINE] bundle=%s version=%s build=%s", game.bundleIdentifier.UTF8String ?: "unknown",
        [[game objectForInfoDictionaryKey:@"CFBundleShortVersionString"] description].UTF8String ?: "unknown",
        [[game objectForInfoDictionaryKey:@"CFBundleVersion"] description].UTF8String ?: "unknown");
    ULog("[BASELINE] OS=%s", [NSProcessInfo processInfo].operatingSystemVersionString.UTF8String);
    for (const char* key : {"kern.osversion", "kern.osproductversion", "hw.machine", "hw.model", "hw.target", "hw.product"}) {
        char value[256] = {};
        size_t size = sizeof(value) - 1;
        if (sysctlbyname(key, value, &size, nullptr, 0) == 0)
            ULog("[BASELINE] %s=%s", key, value);
    }
    NSProcessInfo* process = [NSProcessInfo processInfo];
    for (const char* name : {"isiOSAppOnMac", "isMacCatalystApp"}) {
        SEL selector = sel_registerName(name);
        if ([process respondsToSelector:selector])
            ULog("[BASELINE] %s=%s", name, ((BOOL(*)(id, SEL))objc_msgSend)(process, selector) ? "YES" : "NO");
    }
    Dl_info image = {};
    if (dladdr((void*)ufr_log_baseline, &image) && image.dli_fname) {
        NSString* path = [NSString stringWithUTF8String:image.dli_fname];
        ULog("[BASELINE] plugin=%s diskSHA256=pending-async", image.dli_fname);
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 4LL * NSEC_PER_SEC),
                       dispatch_get_global_queue(QOS_CLASS_BACKGROUND, 0), ^{
            if (ufr_runtime_stopping()) return;
            @autoreleasepool {
                ULog("[BASELINE] plugin=%s diskSHA256=%s",
                     path.fileSystemRepresentation, ufr_disk_sha256(path).UTF8String);
            }
        });
    }
    ULog("[BASELINE] sourceSHA256=%s", UFR_BUILD_SOURCE_SHA);
    ULog("[BASELINE] observeOnly=%d RT=%d force=%d trace=%d code=%d Metal=%d FPS=%d vSync=%d capture=%d",
         cfg_observe(), cfg_rt(), cfg_rt_force(), cfg_rt_trace(), cfg_rt_code(), cfg_mtl(), cfg_fps(), cfg_vsync(), cfg_capture());
    ULog("[BASELINE] RT query MSL upgrade=%d failedShaderDump=%d", cfg_rt_msl(), cfg_integer("UFR_SHADER_DUMP", 0, 0, 1));
    ULog("[BASELINE] DualSense game feedback=%d gain=%.2f", cfg_hid(), cfg_number("UFR_HID_GAIN", .6, 0, 1));
    ULog("[BASELINE] texture mode=%d force=%d code=%d all=%d budgetFloorMB=%.0f",
         cfg_texture(), cfg_texture_force(), cfg_texture_code(), cfg_texture_all(), cfg_texture_budget());
    ULog("[BASELINE] quality mode=%d force=%d desktop=%d",
         cfg_quality(), cfg_quality_force(), cfg_desktop_force());
    ULog("[BASELINE] precision mode=%d force=%d minScale=1.0 dynamicResolution=blocked upscalers=disabled",
         cfg_precision(), cfg_precision_force());
    if (cfg_integer("UFR_RT_NATIVE_CAP", 0, 0, 1))
        ULog("[RT] UFR_RT_NATIVE_CAP ignored: runtime byte override retired; use boot.config metal-allow-ray-tracing for device initialization");
    NSString* config = getenv("UFR_CONFIG") ? [NSString stringWithUTF8String:getenv("UFR_CONFIG")]
        : [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-config.json"];
    if ([[NSFileManager defaultManager] fileExistsAtPath:config]) {
        NSData* data = [NSData dataWithContentsOfFile:config];
        NSError* error = nil;
        id settings = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:&error] : nil;
        ULog("[BASELINE] config=%s status=%s", config.fileSystemRepresentation,
             [settings isKindOfClass:[NSDictionary class]] ? "loaded (environment overrides)" : "invalid; defaults/environment used");
    } else ULog("[BASELINE] config=%s (absent; defaults/environment used)", config.fileSystemRepresentation);
    ufr_bundle_version(@"/Applications/PlayCover.app/Contents", "installed PlayCover");
    for (uint32_t i = 0; i < _dyld_image_count(); ++i) {
        const char* path = _dyld_get_image_name(i);
        if (path && strstr(path, "PlayTools.framework/"))
            ufr_bundle_version([[NSString stringWithUTF8String:path] stringByDeletingLastPathComponent], "loaded PlayTools");
    }
    ULog("[BASELINE] time origin=plugin constructor (not process launch); game resource/hot-update version and scene must be recorded separately");
}

static char g_diagnosticsQueueKey;
struct UFRDiagnosticsQueueState { dispatch_queue_t queue = nil; };
static std::atomic<UFRDiagnosticsQueueState*> g_diagnosticsQueueState{nullptr};
static dispatch_queue_t ufr_existing_diagnostics_queue(void)
{
    auto* state = g_diagnosticsQueueState.load(std::memory_order_acquire);
    return state ? state->queue : nil;
}
static dispatch_queue_t ufr_diagnostics_queue(void)
{
    // Retain this one queue through C++/ARC finalization. The fallback exit
    // handler must not retrieve a function-static strong reference after its
    // destructor has cleared it; queued late handlers still check stop first.
    static UFRDiagnosticsQueueState* const state = [] {
        auto* value = new UFRDiagnosticsQueueState;
        value->queue = dispatch_queue_create("ufr.diagnostics", DISPATCH_QUEUE_SERIAL);
        dispatch_queue_set_specific(value->queue, &g_diagnosticsQueueKey, &g_diagnosticsQueueKey, nullptr);
        g_diagnosticsQueueState.store(value, std::memory_order_release);
        return value;
    }();
    return state->queue;
}

static void ufr_snapshot(const char* label)
{
    UFRProbeScope internal;
    if (cfg_mtl()) { dump_family_stats(label); dump_metal_rt_counters(label); }
    else if (ufr_shader_cache_requested() || cfg_integer("UFR_SHADER_TIMING_ENABLE",0,0,1)) ufr_render_audit_write_status();
    if (UFRRTAudit::Enabled()) {
        NSDictionary* audit = UFRRTAudit::SnapshotAndReset(since_start(), true);
        UFRRTAudit::WriteStatusFile(audit);
        NSDictionary* w = audit[@"asWork"];
        NSDictionary* c = audit[@"asConsumption"];
        NSDictionary* g = audit[@"gpuTiming"];
        NSDictionary* p = g[@"passes"];
        NSDictionary* cs = audit[@"counterSampling"];
        ULog("[RT-AUDIT] %s win=%.1fs BLAS(b=%llu r=%llu triB=%llu triR=%llu) TLAS(b=%llu r=%llu instB=%llu) useR(single=%llu batch=%llu items=%llu compBind=%llu) cbMs/s(all=%.1f asMixed=%.1f) passMs/main(AS=%.2f rtCmp=%.2f othCmp=%.2f ren=%.2f blit=%.2f cbWall=%.2f overlap=%.2fx nMain=%llu)",
             label, [audit[@"windowSeconds"] doubleValue],
             [w[@"blasBuilds"] unsignedLongLongValue], [w[@"blasRefits"] unsignedLongLongValue],
             [w[@"blasBuildTriangles"] unsignedLongLongValue], [w[@"blasRefitTriangles"] unsignedLongLongValue],
             [w[@"tlasBuilds"] unsignedLongLongValue], [w[@"tlasRefits"] unsignedLongLongValue],
             [w[@"tlasBuildInstances"] unsignedLongLongValue],
             [c[@"computeUseResourceSingleCalls"] unsignedLongLongValue],
             [c[@"computeUseResourcesBatchCalls"] unsignedLongLongValue],
             [c[@"computeASUseResource"] unsignedLongLongValue] + [c[@"renderASUseResource"] unsignedLongLongValue],
             [c[@"computeASBinds"] unsignedLongLongValue],
             [g[@"mergedAllMsPerSec"] doubleValue], [g[@"mergedASWorkMsPerSec"] doubleValue],
             [p[@"asEncoder"][@"perSampledMainFrameMs"] doubleValue],
             [p[@"rtCompute"][@"perSampledMainFrameMs"] doubleValue],
             [p[@"otherCompute"][@"perSampledMainFrameMs"] doubleValue],
             [p[@"render"][@"perSampledMainFrameMs"] doubleValue],
             [p[@"blit"][@"perSampledMainFrameMs"] doubleValue],
             [p[@"sampledMainASCBMeanWallMs"] doubleValue],
             [p[@"overlapRatio"] doubleValue],
             [cs[@"sampledMainASCBs"] unsignedLongLongValue]);
    }
    if (UFRNativeRenderOpt::AnyEnabled()) {
        NSDictionary* optStatus = UFRNativeRenderOpt::StatusDictionary();
        UFRNativeRenderOpt::WriteStatusFile(optStatus);
        NSDictionary* tr = optStatus[@"tlasRefit"];
        NSDictionary* vf = optStatus[@"volFogTG"];
        NSDictionary* dd = optStatus[@"useResourcesDedup"];
        ULog("[NATIVE-OPT] %s tlas(refits=%llu builds=%llu adj=%llu fbTopo=%llu fbPer=%llu) volFog(lib=%llu pso=%llu reshaped=%llu skipL=%llu skipS=%llu) dedup(calls=%llu raw=%llu uniq=%llu ovUs=%.1f drvUs=%.1f)",
             label,
             [tr[@"refitsApplied"] unsignedLongLongValue],
             [tr[@"buildsWithRefitUsage"] unsignedLongLongValue],
             [tr[@"sizeQueryAdjusted"] unsignedLongLongValue],
             [tr[@"fallbacks"][@"topologyChanged"] unsignedLongLongValue],
             [tr[@"fallbacks"][@"periodicRebuild"] unsignedLongLongValue],
             [vf[@"libMatched"] unsignedLongLongValue],
             [vf[@"psoMatched"] unsignedLongLongValue],
             [vf[@"dispatchesReshaped"] unsignedLongLongValue],
             [vf[@"skippedLayout"] unsignedLongLongValue],
             [vf[@"skippedShape"] unsignedLongLongValue],
             [dd[@"calls"] unsignedLongLongValue],
             [dd[@"rawResources"] unsignedLongLongValue],
             [dd[@"uniqueResources"] unsignedLongLongValue],
             [dd[@"dedupOverheadMeanUs"] doubleValue],
             [dd[@"driverCallMeanUs"] doubleValue]);
    }
    if (cfg_rt_trace()) dump_native_trace();
    if (cfg_rt_trace() || cfg_rt_native_cap()) ufr_snapshot_engine_flags(label);
    NSDictionary* memory=UFRMemorySnapshotV1::Snapshot(g_metalDevice,
        label?[NSString stringWithUTF8String:label]:nil);
    NSData* data=[NSJSONSerialization dataWithJSONObject:memory options:NSJSONWritingPrettyPrinted error:nullptr];
    if(data&&data.length<=16384)[data writeToFile:[NSTemporaryDirectory()
        stringByAppendingPathComponent:@"ufr-memory.status.json"] options:NSDataWritingAtomic error:nullptr];
}

static NSString* ufr_request_tag(NSString* path)
{
    NSString* contents = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nullptr];
    NSCharacterSet* allowed = [NSCharacterSet characterSetWithCharactersInString:@"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-"];
    NSMutableString* tag = [NSMutableString string];
    for (NSUInteger i = 0; i < contents.length && tag.length < 40; ++i) {
        unichar c = [contents characterAtIndex:i];
        if ([allowed characterIsMember:c]) [tag appendFormat:@"%C", c];
    }
    return tag.length ? tag : @"manual";
}

static bool g_captureOwned = false; // Accessed only from the serialized diagnostics queue.
static void ufr_start_capture(NSString* tag)
{
    if (ufr_runtime_stopping()) return;
    UFRProbeScope internal;
    if (!cfg_capture()) return;
    id<MTLDevice> device = g_metalDevice ?: MTLCreateSystemDefaultDevice();
    MTLCaptureManager* manager = [MTLCaptureManager sharedCaptureManager];
    if (!device || manager.isCapturing || g_captureOwned) {
        ULog("[CAPTURE] skipped: device unavailable or another capture is active");
        return;
    }
    if (![manager supportsDestination:MTLCaptureDestinationGPUTraceDocument]) {
        ULog("[CAPTURE] GPUTraceDocument unsupported; launch with MTL_CAPTURE_ENABLED=1 before retrying");
        return;
    }
    const char* requestedPath = cfg_value("UFR_CAPTURE_PATH");
    NSString* output = requestedPath && *requestedPath ? [NSString stringWithUTF8String:requestedPath]
        : [NSTemporaryDirectory() stringByAppendingPathComponent:
            [NSString stringWithFormat:@"ufr-%@-%d-%.0f.gputrace", tag, (int)getpid(), since_start() * 1000]];
    NSFileManager* files = [NSFileManager defaultManager];
    if ([files fileExistsAtPath:output]) { ULog("[CAPTURE] path already exists: %s", output.fileSystemRepresentation); return; }
    NSError* error = nil;
    if (![files createDirectoryAtPath:output.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:&error]) {
        ULog("[CAPTURE] output directory failed: %s", error.localizedDescription.UTF8String);
        return;
    }
    MTLCaptureDescriptor* descriptor = [MTLCaptureDescriptor new];
    descriptor.captureObject = device;
    descriptor.destination = MTLCaptureDestinationGPUTraceDocument;
    descriptor.outputURL = [NSURL fileURLWithPath:output];
    if (![manager startCaptureWithDescriptor:descriptor error:&error]) {
        ULog("[CAPTURE] start failed: %s", error.localizedDescription.UTF8String ?: "unknown error");
        return;
    }
    g_captureOwned = true;
    ULog("[CAPTURE] started tag=%s seconds=%.2f path=%s", tag.UTF8String, cfg_capture_seconds(), output.fileSystemRepresentation);
    ufr_snapshot("capture-start");
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(cfg_capture_seconds() * NSEC_PER_SEC)), ufr_diagnostics_queue(), ^{
        if (ufr_runtime_stopping()) return;
        @autoreleasepool {
            UFRProbeScope internal;
            if (g_captureOwned) {
                [manager stopCapture];
                g_captureOwned = false;
                ULog("[CAPTURE] stopped; document=%s exists=%d", output.fileSystemRepresentation, [files fileExistsAtPath:output]);
                ufr_snapshot("capture-stop");
            }
        }
    });
}

static void start_diagnostics(void)
{
    ufr_runtime_install_lifecycle();
    if (ufr_runtime_stopping()) return;
    if (!cfg_mtl() && !cfg_rt_trace() && !cfg_capture() && !ufr_shader_cache_requested() && !cfg_integer("UFR_SHADER_TIMING_ENABLE",0,0,1) &&
        (g_metalSupportInstalled || !ufr_metal_rt_support_requested())) {
        ULog("[DIAG] periodic diagnostics disabled");
        return;
    }
    if (g_diagnosticsTimer) return;
    dispatch_source_t timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, ufr_diagnostics_queue());
    g_diagnosticsTimer = timer;
    dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), NSEC_PER_SEC, 100 * NSEC_PER_MSEC);
    NSString* captureRequest = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-capture.request"];
    NSString* snapshotRequest = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-snapshot.request"];
    __block double lastSample = since_start();
    dispatch_source_set_event_handler(timer, ^{
        if (ufr_runtime_stopping()) return;
        @autoreleasepool {
            UFRProbeScope internal;
            if (!g_metalSupportInstalled && ufr_metal_rt_support_requested()) install_metal_rt_support();
            if (since_start() - lastSample >= cfg_sample_seconds()) {
                ufr_snapshot("periodic");
                lastSample = since_start();
            }
            NSFileManager* files = [NSFileManager defaultManager];
            if ([files fileExistsAtPath:snapshotRequest]) {
                NSString* tag = ufr_request_tag(snapshotRequest);
                [files removeItemAtPath:snapshotRequest error:nullptr];
                ufr_snapshot(tag.UTF8String);
            }
            if (cfg_capture() && [files fileExistsAtPath:captureRequest]) {
                NSString* tag = ufr_request_tag(captureRequest);
                [files removeItemAtPath:captureRequest error:nullptr];
                ufr_start_capture(tag);
            }
        }
    });
    dispatch_resume(timer);
    if (cfg_capture() && cfg_capture_after() >= 0)
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(cfg_capture_after() * NSEC_PER_SEC)), ufr_diagnostics_queue(), ^{
            if (ufr_runtime_stopping()) return;
            @autoreleasepool { ufr_start_capture(@"automatic"); }
        });
    ULog("[DIAG] sample=%.1fs snapshotRequest=%s captureRequest=%s captureEnabled=%d", cfg_sample_seconds(),
         snapshotRequest.fileSystemRepresentation, captureRequest.fileSystemRepresentation, cfg_capture());
}
