// Exact camera-input layout checks used by frame-generation diagnostics.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "UFRFrameInputPolicy.hpp"

// Exact numeric matching of actual 1312-B Metal BasicTransform and 1520-B HG
// render input. They have different layouts. IEEE signed zeros have the same
// value, so memcmp is unsuitable; no tolerance accepts a genuinely different
// matrix. All compared components must be finite.
inline bool ufr_fg_camera_matches(const float* bound,std::size_t boundBytes,
                                  const float* hg,std::size_t hgBytes) {
    if(!bound||!hg||boundBytes<1312||hgBytes<1520)return false;
    constexpr unsigned mapping[][2]={{0,0},{64,64},{128,128},{192,256},
        {256,320},{320,384},{384,448},{448,512},{512,576},{576,640},
        {720,768},{784,832},{848,896},{912,960},{1104,1152}};
    for(const auto& p:mapping)for(unsigned i=0;i<16;++i) {
        const float a=bound[p[0]/4+i],b=hg[p[1]/4+i];
        if(!std::isfinite(a)||!std::isfinite(b)||a!=b)return false;
    }
    return true;
}

// Client 1.6.3 actual GlobalConstants bindings, independently captured in both
// vertex and fragment stages of two GPU-completed frames: render size at 0,
// final size at 16, uint scene frame at 428. Caller must UUID-gate this layout.
// Do not search arbitrary constant bytes for a plausible matching integer.
inline bool ufr_fg_shader_scene_frame(const void* global,std::size_t bytes,uint32_t* frame,
                                      uint32_t expectedWidth=2016,uint32_t expectedHeight=1260,
                                      uint32_t expectedColorWidth=3024,
                                      uint32_t expectedColorHeight=1890) {
    if(!global||!frame||bytes<432)return false;
    if(!ufr_fg_dynamic_dimensions_supported(expectedColorWidth,expectedColorHeight,
                                            expectedWidth,expectedHeight))return false;
    float dimensions[8];std::memcpy(dimensions,global,sizeof(dimensions));
    if(dimensions[0]!=float(expectedWidth)||dimensions[1]!=float(expectedHeight)||
       dimensions[4]!=float(expectedColorWidth)||dimensions[5]!=float(expectedColorHeight))return false;
    uint32_t value=0;std::memcpy(&value,static_cast<const char*>(global)+428,sizeof(value));
    if(!value)return false;
    *frame=value;return true;
}

inline bool ufr_fg_shader_scene_frame_any(const void* global,std::size_t bytes,uint32_t* frame,
                                          uint32_t* width=nullptr,uint32_t* height=nullptr,
                                          uint32_t expectedColorWidth=0,
                                          uint32_t expectedColorHeight=0) {
    if(!global||!frame||bytes<432)return false;
    const bool legacy=!expectedColorWidth&&!expectedColorHeight;
    if(legacy){expectedColorWidth=3024;expectedColorHeight=1890;}
    float dimensions[8];std::memcpy(dimensions,global,sizeof(dimensions));
    if(dimensions[4]!=float(expectedColorWidth)||dimensions[5]!=float(expectedColorHeight))
        return false;
    for(unsigned i=0;i<2;++i)
        if(!(dimensions[i]>=64.f&&dimensions[i]<=8192.f)||std::trunc(dimensions[i])!=dimensions[i])return false;
    const uint32_t actualWidth=static_cast<uint32_t>(dimensions[0]),actualHeight=static_cast<uint32_t>(dimensions[1]);
    if(legacy&&!ufr_fg_field_dimensions_supported(actualWidth,actualHeight))return false;
    if(!ufr_fg_dynamic_dimensions_supported(expectedColorWidth,expectedColorHeight,
                                            actualWidth,actualHeight))return false;
    uint32_t value=0;std::memcpy(&value,static_cast<const char*>(global)+428,sizeof(value));
    if(!value)return false;
    *frame=value;
    if(width)*width=actualWidth;
    if(height)*height=actualHeight;
    return true;
}

inline bool ufr_fg_camera_frame_matches(const float* bound,std::size_t boundBytes,
    const void* global,std::size_t globalBytes,const float* hg,std::size_t hgBytes,uint32_t expectedFrame,
    uint32_t expectedWidth=2016,uint32_t expectedHeight=1260,
    uint32_t expectedColorWidth=3024,uint32_t expectedColorHeight=1890) {
    uint32_t actual=0;
    return expectedFrame&&ufr_fg_shader_scene_frame(
        global,globalBytes,&actual,expectedWidth,expectedHeight,
        expectedColorWidth,expectedColorHeight)&&actual==expectedFrame&&
        ufr_fg_camera_matches(bound,boundBytes,hg,hgBytes);
}

inline bool ufr_fg_camera_frame_matches_any(const float* bound,std::size_t boundBytes,
    const void* global,std::size_t globalBytes,const float* hg,std::size_t hgBytes,
    uint32_t expectedFrame,uint32_t expectedWidth,uint32_t expectedHeight,
    uint32_t expectedColorWidth=0,uint32_t expectedColorHeight=0) {
    uint32_t actual=0,width=0,height=0;
    return expectedFrame&&ufr_fg_shader_scene_frame_any(
        global,globalBytes,&actual,&width,&height,
        expectedColorWidth,expectedColorHeight)&&
        actual==expectedFrame&&width==expectedWidth&&height==expectedHeight&&
        ufr_fg_camera_matches(bound,boundBytes,hg,hgBytes);
}
