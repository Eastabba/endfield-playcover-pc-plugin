// Frame-generation input regions, coordinate spaces, and limits.
#pragma once
#include <cmath>
#include <cstdint>

enum class UFRFGMotionCoordinateSpace : uint32_t {
    CallerDeclaredPixels, InputRenderPixels, OutputColorPixels
};
struct UFRFGSampleRegion {
    uint32_t x=0, y=0, width=3024, height=1890;
};
static_assert(sizeof(UFRFGSampleRegion)==16,"MSL uint4 sample-region layout");
static constexpr bool ufr_fg_sample_region_valid(UFRFGSampleRegion r)
{
    // Subtraction after the origin check avoids addition/unsigned overflow.
    return r.x<3024 && r.y<1890 && r.width && r.height &&
           r.width<=3024-r.x && r.height<=1890-r.y;
}

// The 1.6.3 Catalyst build has two observed render-field sizes.  Keep the
// original 2016x1260 path for older scenes/fixtures and admit the live
// 2268x1418 path only when both dimensions match exactly.  A loose aspect
// ratio or an arbitrary scale would allow unrelated attachments into FI.
static constexpr bool ufr_fg_field_dimensions_supported(uint64_t width, uint64_t height)
{
    return (width==2016 && height==1260) || (width==2268 && height==1418);
}

// Bound the extent and accept integer rounding of a uniform render scale.
// The caller still matches the exact chosen sizes against the drawable,
// render parameters and actual Metal attachments.
static constexpr bool ufr_fg_extent_supported(uint64_t width,uint64_t height) {
    return width>=64 && height>=64 && width<=8192 && height<=8192;
}
static constexpr bool ufr_fg_dynamic_dimensions_supported(
    uint64_t colorWidth,uint64_t colorHeight,uint64_t fieldWidth,uint64_t fieldHeight)
{
    if(!ufr_fg_extent_supported(colorWidth,colorHeight)||!ufr_fg_extent_supported(fieldWidth,fieldHeight)||
       fieldWidth>colorWidth||fieldHeight>colorHeight)return false;
    const uint64_t scaledField=fieldWidth*colorHeight,scaledColor=colorWidth*fieldHeight;
    const uint64_t delta=scaledField>scaledColor?scaledField-scaledColor:scaledColor-scaledField;
    return delta*50<=fieldHeight*colorHeight;
}

// Probe-only layout proven in the current 1.6.3 Spatial path. Memoryless and
// discarded attachments must never be read after the producing pass ends.
struct UFRFGInputShape {
    uint64_t width, height, format, usage, storage, samples, store;
};
static constexpr bool ufr_fg_readable_input(UFRFGInputShape t, uint64_t format)
{
    return ufr_fg_field_dimensions_supported(t.width,t.height) && t.format==format &&
           (t.usage&1) && t.storage==2 && t.samples==1 && t.store==1;
}
static constexpr bool ufr_fg_readable_dynamic_input(
    UFRFGInputShape t,uint64_t format,uint64_t expectedFieldWidth,uint64_t expectedFieldHeight)
{
    return t.width==expectedFieldWidth && t.height==expectedFieldHeight && ufr_fg_extent_supported(t.width,t.height) &&
           t.format==format && (t.usage&1) && t.storage==2 && t.samples==1 && t.store==1;
}
static constexpr bool ufr_fg_input_shapes(UFRFGInputShape color,
                                         UFRFGInputShape motion, UFRFGInputShape depth)
{
    const bool sameField=motion.width==depth.width&&motion.height==depth.height&&
        ((motion.width==2016&&motion.height==1260)||(motion.width==2268&&motion.height==1418));
    return sameField&&color.width==motion.width&&color.height==motion.height&&
        ufr_fg_readable_input(color,70) && ufr_fg_readable_input(motion,90) &&
        ufr_fg_readable_input(depth,260);
}

static constexpr bool ufr_fg_supported_field_size(uint64_t width,uint64_t height) {
    return (width==2016&&height==1260)||(width==2268&&height==1418);
}
static inline bool ufr_fg_consecutive(uint64_t previous, uint64_t current,
                                     double previousTime, double currentTime)
{
    return previous!=UINT64_MAX && current==previous+1 && std::isfinite(previousTime) &&
           std::isfinite(currentTime) && currentTime>previousTime && currentTime-previousTime<=.05;
}
// Inverse of the saved game shader's signed-square-root packing. The result
// remains in that shader's units; backward sign and pixel scaling require the
// actual game calibration and are deliberately not assumed here.
static inline float ufr_fg_unpack_motion(float packed)
{
    if(!std::isfinite(packed) || packed<0 || packed>1) return NAN;
    float s=2*packed-1;
    return 2*s*std::abs(s);
}
