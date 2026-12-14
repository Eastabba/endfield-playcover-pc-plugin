#include "../UFRFrameCameraPolicy.hpp"
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

int main() {
    std::array<float,380> hg{};
    std::array<float,328> bound{};
    // Distinct previous/current matrix translations exercise real frame
    // association rather than merely detecting a generic perspective matrix.
    for(unsigned i=0;i<hg.size();++i)hg[i]=float(i+1)*.125f;
    constexpr unsigned offsets[][2]={{0,0},{64,64},{128,128},{192,256},
        {256,320},{320,384},{384,448},{448,512},{512,576},{576,640},
        {720,768},{784,832},{848,896},{912,960},{1104,1152}};
    for(auto& p:offsets)std::memcpy(bound.data()+p[0]/4,hg.data()+p[1]/4,64);
    hg[3]=0.f;bound[3]=-0.f; // Actual bind/HG failure: same value, unequal bytes.
    assert(ufr_fg_camera_matches(bound.data(),sizeof(bound),hg.data(),sizeof(hg)));
    bound[720/4+12]+=1.f;
    assert(!ufr_fg_camera_matches(bound.data(),sizeof(bound),hg.data(),sizeof(hg)));
    bound[720/4+12]-=1.f;
    bound[0]=std::numeric_limits<float>::quiet_NaN();
    assert(!ufr_fg_camera_matches(bound.data(),sizeof(bound),hg.data(),sizeof(hg)));
    bound[0]=hg[0];
    assert(!ufr_fg_camera_matches(bound.data(),64,hg.data(),sizeof(hg)));
    assert(!ufr_fg_camera_matches(bound.data(),sizeof(bound),hg.data(),64));

    // Real failure: many completely identical static-camera matrices match
    // different CPU scene frames. The actual GlobalConstants Metal binding
    // carries a uint scene-frame field at byte 428, beside proved 2K/3K sizes.
    std::array<float,112> global{};
    global[0]=2016;global[1]=1260;global[4]=3024;global[5]=1890;
    uint32_t shaderFrame=140461;std::memcpy(global.data()+107,&shaderFrame,4);
    assert(ufr_fg_camera_frame_matches(bound.data(),sizeof(bound),global.data(),sizeof(global),hg.data(),sizeof(hg),140461));
    assert(!ufr_fg_camera_frame_matches(bound.data(),sizeof(bound),global.data(),sizeof(global),hg.data(),sizeof(hg),140460));
    global[0]=1920;
    assert(!ufr_fg_camera_frame_matches(bound.data(),sizeof(bound),global.data(),sizeof(global),hg.data(),sizeof(hg),140461));
    global[0]=2016;
    assert(!ufr_fg_camera_frame_matches(bound.data(),sizeof(bound),global.data(),428,hg.data(),sizeof(hg),140461));
    bound[720/4+12]+=1.f;
    assert(!ufr_fg_camera_frame_matches(bound.data(),sizeof(bound),global.data(),sizeof(global),hg.data(),sizeof(hg),140461));

    // Current 1.6.3 production scenes also use a strict 2268x1418 field while
    // retaining the 3024x1890 output. The dynamic matcher accepts that exact
    // pair and still rejects a mismatched expected size.
    bound[720/4+12]-=1.f;
    global[0]=2268;global[1]=1418;
    assert(ufr_fg_shader_scene_frame_any(global.data(),sizeof(global),&shaderFrame));
    assert(ufr_fg_camera_frame_matches_any(bound.data(),sizeof(bound),global.data(),sizeof(global),
        hg.data(),sizeof(hg),140461,2268,1418));
    assert(!ufr_fg_camera_frame_matches_any(bound.data(),sizeof(bound),global.data(),sizeof(global),
        hg.data(),sizeof(hg),140461,2016,1260));
    global[4]=3023;
    assert(!ufr_fg_shader_scene_frame_any(global.data(),sizeof(global),&shaderFrame));

    // The 1.7.2 client reports two exact output/source pairs. Both camera paths
    // must preserve old defaults while accepting only the matching pair.
    constexpr uint32_t pairs[][4]={
        {3550,2220,2662,1664},
        {3928,2466,2946,1850},
    };
    for(const auto& pair:pairs) {
        global[4]=pair[0];global[5]=pair[1];
        global[0]=pair[2];global[1]=pair[3];
        shaderFrame=140461;
        assert(ufr_fg_shader_scene_frame(
            global.data(),sizeof(global),&shaderFrame,pair[2],pair[3],pair[0],pair[1]));
        assert(shaderFrame==140461);
        uint32_t width=0,height=0;
        assert(ufr_fg_shader_scene_frame_any(
            global.data(),sizeof(global),&shaderFrame,&width,&height,pair[0],pair[1]));
        assert(width==pair[2]&&height==pair[3]);
        assert(ufr_fg_camera_frame_matches(
            bound.data(),sizeof(bound),global.data(),sizeof(global),
            hg.data(),sizeof(hg),140461,pair[2],pair[3],pair[0],pair[1]));
        assert(ufr_fg_camera_frame_matches_any(
            bound.data(),sizeof(bound),global.data(),sizeof(global),
            hg.data(),sizeof(hg),140461,pair[2],pair[3],pair[0],pair[1]));
        assert(!ufr_fg_shader_scene_frame(
            global.data(),sizeof(global),&shaderFrame,pair[2],pair[3],3024,1890));
        assert(!ufr_fg_shader_scene_frame_any(
            global.data(),sizeof(global),&shaderFrame,nullptr,nullptr,3024,1890));
    }
    global[4]=3550;global[5]=2220;global[0]=2946;global[1]=1850;
    assert(ufr_fg_shader_scene_frame_any(
        global.data(),sizeof(global),&shaderFrame,nullptr,nullptr,3550,2220));
    assert(!ufr_fg_shader_scene_frame(
        global.data(),sizeof(global),&shaderFrame,2662,1664,3550,2220));
    global[4]=3928;global[5]=2466;global[0]=2662;global[1]=1664;
    assert(ufr_fg_shader_scene_frame_any(
        global.data(),sizeof(global),&shaderFrame,nullptr,nullptr,3928,2466));
    global[0]=2662.5f;
    assert(!ufr_fg_shader_scene_frame_any(
        global.data(),sizeof(global),&shaderFrame,nullptr,nullptr,3928,2466));

    // Default arguments retain the 1.6.3 field/output behavior for old callers.
    global[4]=3024;global[5]=1890;global[0]=2016;global[1]=1260;
    assert(ufr_fg_shader_scene_frame_any(
        global.data(),sizeof(global),&shaderFrame));
    assert(ufr_fg_camera_frame_matches(
        bound.data(),sizeof(bound),global.data(),sizeof(global),
        hg.data(),sizeof(hg),140461));
    puts("PASS: exact legacy and 1.7.2 camera dimensions, appended defaults and negative pair controls");
}
