#define UFR_TESTING 1
#include "../UnityFPSResolutionUnlocker.mm"

static unsigned resizeForwarded = 0;
static void resize_original(void*, void*, const MethodInfo*)
{
    ++resizeForwarded;
    g_precisionLastHGActualWidth = 3024;
    g_precisionLastHGActualHeight = 1890;
}
static void require(bool ok, const char* reason)
{
    if (!ok) { fprintf(stderr, "FAIL: %s\n", reason); exit(1); }
}
static unsigned audit_log_count(void)
{
    FILE* file = fopen(getenv("UFR_LOG"), "r");
    require(file != nullptr, "real audit log exists");
    char line[2048]; unsigned count = 0;
    while (fgets(line, sizeof(line), file))
        if (strstr(line, "HGRenderPipeline.Resize max-size audit")) ++count;
    fclose(file);
    return count;
}
int main(void)
{
    @autoreleasepool {
        clock_gettime(CLOCK_MONOTONIC, &g_startTS);
        g_precisionOriginalHGPipelineResize = (void*)resize_original;
        g_precisionLastScreenWidth = g_precisionLastHGActualWidth = 3024;
        g_precisionLastScreenHeight = g_precisionLastHGActualHeight = 1890;
        for (unsigned i = 0; i < 100; ++i)
            ufr_precision_pipeline_resize_hook(nullptr, nullptr, nullptr);
        require(resizeForwarded == 100 && g_precisionPipelineResizeHookCalls.load() == 100,
                "every real Resize call forwards and remains counted");
        require(audit_log_count() == 1,
                "100 unchanged frames must emit exactly one size audit log");
        g_precisionLastScreenWidth = 1920; g_precisionLastScreenHeight = 1200;
        ufr_precision_pipeline_resize_hook(nullptr, nullptr, nullptr);
        require(audit_log_count() == 2, "changed reference emits a fresh audit");
        // Two alternating camera sizes previously caused a log on every call.
        for (unsigned i = 0; i < 1000; ++i) {
            g_precisionLastScreenWidth = i % 2 ? 1920 : 3024;
            g_precisionLastScreenHeight = i % 2 ? 1200 : 1890;
            ufr_precision_pipeline_resize_hook(nullptr, nullptr, nullptr);
        }
        require(audit_log_count() <= 24, "alternating cameras have a bounded audit log rate");
        require(g_precisionLastPipelineResizeRequestedWidth == 1920 &&
                g_precisionLastPipelineResizeAfterWidth == 3024,
                "latest dimensions remain available after log suppression");
        unsigned beforeStop = resizeForwarded;
        g_ufrTerminating.store(true);
        ufr_precision_pipeline_resize_hook(nullptr, (void*)0x1234, nullptr);
        require(resizeForwarded == beforeStop + 1,
                "late Resize forwards without reading a destroyed camera or managed runtime");
        puts("PASS: real Resize forwarding, dimension status, repeated/alternating audit limits and termination");
    }
    return 0;
}
