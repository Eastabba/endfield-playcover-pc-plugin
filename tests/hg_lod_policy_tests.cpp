#include "../UFRHGLODBias.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>
static void require(bool ok,const char* text)
{
    if(!ok){std::fprintf(stderr,"FAIL: %s\n",text);std::exit(1);}
}
// Ordinary positive intervals from the inspected bamboo's four LOD levels,
// using the selector equation established in the native disassembly.
static int selected_lod(float screenSizeSquared,float bias)
{
    const float transition[]={.9f,.5f,.15f,.03f};
    for(int i=0;i<4;i++) if(screenSizeSquared>transition[i]*transition[i]*bias*bias) return i;
    return 3;
}
int main()
{
    require(selected_lod(.04f,8)==3,"historical HG bias8 reproduces card mesh selection");
    float fixed=ufr_hg_art_tag_bias(6,8,2);
    require(selected_lod(.04f,fixed)==0,"correct HG policy selects available detailed geometry rather than card mesh");
    require(ufr_hg_art_tag_bias(6,1e-7f,2)==1e-7f,"game ForceLOD0 tiny bias is preserved");
    require(ufr_hg_art_tag_bias(6,8,0)==8,"disabled policy forwards old request");
    require(ufr_hg_art_tag_bias(35,8,2)==8,"unidentified tag passes through");
    require(ufr_hg_art_tag_bias(6,-1,2)==-1 && ufr_hg_art_tag_bias(6,0,2)==0,"nonpositive requests pass through");
    const float nan=std::numeric_limits<float>::quiet_NaN();
    require(std::isnan(ufr_hg_art_tag_bias(6,nan,2)),"nonfinite values are not invented");
    require(ufr_hg_parent_bias(8)==1 && ufr_hg_parent_bias(1e-7f)==1e-7f,"parent restores game default ceiling and preserves force detail");
    std::puts("PASS: HG squared-threshold LOD regression and policy boundaries");
}
