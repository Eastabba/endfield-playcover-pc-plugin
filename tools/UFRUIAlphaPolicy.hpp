#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

// CPU-only admission rules for the explicitly requested diagnostic experiment.
// Metal enums are represented by their public integer values so this policy is
// independently testable without creating a device.
namespace UFRUIAlphaPolicy {
constexpr uint64_t MiB = 1024ull * 1024;
constexpr uint64_t OwnedLimit = 96ull * 1024 * 1024;
constexpr uint64_t DefaultWidth = 3024, DefaultHeight = 1890;
constexpr uint64_t RequiredProbeWidth = 3928, RequiredProbeHeight = 2466;
constexpr uint64_t StatsWords = 32, SampleGridWidth = 126, SampleGridHeight = 79, SampleStride = 48;
// Dynamic Endfield scenes can issue thousands of bounded UI encoder commands
// during a loading/scene transition. Keep the probe finite while covering the
// observed command stream instead of converting a valid scene into a hard stop.
constexpr unsigned CommandLimit = 4096, PipelineLimit = 32;
enum class FailureClass : uint8_t {
    None,
    Descriptor,
    Validation,
    Memory,
    GpuExecution,
    GpuResult,
    Lifecycle
};
inline const char* failureClassLabel(FailureClass value) {
    switch(value) {
        case FailureClass::None: return "none";
        case FailureClass::Descriptor: return "descriptor";
        case FailureClass::Validation: return "validation";
        case FailureClass::Memory: return "memory";
        case FailureClass::GpuExecution: return "gpu-execution";
        case FailureClass::GpuResult: return "gpu-result";
        case FailureClass::Lifecycle: return "lifecycle";
    }
    return "unknown";
}
struct Pipeline {
    uint64_t format=80, samples=1, writeMask=15, rgbOperation=0, sourceRGB=1, destinationRGB=0;
    bool blend=false, alphaToCoverage=false, alphaToOne=false, rasterization=true;
    bool extraColors=false, indirect=false;
};
inline const char* pipelineFailure(const Pipeline& p, bool firstScene) {
    if(p.format!=80||p.samples!=1||p.extraColors)return "pipeline-attachment-shape";
    if(p.writeMask!=15)return "pipeline-original-write-mask-not-all";
    if(p.alphaToCoverage||p.alphaToOne||!p.rasterization||p.indirect)return "pipeline-unsupported-raster-state";
    if(firstScene)return p.blend?"first-scene-blending-enabled":nullptr;
    if(!p.blend)return "ui-blending-disabled";
    if(p.rgbOperation!=0)return "ui-rgb-operation-not-add";
    if(p.sourceRGB!=1&&p.sourceRGB!=4)return "ui-source-rgb-not-one-or-source-alpha";
    if(p.destinationRGB!=5)return "ui-destination-rgb-not-one-minus-source-alpha";
    return nullptr;
}
struct Pass {
    uint64_t width=DefaultWidth,height=DefaultHeight,format=80,samples=1,store=1;
    bool retained=true,notEnqueued=true,framebufferOnly=false,extraColors=false;
    bool counters=false,visibility=false,resolve=false,plain2D=true,renderAndRead=true;
    bool ownable=true,spatialSelected=true,spatialEncoded=true,exactDescriptor=true,zeroOpen=true;
    // A zero expected extent is scan mode: admit the first structurally valid
    // real drawable. Captures use the exact extent recorded by that scan.
    uint64_t expectedWidth=DefaultWidth,expectedHeight=DefaultHeight;
};
inline bool validExtent(uint64_t width,uint64_t height) {
    return width&&height&&width<=std::numeric_limits<uint32_t>::max()&&
        height<=std::numeric_limits<uint32_t>::max();
}
inline uint64_t extentPixels(uint64_t width,uint64_t height) {
    if(!validExtent(width,height))return 0;
    const uint64_t max=std::numeric_limits<uint64_t>::max();
    return width>max/height?0:width*height;
}
inline const char* passFailure(const Pass& p) {
    if(!p.spatialSelected||!p.spatialEncoded||!p.exactDescriptor||!p.zeroOpen)return "spatial-selection-or-boundary-mismatch";
    if(!validExtent(p.width,p.height)||p.format!=80||p.samples!=1||p.store!=1||!p.plain2D)return "final-color-shape";
    const bool expectedScan=p.expectedWidth==0&&p.expectedHeight==0;
    const bool expectedExact=validExtent(p.expectedWidth,p.expectedHeight);
    if(!expectedScan&&!expectedExact)return "final-drawable-expected-shape";
    if(expectedExact&&(p.width!=p.expectedWidth||p.height!=p.expectedHeight))return "final-drawable-size-changed";
    if(!p.retained||!p.notEnqueued)return "command-buffer-not-retained-not-enqueued";
    if(p.framebufferOnly||!p.renderAndRead||!p.ownable)return "drawable-resource-properties";
    if(p.extraColors||p.counters||p.visibility||p.resolve)return "pass-extra-attachment-counter-visibility-resolve";
    return nullptr;
}
inline bool requestIdentity(double requested, uint32_t current, double age) {
    return current&&std::isfinite(requested)&&requested==double(current)&&std::isfinite(age)&&age>=0&&age<=8;
}
inline bool flipValue(double n) { return std::isfinite(n)&&(n==0||n==1); }
inline bool validTag(const char* text, size_t length) {
    if(!text||!length||length>40)return false;
    for(size_t i=0;i<length;i++) {
        unsigned char c=(unsigned char)text[i];
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'))return false;
    }return true;
}
inline bool addOwned(uint64_t bytes, uint64_t& used) {
    if(!bytes||used>OwnedLimit||bytes>OwnedLimit-used)return false;
    used+=bytes;return true;
}
inline bool addOwned(uint64_t bytes, uint64_t& used, uint64_t limit) {
    if(!bytes||!limit||used>limit||bytes>limit-used)return false;
    used+=bytes;return true;
}
inline uint64_t requiredOwnedBytes(uint64_t width,uint64_t height) {
    const uint64_t pixels=extentPixels(width,height);
    const uint64_t fixed=StatsWords*sizeof(uint32_t)+SampleGridWidth*SampleGridHeight*SampleStride;
    const uint64_t max=std::numeric_limits<uint64_t>::max();
    if(!pixels||pixels>max/12||pixels*12>max-fixed)return 0;
    return pixels*12+fixed;
}
inline uint64_t ownedLimitFor(uint64_t width,uint64_t height,uint64_t recommendedWorkingSet=0) {
    const uint64_t required=requiredOwnedBytes(width,height);
    if(!required)return 0;
    const uint64_t slack=16*MiB, alignment=MiB;
    if(required>std::numeric_limits<uint64_t>::max()-slack)return 0;
    uint64_t padded=required+slack;
    const uint64_t remainder=padded%alignment;
    if(remainder) {
        if(padded>std::numeric_limits<uint64_t>::max()-(alignment-remainder))return 0;
        padded+=alignment-remainder;
    }
    padded=std::max(padded,OwnedLimit);
    if(recommendedWorkingSet) {
        const uint64_t share=recommendedWorkingSet/8;
        if(share<padded)return 0;
        padded=std::min(padded,share);
    }
    return padded;
}
inline bool boundedExtractionErrors(uint64_t pixels,uint64_t recompositionBad,uint64_t outOfRange) {
    if(!pixels)return false;
    // A few UNORM edge pixels can cross the diagnostic's two-level
    // recomposition threshold because the final pass and the copied Spatial
    // texture are quantized independently. Keep the tolerance sparse and
    // bounded: 0.01% for recomposition and a sparse per-megapixel limit,
    // including the larger 3928x2466 PC drawable.
    const uint64_t recompositionLimit=std::max<uint64_t>(32,pixels/10000);
    const uint64_t rangeLimit=std::max<uint64_t>(4,pixels/1000000);
    return recompositionBad<=recompositionLimit&&outOfRange<=rangeLimit;
}
inline bool mustRestore(bool mutated, bool ended, bool attempted) { return mutated&&ended&&!attempted; }
}
