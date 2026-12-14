#define UFR_TESTING 1
#include "../UnityFPSResolutionUnlocker.mm"

static void Check(bool condition, const char* message)
{
    if (!condition) { fprintf(stderr, "FAIL %s\n", message); exit(1); }
}

int main()
{
    @autoreleasepool {
        using namespace UFRCharacterSnowProbe;
        Check(FieldFits(16, 4, 16, 20) && !FieldFits(15, 4, 16, 20) &&
              !FieldFits(17, 4, 16, 20) && !FieldFits(17, 1, 16, 16) &&
              !FieldFits(SIZE_MAX, 4, 16, 20),
              "IL2CPP field bounds reject header overlap, trailing overrun and overflow");

        Schedule schedule;
        Check([schedule.Take(0, false) isEqual:@"periodic"] && !schedule.Take(14, false),
              "initial snapshot starts the periodic interval");
        schedule.SceneChanged(14);
        Check(!schedule.Take(14, false) && [schedule.Take(14.2, true) isEqual:@"manual"] &&
              [schedule.Take(15, false) isEqual:@"scene-change"] && !schedule.Take(29, false) &&
              [schedule.Take(30, false) isEqual:@"periodic"],
              "manual capture stays available while scene changes wait for fresh observations");
        BindingRetry retry;
        Check(retry.Due(0), "binding begins immediately");
        retry.Bound(0, true);
        Check(!retry.Due(9) && retry.Due(10), "missing classes receive a bounded delayed retry");
        retry.Bound(10, false);
        Check(!retry.Due(30), "binding stops retrying once all target classes are loaded");

        clock_gettime(CLOCK_MONOTONIC, &g_startTS);
        constexpr InputField fields[] = {{"enable", Int}, {"intensity", Float}};
        InputObservation<std::size(fields)> input;
        input.recent.gate = nil;
        input.recent.armed = true;
        struct { int32_t enabled; float intensity; } native{0, NAN};
        input.offsets[1] = sizeof(native.enabled);
        input.Capture(&native, fields);
        native.enabled = 1;
        native.intensity = 0.5f;
        input.Capture(&native, fields);
        NSDictionary* captured = input.Result(input.recent.at, fields);
        Check([captured[@"value"][@"enable"][@"value"] isEqual:@0] &&
              [captured[@"value"][@"intensity"][@"reason"] isEqual:@"non-finite-input"] &&
              [input.Result(input.recent.at + 4, fields)[@"reason"] isEqual:@"no-recent-main-thread-call"],
              "one copy per observation window, with explicit non-finite and stale statuses");

        PerDrawObservation perDraw;
        perDraw.gate = nil;
        perDraw.tryGate = nil;
        perDraw.channel = 7;
        perDraw.BeginWindow(1);
        perDraw.ObserveSet(6, 0.25f, 1.1);
        perDraw.ObserveSet(7, 0.0f, 1.2);
        perDraw.ObserveSet(7, 0.75f, 1.3);
        perDraw.ObserveSet(7, NAN, 1.4);
        perDraw.ObserveTry(true, 1.3);
        perDraw.ObserveTry(false, 1.4);
        NSDictionary* perDrawResult = perDraw.Result(2);
        Check([perDrawResult[@"status"] isEqual:@"available"] &&
              [perDrawResult[@"value"][@"setFloatCalls"] isEqual:@4] &&
              [perDrawResult[@"value"][@"snowEffectIntensityCalls"] isEqual:@3] &&
              [perDrawResult[@"value"][@"allZero"][@"value"] isEqual:@NO] &&
              [perDrawResult[@"value"][@"nonFiniteValue"] isEqual:@YES] &&
              [perDrawResult[@"value"][@"max"][@"value"] isEqual:@0.75] &&
              [perDrawResult[@"value"][@"trySetCharacterPerDrawData"][@"value"][@"successCalls"] isEqual:@1] &&
              [perDrawResult[@"value"][@"trySetCharacterPerDrawData"][@"value"][@"failureCalls"] isEqual:@1],
              "per-draw observation filters the verified snow channel and counts zero, non-finite, and write results");
        Check([perDraw.Result(15)[@"status"] isEqual:@"available"] &&
              [perDraw.Result(15)[@"value"][@"snowEffectIntensityCalls"] isEqual:@3],
              "per-draw observation keeps window totals across the full 15s snapshot interval");
        PerDrawObservation emptyPerDraw;
        emptyPerDraw.gate = nil;
        emptyPerDraw.tryGate = @"try-hook-unavailable";
        emptyPerDraw.channel = 7;
        emptyPerDraw.BeginWindow(6);
        NSDictionary* emptyPerDrawResult = emptyPerDraw.Result(7);
        Check([emptyPerDrawResult[@"status"] isEqual:@"available"] &&
              [emptyPerDrawResult[@"value"][@"setFloatCalls"] isEqual:@0] &&
              [emptyPerDrawResult[@"value"][@"allZero"][@"reason"] isEqual:@"no-snow-effect-intensity-call"] &&
              [emptyPerDrawResult[@"value"][@"trySetCharacterPerDrawData"][@"reason"] isEqual:@"try-hook-unavailable"],
              "per-draw observation distinguishes a verified zero-call window from an unavailable try hook");

        CallEvidence calls;
        calls.gate = nil;
        calls.BeginWindow(20);
        Check([calls.Result()[@"value"][@"calls"] isEqual:@0] &&
              [calls.Result()[@"value"][@"windowStartedAtSeconds"][@"value"] isEqual:@20] &&
              [calls.Result()[@"value"][@"lastObservedAtSeconds"][@"reason"] isEqual:@"no-call-observed"],
              "call evidence keeps an explicit empty observation window");
        calls.Observe(20.5);
        calls.Observe(20.75);
        Check([calls.Result()[@"value"][@"calls"] isEqual:@2] &&
              [calls.Result()[@"value"][@"lastObservedAtSeconds"][@"value"] isEqual:@20.75],
              "call evidence records the window count and latest timestamp");

        TextureBindingObservation binding;
        binding.gate = nil;
        binding.BeginWindow(10);
        binding.Observe(false, 10.5);
        NSDictionary* unboundTexture = binding.Result(11);
        Check([unboundTexture[@"status"] isEqual:@"available"] &&
              [unboundTexture[@"value"][@"bound"] isEqual:@NO],
              "texture binding observation preserves an explicit null managed texture");
        binding.Observe(true, 12);
        NSDictionary* boundTexture = binding.Result(12.5);
        Check([boundTexture[@"status"] isEqual:@"available"] &&
              [boundTexture[@"value"][@"bound"] isEqual:@YES],
              "texture binding observation preserves a live managed texture binding");
        Check([binding.Result(15.000001)[@"reason"] isEqual:@"no-recent-character-snow-texture-binding"],
              "texture binding observation reports stale frame evidence explicitly");

        State unbound;
        unbound.lod.reason = @"signature-mismatch";
        unbound.snowEnabled.gate = nil;
        unbound.snowEnabled.at = 1;
        NSDictionary* snapshot = Snapshot(unbound, Unavailable(@"no-valid-active-scene"), 1, @"manual");
        NSError* error = nil;
        NSData* data = [NSJSONSerialization dataWithJSONObject:snapshot options:0 error:&error];
        NSDictionary* roundTrip = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:&error] : nil;
        Check(roundTrip && [roundTrip[@"globalMaximumLOD"][@"status"] isEqual:@"unavailable"] &&
              [roundTrip[@"globalMaximumLOD"][@"reason"] isEqual:@"signature-mismatch"] &&
              roundTrip[@"globalMaximumLOD"][@"value"] == nil &&
              [roundTrip[@"HGSnowRenderer"][@"IsSnowRenderingEnabled"][@"value"][@"enabled"] isEqual:@NO] &&
              [roundTrip[@"textures"][@"_CharacterSnowEffectTex"][@"status"] isEqual:@"unavailable"] &&
              [roundTrip[@"characterSnowTextureBinding"][@"status"] isEqual:@"unavailable"] &&
              [roundTrip[@"HGCharacterShadowInputsCPP"][@"status"] isEqual:@"unavailable"],
              "snapshot JSON distinguishes unavailable queries from an observed false result");
        puts("PASS: character snow probe field bounds, snapshot scheduling, input capture and explicit JSON availability");
    }
}
