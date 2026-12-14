#define UFR_GUARD_TESTING 1
#include "../UFRResolutionGuard.mm"
#include <array>
#include <cstdio>
#include <cstdlib>

static void check(bool ok, const char* message)
{
    if (!ok) { fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

static UFRHGSceneStreamSource source_fixture()
{
    UFRHGSceneStreamSource source = {};
    source.position[0] = 12; source.position[1] = 34; source.chunkRadius = 128;
    const float layers[] = { 96, 96, 256, -1, 512, 96, 2048, 128, 96, 16, 128 };
    memcpy(source.layerRadius, layers, sizeof(layers));
    memset(source.defaultAreaEnable, 1, sizeof(source.defaultAreaEnable));
    source.defaultAreaEnable[4] = 0;
    source.padding = 0xa5;
    return source;
}

int main()
{
    @autoreleasepool {
        auto source = source_fixture();
        auto selected = source;
        check(ufr_hg_scene_stream_raise_with_detail(selected, 1024.0f, 384.0f, false),
              "detail policy raises the complete source when Default/Chunk and fine layers need changes");
        check(selected.layerRadius[0] == 1024.0f && selected.chunkRadius == 1024.0f,
              "primary radius still raises Default and Chunk to the requested 1024m floor");
        check(selected.layerRadius[1] == 384.0f && selected.layerRadius[2] == 384.0f && selected.layerRadius[3] == -1.0f,
              "detail radius raises enabled fine layers below 384m and preserves Persistent=-1");
        check(selected.layerRadius[3] == -1.0f && selected.layerRadius[4] == 512.0f && selected.layerRadius[5] == 384.0f,
              "detail policy preserves larger layers and disabled layers");

        selected = source;
        check(ufr_hg_scene_stream_raise_with_detail(selected, 1024.0f, 0.0f, false),
              "zero detail radius keeps the legacy Default/Chunk-only policy available");
        check(selected.layerRadius[1] == 96.0f && selected.layerRadius[2] == 256.0f && selected.layerRadius[5] == 96.0f,
              "zero detail radius does not mutate fine layers");

        selected = source;
        check(ufr_hg_scene_stream_raise_with_detail(selected, 1024.0f, 384.0f, true),
              "all-layer policy remains independently available");
        check(selected.layerRadius[1] == 1024.0f && selected.layerRadius[2] == 1024.0f,
              "all-layer mode deliberately uses the primary radius, not the detail radius");
        puts("PASS: scene detail radius policy preserves sentinels, disabled/larger layers and legacy all-layer mode");
    }
}
