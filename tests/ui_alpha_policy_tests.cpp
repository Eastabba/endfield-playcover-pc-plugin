#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "UFRUIAlphaPolicy.hpp"

static void require(bool value, const char *message) {
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

int main() {
    require(UFRUIAlphaPolicy::CommandLimit >= 4096,
            "UI alpha admission must cover the observed dynamic scene command count");
    constexpr uint64_t warmupPixels=uint64_t(3024)*1890;
    constexpr uint64_t largePixels=uint64_t(3928)*2466;
    require(UFRUIAlphaPolicy::validExtent(3928,2466),
            "the real large PC final drawable must be representable");
    require(UFRUIAlphaPolicy::extentPixels(3928,2466)==largePixels,
            "large final drawable pixel accounting must be exact");

    UFRUIAlphaPolicy::Pass dynamicScan{};
    dynamicScan.width=3928;
    dynamicScan.height=2466;
    dynamicScan.expectedWidth=0;
    dynamicScan.expectedHeight=0;
    require(!UFRUIAlphaPolicy::passFailure(dynamicScan),
            "a scan may adopt a structurally valid real drawable extent");
    dynamicScan.expectedWidth=3928;
    dynamicScan.expectedHeight=2466;
    require(!UFRUIAlphaPolicy::passFailure(dynamicScan),
            "an expected 3928x2466 final drawable must be admitted");
    dynamicScan.width=3840;
    require(std::strcmp(UFRUIAlphaPolicy::passFailure(dynamicScan),
                        "final-drawable-size-changed")==0,
            "capture/warmup must reject a stale scaled drawable");
    dynamicScan.width=0;
    require(std::strcmp(UFRUIAlphaPolicy::passFailure(dynamicScan),
                        "final-color-shape")==0,
            "a zero-sized final drawable remains a hard validation failure");

    const uint64_t largeOwned=UFRUIAlphaPolicy::requiredOwnedBytes(3928,2466);
    require(largeOwned>UFRUIAlphaPolicy::OwnedLimit,
            "the fixed legacy memory limit cannot cover three 3928x2466 RGBA8 textures");
    const uint64_t workingSet=1024ull*UFRUIAlphaPolicy::MiB;
    const uint64_t largeLimit=UFRUIAlphaPolicy::ownedLimitFor(3928,2466,workingSet);
    require(largeLimit>=largeOwned&&largeLimit<=workingSet/8,
            "the per-template owned budget must include the large drawable within one eighth of recommended VRAM");
    require(UFRUIAlphaPolicy::ownedLimitFor(3928,2466,768ull*UFRUIAlphaPolicy::MiB)==0,
            "an insufficient recommended working set rejects before allocating large textures");
    uint64_t owned=largeOwned;
    require(!UFRUIAlphaPolicy::addOwned(1,owned,largeOwned),
            "parameterized owned budgets enforce the exact per-template ceiling");

    const uint64_t pixels=warmupPixels;
    require(UFRUIAlphaPolicy::boundedExtractionErrors(pixels,123,4),
            "sparse quantization errors in the observed full-resolution pass remain admissible");
    require(!UFRUIAlphaPolicy::boundedExtractionErrors(pixels,572,4),
            "dense recomposition errors remain a hard UI admission failure");
    require(!UFRUIAlphaPolicy::boundedExtractionErrors(pixels,123,6),
            "out-of-range pixels above the absolute sparse bound remain a hard failure");
    require(UFRUIAlphaPolicy::boundedExtractionErrors(largePixels,968,9),
            "sparse large-drawable extraction tolerances remain available at 3928x2466");
    require(std::strcmp(UFRUIAlphaPolicy::failureClassLabel(
                            UFRUIAlphaPolicy::FailureClass::Descriptor),
                        "descriptor")==0,
            "failure classes expose stable descriptor labels to the bridge");
    std::puts("PASS UI alpha policy: dynamic drawable, VRAM budget, failures");
    return 0;
}
