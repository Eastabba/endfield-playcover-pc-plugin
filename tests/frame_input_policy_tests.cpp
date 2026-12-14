#include "../UFRFrameInputPolicy.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>

int main()
{
    assert(ufr_fg_field_dimensions_supported(2016,1260));
    assert(ufr_fg_field_dimensions_supported(2268,1418));
    assert(!ufr_fg_field_dimensions_supported(2662,1664));
    assert(!ufr_fg_field_dimensions_supported(2946,1850));

    assert(ufr_fg_dynamic_dimensions_supported(3024,1890,2016,1260));
    assert(ufr_fg_dynamic_dimensions_supported(3024,1890,2268,1418));
    assert(ufr_fg_dynamic_dimensions_supported(3550,2220,2662,1664));
    assert(ufr_fg_dynamic_dimensions_supported(3928,2466,2946,1850));
    assert(ufr_fg_dynamic_dimensions_supported(3550,2220,2016,1260));
    assert(ufr_fg_dynamic_dimensions_supported(3928,2466,2662,1664));
    assert(ufr_fg_dynamic_dimensions_supported(1920,1080,1280,720));
    assert(ufr_fg_dynamic_dimensions_supported(1000,1000,510,500));
    assert(!ufr_fg_dynamic_dimensions_supported(1000,1000,511,500));
    assert(!ufr_fg_dynamic_dimensions_supported(3550,2220,3200,1600));
    assert(!ufr_fg_dynamic_dimensions_supported(3550,2220,3551,2220));
    assert(!ufr_fg_dynamic_dimensions_supported(1920,1080,64,63));
    assert(!ufr_fg_dynamic_dimensions_supported(8193,8193,1280,1280));
    assert(!ufr_fg_dynamic_dimensions_supported(UINT64_MAX,UINT64_MAX,128,128));

    UFRFGInputShape color{2016,1260,70,5,2,1,1};
    UFRFGInputShape motion{2016,1260,90,5,2,1,1};
    UFRFGInputShape depth{2016,1260,260,21,2,1,1};
    assert(ufr_fg_input_shapes(color,motion,depth));
    color={2268,1418,70,5,2,1,1};
    motion={2268,1418,90,5,2,1,1};
    depth={2268,1418,260,21,2,1,1};
    assert(ufr_fg_input_shapes(color,motion,depth));
    assert(!ufr_fg_readable_input({2662,1664,70,5,2,1,1},70));
    assert(!ufr_fg_readable_input({2946,1850,70,5,2,1,1},70));

    constexpr uint64_t dynamicFields[][2]={{2016,1260},{2268,1418},{2662,1664},{2946,1850}};
    for(const auto& field:dynamicFields) {
        UFRFGInputShape input{field[0],field[1],70,5,2,1,1};
        assert(ufr_fg_readable_dynamic_input(input,70,field[0],field[1]));
        assert(!ufr_fg_readable_dynamic_input(input,70,field[0],field[1]+1));
        assert(!ufr_fg_readable_dynamic_input(input,90,field[0],field[1]));
        auto bad=input; bad.usage=4;
        assert(!ufr_fg_readable_dynamic_input(bad,70,field[0],field[1]));
        bad=input; bad.storage=3;
        assert(!ufr_fg_readable_dynamic_input(bad,70,field[0],field[1]));
        bad=input; bad.samples=4;
        assert(!ufr_fg_readable_dynamic_input(bad,70,field[0],field[1]));
        bad=input; bad.store=0;
        assert(!ufr_fg_readable_dynamic_input(bad,70,field[0],field[1]));
    }
    assert(!ufr_fg_readable_dynamic_input({63,63,70,5,2,1,1},70,63,63));

    auto mixed=color; mixed.width=2016; mixed.height=1260;
    assert(!ufr_fg_input_shapes(mixed,motion,depth));
    auto bad=depth; bad.storage=3;
    assert(!ufr_fg_input_shapes(color,motion,bad));
    bad=depth; bad.store=0;
    assert(!ufr_fg_input_shapes(color,motion,bad));
    bad=motion; bad.format=70;
    assert(!ufr_fg_input_shapes(color,bad,depth));
    bad=motion; bad.width=3024;
    assert(!ufr_fg_input_shapes(color,bad,depth));
    bad=color; bad.usage=4;
    assert(!ufr_fg_input_shapes(bad,motion,depth));
    bad=depth; bad.samples=4;
    assert(!ufr_fg_input_shapes(color,motion,bad));
    assert(ufr_fg_consecutive(10,11,1,1+1.0/60));
    assert(!ufr_fg_consecutive(10,12,1,1+1.0/60));
    assert(!ufr_fg_consecutive(10,11,1,1));
    assert(!ufr_fg_consecutive(10,11,1,1.1));
    for(float v : {-1.0f,-0.04f,-0.001f,0.0f,0.001f,0.04f,1.0f}) {
        const float p=.5f+.5f*std::copysign(std::sqrt(std::abs(v*.5f)),v);
        assert(std::abs(ufr_fg_unpack_motion(p)-v)<1e-6f);
    }
    assert(!std::isfinite(ufr_fg_unpack_motion(-.01f)));
    assert(!std::isfinite(ufr_fg_unpack_motion(1.01f)));
    assert(!std::isfinite(ufr_fg_unpack_motion(NAN)));
    assert(ufr_fg_sample_region_valid({0,0,3024,1890}));
    assert(ufr_fg_sample_region_valid({3023,1889,1,1}));
    assert(ufr_fg_sample_region_valid({900,504,1008,948}));
    assert(!ufr_fg_sample_region_valid({0,0,0,1890}));
    assert(!ufr_fg_sample_region_valid({0,0,3024,0}));
    assert(!ufr_fg_sample_region_valid({3024,0,1,1}));
    assert(!ufr_fg_sample_region_valid({0,1890,1,1}));
    assert(!ufr_fg_sample_region_valid({3023,0,2,1}));
    assert(!ufr_fg_sample_region_valid({0,1889,1,2}));
    assert(!ufr_fg_sample_region_valid({UINT32_MAX,0,2,1}));
    assert(!ufr_fg_sample_region_valid({1,0,UINT32_MAX,1}));
    puts("PASS: bounded dynamic dimensions, legacy field defaults, input retention, adjacent-frame history and packed motion inverse");
}
